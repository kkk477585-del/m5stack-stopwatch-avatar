// SPDX-License-Identifier: AGPL-3.0-or-later

#include "avatar_engine.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr float kPi = 3.14159265358979323846f;
// All pose dimensions use a device-independent 1000 x 1000 design space.
// A 466 x 466 StopWatch therefore uses a 0.466 render scale.
constexpr float kDesignSize = 1000.0f;
constexpr uint32_t kFrameIntervalUs = 16667;
constexpr uint32_t kMetricsReportIntervalMs = 5000;
constexpr uint16_t kBackground = TFT_BLACK;
constexpr uint16_t kEyeColor = TFT_WHITE;
// One fast grayscale coverage step softens the high-contrast silhouette
// without the display readback required by alpha-blended smooth primitives.
constexpr uint16_t kEyeEdgeColor = 0x738E;
constexpr float kTouchTravelX = 70.0f;
constexpr float kTouchTravelY = 56.0f;
constexpr float kTiltTravelX = 112.0f;
constexpr float kTiltTravelY = 92.0f;
constexpr float kTiltLeadTravelX = 34.0f;
constexpr float kTiltLeadTravelY = 28.0f;
constexpr float kShakeTravelX = 58.0f;
constexpr float kShakeTravelY = 44.0f;

AvatarEngine::EyePose makeEye(
    float x, float y, float width, float height, float roundness = 1.0f,
    float upperLid = 0.0f, float upperLidTilt = 0.0f,
    float lowerLid = 0.0f, float browY = -230.0f, float browTilt = 0.0f,
    float browOpacity = 0.0f, float angle = 0.0f) {
  return {x,          y,          width,    height,
          roundness, upperLid,   upperLidTilt, lowerLid,
          browY,     browTilt,   browOpacity, angle};
}

AvatarEngine::EyePose makeAngledEye(float x, float y, float width,
                                    float height, float angle,
                                    float roundness = 1.0f) {
  return makeEye(x, y, width, height, roundness, 0.0f, 0.0f, 0.0f,
                 -230.0f, 0.0f, 0.0f, angle);
}

AvatarEngine::Pose makePose(const AvatarEngine::EyePose& left,
                            const AvatarEngine::EyePose& right,
                            float faceScale = 1.0f, float faceX = 0.0f,
                            float faceY = -8.0f, float headYaw = 0.0f,
                            float headPitch = 0.0f,
                            float headRoll = 0.0f) {
  return {left, right, faceScale, faceX, faceY, headYaw, headPitch,
          headRoll};
}

AvatarEngine::Oscillator oscillator(float offset, float amplitude,
                                    float angularFrequency,
                                    float phase = 0.0f) {
  return {offset, amplitude, angularFrequency, phase};
}

AvatarEngine::MotionProfile makeMotion(
    const AvatarEngine::Oscillator& faceX,
    const AvatarEngine::Oscillator& faceY,
    const AvatarEngine::Oscillator& eyeX,
    const AvatarEngine::Oscillator& eyeY,
    const AvatarEngine::Oscillator& scale, uint16_t blendInMs = 180,
    uint16_t blendOutMs = 240) {
  return {faceX, faceY, eyeX, eyeY, scale, blendInMs, blendOutMs};
}

const AvatarEngine::MotionProfile kIdleMotion = makeMotion(
    oscillator(0.0f, 0.0f, 0.0f), oscillator(0.0f, 3.2f, 1.15f),
    oscillator(0.0f, 0.0f, 0.0f), oscillator(0.0f, 0.0f, 0.0f),
    oscillator(1.0f, 0.0045f, 1.05f));

const AvatarEngine::MotionProfile kHappyMotion = makeMotion(
    oscillator(0.0f, 0.0f, 0.0f), oscillator(0.0f, 15.0f, 8.0f),
    oscillator(0.0f, 3.5f, 1.1f),
    oscillator(0.0f, 2.0f, 0.9f, kPi * 0.5f),
    oscillator(1.0f, 0.008f, 2.4f));

const AvatarEngine::MotionProfile kAngryMotion = makeMotion(
    oscillator(0.0f, 9.0f, 32.0f), oscillator(1.5f, 2.0f, 3.0f),
    oscillator(0.0f, 3.6f, 32.0f), oscillator(0.0f, 0.8f, 2.0f),
    oscillator(1.0f, 0.004f, 2.0f), 150, 220);

const AvatarEngine::MotionProfile kSurprisedMotion = makeMotion(
    oscillator(0.0f, 1.5f, 2.2f), oscillator(-1.0f, 3.0f, 2.0f),
    oscillator(0.0f, 1.5f, 1.4f),
    oscillator(0.0f, 1.0f, 1.2f, kPi * 0.5f),
    oscillator(1.0f, 0.021f, 9.0f), 120, 260);

const AvatarEngine::MotionProfile kSleepyMotion = makeMotion(
    oscillator(0.0f, 0.0f, 0.0f), oscillator(9.0f, 4.0f, 0.9f),
    oscillator(0.0f, 0.0f, 0.0f), oscillator(0.0f, 0.0f, 0.0f),
    oscillator(1.0f, 0.003f, 0.7f), 320, 420);

const AvatarEngine::MotionProfile kDizzyMotion = makeMotion(
    oscillator(0.0f, 18.0f, 10.5f), oscillator(0.0f, 7.0f, 6.4f),
    oscillator(0.0f, 5.0f, 7.0f), oscillator(0.0f, 4.0f, 8.8f),
    oscillator(1.0f, 0.012f, 4.2f), 140, 300);

const AvatarEngine::MotionProfile kListeningMotion = makeMotion(
    oscillator(0.0f, 1.2f, 0.65f), oscillator(-1.0f, 2.5f, 0.85f),
    oscillator(0.0f, 2.4f, 0.72f), oscillator(0.0f, 1.5f, 0.58f),
    oscillator(1.0f, 0.0035f, 0.95f), 280, 360);

const AvatarEngine::MotionProfile kThinkingMotion = makeMotion(
    oscillator(0.0f, 2.8f, 0.52f), oscillator(-2.0f, 3.0f, 0.68f),
    oscillator(0.0f, 4.0f, 0.63f),
    oscillator(-2.0f, 2.6f, 0.49f, kPi * 0.5f),
    oscillator(1.0f, 0.003f, 0.72f), 320, 420);

const AvatarEngine::MotionProfile kCuriousMotion = makeMotion(
    oscillator(0.0f, 2.0f, 0.9f), oscillator(-1.0f, 3.5f, 1.15f),
    oscillator(0.0f, 3.0f, 0.8f), oscillator(0.0f, 2.0f, 0.7f),
    oscillator(1.0f, 0.006f, 1.25f), 160, 300);

const AvatarEngine::MotionProfile kConfusedMotion = makeMotion(
    oscillator(0.0f, 6.0f, 4.2f), oscillator(0.0f, 2.0f, 1.1f),
    oscillator(0.0f, 3.5f, 3.8f), oscillator(0.0f, 1.5f, 1.3f),
    oscillator(1.0f, 0.004f, 1.0f), 170, 320);

const AvatarEngine::MotionProfile kExcitedMotion = makeMotion(
    oscillator(0.0f, 3.5f, 6.8f), oscillator(0.0f, 15.0f, 8.5f),
    oscillator(0.0f, 4.0f, 5.2f), oscillator(0.0f, 3.0f, 4.8f),
    oscillator(1.0f, 0.014f, 6.2f), 110, 260);

const AvatarEngine::MotionProfile kSadMotion = makeMotion(
    oscillator(0.0f, 1.2f, 0.55f), oscillator(8.0f, 3.5f, 0.72f),
    oscillator(0.0f, 1.2f, 0.48f), oscillator(2.0f, 1.0f, 0.5f),
    oscillator(1.0f, 0.0025f, 0.62f), 300, 460);

constexpr AvatarEngine::BlinkSettings kNaturalBlink = {
    true, 2600, 3400, 6200, 112, 168};
constexpr AvatarEngine::BlinkSettings kExpressiveBlink = {
    true, 1200, 1800, 3600, 72, 112};
constexpr AvatarEngine::BlinkSettings kFocusedBlink = {
    true, 2100, 2800, 5000, 76, 116};
constexpr AvatarEngine::BlinkSettings kAttentiveBlink = {
    true, 1900, 2800, 5200, 95, 145};
constexpr AvatarEngine::BlinkSettings kThoughtfulBlink = {
    true, 2600, 4200, 6800, 120, 180};
constexpr AvatarEngine::BlinkSettings kSoftBlink = {
    true, 1800, 3200, 5600, 130, 190};
constexpr AvatarEngine::BlinkSettings kNoBlink = {
    false, 0, 0, 0, 0, 0};

const AvatarEngine::Keyframe kIdleFrames[] = {
    {makePose(makeEye(-225.0f, -15.0f, 155.0f, 360.0f),
              makeEye(225.0f, -15.0f, 155.0f, 360.0f)),
     260, 0, AvatarEngine::Easing::Smooth},
};

const AvatarEngine::Keyframe kListeningFrames[] = {
    {makePose(makeAngledEye(-220.0f, -18.0f, 160.0f, 325.0f, -1.0f),
              makeAngledEye(220.0f, -18.0f, 160.0f, 325.0f, 1.0f),
              1.0f, 0.0f, -9.0f, 0.0f, -3.0f, 0.0f),
     360, 900, AvatarEngine::Easing::Smooth},
    {makePose(makeAngledEye(-218.0f, -22.0f, 152.0f, 315.0f, -3.0f),
              makeAngledEye(218.0f, -20.0f, 174.0f, 340.0f, 4.0f),
              1.01f, 0.0f, -10.0f, 12.0f, -5.0f, 2.0f),
     560, 1600, AvatarEngine::Easing::Smooth},
    {makePose(makeAngledEye(-220.0f, -18.0f, 172.0f, 338.0f, -4.0f),
              makeAngledEye(220.0f, -20.0f, 154.0f, 318.0f, 2.0f),
              1.0f, 0.0f, -9.0f, -9.0f, -4.0f, -1.5f),
     540, 1450, AvatarEngine::Easing::Smooth},
};

const AvatarEngine::Keyframe kThinkingFrames[] = {
    {makePose(makeAngledEye(-220.0f, -30.0f, 178.0f, 305.0f, -5.0f),
              makeAngledEye(220.0f, -34.0f, 150.0f, 250.0f, 8.0f),
              1.0f, 0.0f, -12.0f, 18.0f, -14.0f, 4.0f),
     620, 1750, AvatarEngine::Easing::Smooth},
    {makePose(makeAngledEye(-218.0f, -28.0f, 152.0f, 245.0f, -9.0f),
              makeAngledEye(218.0f, -32.0f, 205.0f, 320.0f, 5.0f),
              1.0f, 0.0f, -12.0f, -15.0f, -11.0f, -5.0f),
     640, 1600, AvatarEngine::Easing::Smooth},
    {makePose(makeAngledEye(-220.0f, -38.0f, 188.0f, 280.0f, -3.0f),
              makeAngledEye(220.0f, -38.0f, 148.0f, 245.0f, 7.0f),
              1.005f, 0.0f, -14.0f, 7.0f, -17.0f, 3.0f),
     600, 1900, AvatarEngine::Easing::Smooth},
    {makePose(makeAngledEye(-218.0f, -26.0f, 148.0f, 250.0f, -8.0f),
              makeAngledEye(218.0f, -28.0f, 195.0f, 310.0f, 4.0f),
              1.0f, 0.0f, -11.0f, -18.0f, -8.0f, -4.0f),
     620, 1700, AvatarEngine::Easing::Smooth},
};

const AvatarEngine::Keyframe kHappyFrames[] = {
    {makePose(makeEye(-225.0f, 5.0f, 180.0f, 285.0f),
              makeEye(225.0f, 5.0f, 180.0f, 285.0f), 0.98f, 0.0f, 4.0f),
     115, 0, AvatarEngine::Easing::Snappy},
    {makePose(makeEye(-220.0f, -4.0f, 290.0f, 72.0f, 1.0f, 0.0f, 0.0f,
                           0.0f, -112.0f, -8.0f, 0.28f),
              makeEye(220.0f, -4.0f, 290.0f, 72.0f, 1.0f, 0.0f, 0.0f,
                           0.0f, -112.0f, 8.0f, 0.28f),
              1.035f, 0.0f, -12.0f),
     225, 920, AvatarEngine::Easing::Spring},
    {makePose(makeEye(-220.0f, -20.0f, 270.0f, 86.0f),
              makeEye(220.0f, -20.0f, 270.0f, 86.0f), 1.015f, 0.0f,
              -16.0f),
     175, 420, AvatarEngine::Easing::Smooth},
};

const AvatarEngine::Keyframe kExcitedFrames[] = {
    {makePose(makeAngledEye(-220.0f, 18.0f, 205.0f, 112.0f, -3.0f),
              makeAngledEye(220.0f, 18.0f, 205.0f, 112.0f, 3.0f),
              0.965f, 0.0f, 10.0f, 0.0f, 10.0f, 0.0f),
     90, 25, AvatarEngine::Easing::Snappy},
    {makePose(makeAngledEye(-225.0f, -34.0f, 225.0f, 365.0f, -6.0f),
              makeAngledEye(225.0f, -34.0f, 225.0f, 365.0f, 6.0f),
              1.075f, 0.0f, -24.0f, 0.0f, -11.0f, 0.0f),
     155, 180, AvatarEngine::Easing::Spring},
    {makePose(makeAngledEye(-220.0f, -16.0f, 205.0f, 330.0f, -10.0f),
              makeAngledEye(220.0f, -16.0f, 205.0f, 330.0f, 2.0f),
              1.035f, 0.0f, -12.0f, -7.0f, -5.0f, -4.5f),
     135, 120, AvatarEngine::Easing::Spring},
    {makePose(makeEye(-220.0f, -12.0f, 285.0f, 82.0f),
              makeEye(220.0f, -12.0f, 285.0f, 82.0f), 1.035f, 0.0f,
              -16.0f, 7.0f, -7.0f, 4.0f),
     170, 720, AvatarEngine::Easing::Spring},
};

const AvatarEngine::Keyframe kCuriousFrames[] = {
    {makePose(makeAngledEye(-220.0f, -16.0f, 160.0f, 320.0f, -2.0f),
              makeAngledEye(220.0f, -16.0f, 160.0f, 320.0f, 2.0f),
              0.99f, 0.0f, -6.0f, 0.0f, 2.0f, 0.0f),
     120, 40, AvatarEngine::Easing::Snappy},
    {makePose(makeAngledEye(-218.0f, -28.0f, 195.0f, 360.0f, -8.0f),
              makeAngledEye(218.0f, -18.0f, 142.0f, 270.0f, 4.0f),
              1.025f, 0.0f, -14.0f, 16.0f, -8.0f, 7.0f),
     230, 850, AvatarEngine::Easing::Spring},
    {makePose(makeAngledEye(-220.0f, -22.0f, 182.0f, 342.0f, -6.0f),
              makeAngledEye(220.0f, -18.0f, 150.0f, 292.0f, 3.0f),
              1.01f, 0.0f, -11.0f, 10.0f, -5.0f, 5.0f),
     260, 520, AvatarEngine::Easing::Smooth},
};

const AvatarEngine::Keyframe kConfusedFrames[] = {
    {makePose(makeAngledEye(-220.0f, -12.0f, 188.0f, 290.0f, 9.0f),
              makeAngledEye(220.0f, -26.0f, 145.0f, 250.0f, -7.0f),
              0.99f, 0.0f, -5.0f, -12.0f, 5.0f, -5.0f),
     165, 300, AvatarEngine::Easing::Snappy},
    {makePose(makeAngledEye(-218.0f, -26.0f, 145.0f, 250.0f, 7.0f),
              makeAngledEye(218.0f, -12.0f, 188.0f, 290.0f, -9.0f),
              1.005f, 0.0f, -8.0f, 12.0f, 3.0f, 5.0f),
     280, 420, AvatarEngine::Easing::Spring},
    {makePose(makeEye(-220.0f, -20.0f, 178.0f, 245.0f, 0.9f, 0.14f,
                           -0.32f, 0.0f, -195.0f, -10.0f, 0.62f),
              makeEye(220.0f, -20.0f, 178.0f, 245.0f, 0.9f, 0.14f,
                           0.32f, 0.0f, -195.0f, 10.0f, 0.62f),
              1.0f, 0.0f, -6.0f, 0.0f, 4.0f, 0.0f),
     260, 720, AvatarEngine::Easing::Smooth},
};

const AvatarEngine::Keyframe kAngryFrames[] = {
    {makePose(makeEye(-220.0f, -18.0f, 205.0f, 245.0f, 0.8f, 0.15f,
                           0.45f, 0.0f, -190.0f, 17.0f, 0.72f),
              makeEye(220.0f, -18.0f, 205.0f, 245.0f, 0.8f, 0.15f,
                           -0.45f, 0.0f, -190.0f, -17.0f, 0.72f),
              0.985f, 0.0f, 4.0f),
     145, 80, AvatarEngine::Easing::Snappy},
    {makePose(makeEye(-212.0f, -28.0f, 220.0f, 270.0f, 0.72f, 0.22f,
                           0.55f, 0.0f, -205.0f, 20.0f, 1.0f),
              makeEye(212.0f, -28.0f, 220.0f, 270.0f, 0.72f, 0.22f,
                           -0.55f, 0.0f, -205.0f, -20.0f, 1.0f),
              1.015f, 0.0f, 4.0f),
     230, 1160, AvatarEngine::Easing::Spring},
    {makePose(makeEye(-218.0f, -20.0f, 208.0f, 248.0f, 0.76f, 0.18f,
                           0.48f, 0.0f, -194.0f, 18.0f, 0.85f),
              makeEye(218.0f, -20.0f, 208.0f, 248.0f, 0.76f, 0.18f,
                           -0.48f, 0.0f, -194.0f, -18.0f, 0.85f),
              1.0f, 0.0f, 3.0f),
     190, 350, AvatarEngine::Easing::Smooth},
};

const AvatarEngine::Keyframe kSurprisedFrames[] = {
    {makePose(makeEye(-225.0f, 5.0f, 205.0f, 92.0f),
              makeEye(225.0f, 5.0f, 205.0f, 92.0f), 0.97f, 0.0f, 2.0f),
     105, 0, AvatarEngine::Easing::Snappy},
    {makePose(makeEye(-230.0f, -15.0f, 255.0f, 255.0f),
              makeEye(230.0f, -15.0f, 255.0f, 255.0f), 1.06f, 0.0f,
              -12.0f),
     215, 810, AvatarEngine::Easing::Spring},
    {makePose(makeEye(-228.0f, -14.0f, 225.0f, 275.0f),
              makeEye(228.0f, -14.0f, 225.0f, 275.0f), 1.025f, 0.0f,
              -10.0f),
     180, 430, AvatarEngine::Easing::Smooth},
};

const AvatarEngine::Keyframe kSadFrames[] = {
    {makePose(makeEye(-220.0f, -5.0f, 180.0f, 275.0f, 0.95f, 0.08f,
                           -0.20f, 0.0f, -210.0f, -12.0f, 0.55f),
              makeEye(220.0f, -5.0f, 180.0f, 275.0f, 0.95f, 0.08f,
                           0.20f, 0.0f, -210.0f, 12.0f, 0.55f),
              0.995f, 0.0f, 4.0f, 0.0f, 5.0f, 0.0f),
     280, 260, AvatarEngine::Easing::Smooth},
    {makePose(makeEye(-215.0f, 18.0f, 205.0f, 205.0f, 0.9f, 0.26f,
                           -0.38f, 0.06f, -205.0f, -17.0f, 0.92f),
              makeEye(215.0f, 18.0f, 205.0f, 205.0f, 0.9f, 0.26f,
                           0.38f, 0.06f, -205.0f, 17.0f, 0.92f),
              0.985f, 0.0f, 20.0f, 0.0f, 15.0f, 0.0f),
     430, 1250, AvatarEngine::Easing::Smooth},
    {makePose(makeEye(-215.0f, 22.0f, 215.0f, 165.0f, 0.92f, 0.30f,
                           -0.42f, 0.08f, -190.0f, -18.0f, 1.0f),
              makeEye(215.0f, 22.0f, 215.0f, 165.0f, 0.92f, 0.30f,
                           0.42f, 0.08f, -190.0f, 18.0f, 1.0f),
              0.98f, 0.0f, 24.0f, -5.0f, 18.0f, -2.5f),
     360, 760, AvatarEngine::Easing::Smooth},
};

const AvatarEngine::Keyframe kSleepyFrames[] = {
    {makePose(makeEye(-215.0f, 18.0f, 245.0f, 165.0f, 1.0f, 0.28f),
              makeEye(215.0f, 18.0f, 245.0f, 165.0f, 1.0f, 0.28f),
              0.99f, 0.0f, 18.0f),
     320, 380, AvatarEngine::Easing::Smooth},
    {makePose(makeEye(-210.0f, 48.0f, 305.0f, 48.0f),
              makeEye(210.0f, 48.0f, 305.0f, 48.0f), 0.98f, 0.0f,
              26.0f),
     520, 1380, AvatarEngine::Easing::Smooth},
};

const AvatarEngine::Keyframe kDizzyFrames[] = {
    {makePose(makeEye(-210.0f, -10.0f, 270.0f, 270.0f),
              makeEye(210.0f, 4.0f, 244.0f, 244.0f), 1.015f, 0.0f,
              -5.0f, 0.0f, 0.0f, -4.0f),
     180, 150, AvatarEngine::Easing::Spring},
    {makePose(makeEye(-210.0f, 5.0f, 242.0f, 242.0f),
              makeEye(210.0f, -12.0f, 274.0f, 274.0f), 1.025f, 0.0f,
              -2.0f, 0.0f, 0.0f, 5.0f),
     210, 150, AvatarEngine::Easing::Spring},
    {makePose(makeEye(-210.0f, -7.0f, 264.0f, 264.0f),
              makeEye(210.0f, 2.0f, 252.0f, 252.0f), 1.015f, 0.0f,
              -5.0f, 0.0f, 0.0f, -3.5f),
     210, 360, AvatarEngine::Easing::Spring},
};

// Custom stroke expressions drawn by 鸠鸠: thick white rounded strokes on
// pure black. Their keyframes only provide a neutral face pose so the face
// centre, scale and breathing motion stay consistent with the other faces.
const AvatarEngine::MotionProfile kCustomMotion = makeMotion(
    oscillator(0.0f, 0.0f, 0.0f), oscillator(0.0f, 3.0f, 1.25f),
    oscillator(0.0f, 0.0f, 0.0f), oscillator(0.0f, 0.0f, 0.0f),
    oscillator(1.0f, 0.005f, 1.15f));

const AvatarEngine::Keyframe kCustomFrames[] = {
    {makePose(makeEye(-225.0f, -15.0f, 155.0f, 360.0f),
              makeEye(225.0f, -15.0f, 155.0f, 360.0f)),
     240, 3300, AvatarEngine::Easing::Smooth},
};

const AvatarEngine::ExpressionSpec kExpressions[] = {
    {"IDLE", kIdleFrames, 1, AvatarEngine::PlaybackMode::Loop,
     kNaturalBlink, kIdleMotion, true},
    {"LISTENING", kListeningFrames, 3, AvatarEngine::PlaybackMode::Loop,
     kAttentiveBlink, kListeningMotion, true},
    {"THINKING", kThinkingFrames, 4, AvatarEngine::PlaybackMode::Loop,
     kThoughtfulBlink, kThinkingMotion, true},
    {"HAPPY", kHappyFrames, 3, AvatarEngine::PlaybackMode::Once,
     kExpressiveBlink, kHappyMotion, false},
    {"EXCITED", kExcitedFrames, 4, AvatarEngine::PlaybackMode::Once,
     kExpressiveBlink, kExcitedMotion, false},
    {"CURIOUS", kCuriousFrames, 3, AvatarEngine::PlaybackMode::Once,
     kAttentiveBlink, kCuriousMotion, false},
    {"CONFUSED", kConfusedFrames, 3, AvatarEngine::PlaybackMode::Once,
     kFocusedBlink, kConfusedMotion, false},
    {"ANGRY", kAngryFrames, 3, AvatarEngine::PlaybackMode::Once,
     kFocusedBlink, kAngryMotion, false},
    {"SURPRISED", kSurprisedFrames, 3, AvatarEngine::PlaybackMode::Once,
     kNoBlink, kSurprisedMotion, false},
    {"SAD", kSadFrames, 3, AvatarEngine::PlaybackMode::Once,
     kSoftBlink, kSadMotion, false},
    {"SLEEPY", kSleepyFrames, 2, AvatarEngine::PlaybackMode::Once,
     kNoBlink, kSleepyMotion, false},
    {"DIZZY", kDizzyFrames, 3, AvatarEngine::PlaybackMode::Once,
     kNoBlink, kDizzyMotion, false},
    {"WINK", kCustomFrames, 1, AvatarEngine::PlaybackMode::Once,
     kNoBlink, kCustomMotion, false},
    {"SQUINT", kCustomFrames, 1, AvatarEngine::PlaybackMode::Once,
     kNoBlink, kCustomMotion, false},
    {"COZY", kCustomFrames, 1, AvatarEngine::PlaybackMode::Once,
     kNoBlink, kCustomMotion, false},
    {"POUT", kCustomFrames, 1, AvatarEngine::PlaybackMode::Once,
     kNoBlink, kCustomMotion, false},
    {"SWEAT", kCustomFrames, 1, AvatarEngine::PlaybackMode::Once,
     kNoBlink, kCustomMotion, false},
};

static_assert(sizeof(kExpressions) / sizeof(kExpressions[0]) ==
                  static_cast<size_t>(ExpressionId::Count),
              "Expression catalog must match ExpressionId");

float clamp01(float value) {
  return std::max(0.0f, std::min(1.0f, value));
}

float smootherStep(float value) {
  const float progress = clamp01(value);
  return progress * progress * progress *
         (progress * (progress * 6.0f - 15.0f) + 10.0f);
}

struct AttentionPose {
  float yaw;
  float pitch;
  float roll;
  float eyeX;
  float eyeY;
  uint16_t holdMs;
  uint16_t transitionMs;
};

const AttentionPose kIdleAttention[] = {
    {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 4200, 620},
    {24.0f, -10.0f, 4.8f, 12.0f, -5.0f, 5200, 560},
    {-20.0f, 14.0f, -5.5f, -10.0f, 7.0f, 3600, 520},
    {11.0f, -16.0f, 2.2f, 6.0f, -8.0f, 4500, 500},
    {-27.0f, -4.0f, -4.0f, -12.0f, 1.0f, 5000, 640},
};

float mixFloat(float from, float to, float amount) {
  return from + (to - from) * amount;
}

AttentionPose mixAttention(const AttentionPose& from,
                           const AttentionPose& to, float amount) {
  return {mixFloat(from.yaw, to.yaw, amount),
          mixFloat(from.pitch, to.pitch, amount),
          mixFloat(from.roll, to.roll, amount),
          mixFloat(from.eyeX, to.eyeX, amount),
          mixFloat(from.eyeY, to.eyeY, amount), 0, 0};
}

AttentionPose sampleIdleAttention(uint32_t nowMs) {
  uint32_t cycleMs = 0;
  for (const auto& pose : kIdleAttention) {
    cycleMs += pose.holdMs + pose.transitionMs;
  }
  uint32_t cursor = cycleMs == 0 ? 0 : nowMs % cycleMs;
  const size_t count = sizeof(kIdleAttention) / sizeof(kIdleAttention[0]);
  for (size_t index = 0; index < count; ++index) {
    const AttentionPose& pose = kIdleAttention[index];
    if (cursor < pose.holdMs) return pose;
    cursor -= pose.holdMs;
    if (cursor < pose.transitionMs) {
      const float progress = smootherStep(
          cursor / static_cast<float>(std::max<uint16_t>(1,
                                                         pose.transitionMs)));
      return mixAttention(pose, kIdleAttention[(index + 1) % count], progress);
    }
    cursor -= pose.transitionMs;
  }
  return kIdleAttention[0];
}

float attentionHash(uint32_t value, float seed) {
  const float raw = sinf(value * 127.1f + seed * 311.7f) * 43758.5453f;
  return (raw - floorf(raw)) * 2.0f - 1.0f;
}

float microSaccade(uint32_t nowMs, float seed) {
  constexpr uint32_t kIntervalMs = 1100;
  constexpr uint32_t kMoveMs = 145;
  const uint32_t step = nowMs / kIntervalMs;
  const uint32_t elapsed = nowMs % kIntervalMs;
  const float previous = step == 0 ? 0.0f : attentionHash(step - 1, seed);
  const float next = attentionHash(step, seed);
  const float progress = smootherStep(
      std::min(1.0f, elapsed / static_cast<float>(kMoveMs)));
  return mixFloat(previous, next, progress);
}

float sampleOscillator(const AvatarEngine::Oscillator& oscillator,
                       float time) {
  if (oscillator.amplitude == 0.0f || oscillator.angularFrequency == 0.0f) {
    return oscillator.offset;
  }
  return oscillator.offset +
         sinf(time * oscillator.angularFrequency + oscillator.phase) *
             oscillator.amplitude;
}

struct MotionSample {
  float faceX;
  float faceY;
  float eyeX;
  float eyeY;
  float scale;
};

MotionSample sampleMotion(const AvatarEngine::MotionProfile& profile,
                          float time) {
  return {sampleOscillator(profile.faceX, time),
          sampleOscillator(profile.faceY, time),
          sampleOscillator(profile.eyeX, time),
          sampleOscillator(profile.eyeY, time),
          sampleOscillator(profile.scale, time)};
}

MotionSample mixMotion(const MotionSample& from, const MotionSample& to,
                       float amount) {
  const auto mix = [amount](float a, float b) {
    return a + (b - a) * amount;
  };
  return {mix(from.faceX, to.faceX), mix(from.faceY, to.faceY),
          mix(from.eyeX, to.eyeX), mix(from.eyeY, to.eyeY),
          mix(from.scale, to.scale)};
}

void projectEyeOntoHead(AvatarEngine::EyePose& eye, float side,
                        float headYaw, float headPitch, float headRoll) {
  const float yaw = std::max(-1.0f, std::min(1.0f, headYaw / 35.0f));
  const float pitch =
      std::max(-1.0f, std::min(1.0f, headPitch / 28.0f));
  const float horizontalCompression = 1.0f - fabsf(yaw) * 0.16f;
  const float depthScale =
      std::max(0.74f, 1.0f + side * yaw * 0.16f - fabsf(pitch) * 0.03f);

  eye.x = eye.x * horizontalCompression + yaw * 82.0f;
  eye.y += pitch * 62.0f;
  eye.width *= depthScale * (1.0f - fabsf(yaw) * 0.10f);
  eye.height *= depthScale * (1.0f - fabsf(pitch) * 0.05f);

  const float rollRadians = headRoll * kPi / 180.0f;
  const float rotatedX =
      eye.x * cosf(rollRadians) - eye.y * sinf(rollRadians);
  const float rotatedY =
      eye.x * sinf(rollRadians) + eye.y * cosf(rollRadians);
  eye.x = rotatedX;
  eye.y = rotatedY;
  eye.angle += headRoll + yaw * 7.0f + side * yaw * 3.5f;
}

bool reached(uint32_t now, uint32_t deadline) {
  return deadline != 0 && static_cast<int32_t>(now - deadline) >= 0;
}

}  // namespace

bool AvatarEngine::begin() {
  ready_ = M5.Display.width() > 0 && M5.Display.height() > 0;
  targetExpression_ = ExpressionId::Idle;
  baseExpression_ = ExpressionId::Idle;
  browseExpression_ = ExpressionId::Idle;
  activePlaybackMode_ = spec(ExpressionId::Idle).defaultPlaybackMode;
  currentPose_ = spec(ExpressionId::Idle).keyframes[0].pose;
  fromPose_ = currentPose_;
  targetPose_ = currentPose_;
  const uint32_t nowMs = millis();
  expressionStartedMs_ = nowMs;
  scheduleNextBlink(nowMs, true);
  metricsStartedMs_ = nowMs;
  forceRender_ = true;
  requiresFullClear_ = true;
  Serial.printf("Avatar renderer: %d x %d, normalized scale %.3f, dirty rects\n",
                M5.Display.width(), M5.Display.height(),
                std::min(M5.Display.width(), M5.Display.height()) / kDesignSize);
  return ready_;
}

const AvatarEngine::ExpressionSpec& AvatarEngine::spec(ExpressionId expression) {
  const size_t index = std::min(static_cast<size_t>(expression),
                                static_cast<size_t>(ExpressionId::Count) - 1);
  return kExpressions[index];
}

const char* AvatarEngine::activeName() const {
  return spec(targetExpression_).name;
}

float AvatarEngine::ease(Easing easingMode, float progress) {
  const float value = clamp01(progress);
  if (easingMode == Easing::Snappy) {
    const float inverse = 1.0f - value;
    return 1.0f - inverse * inverse * inverse;
  }
  if (easingMode == Easing::Spring) {
    if (value >= 1.0f) return 1.0f;
    return 1.0f - expf(-6.5f * value) * cosf(10.0f * value);
  }
  return smootherStep(value);
}

AvatarEngine::EyePose AvatarEngine::interpolateEye(const EyePose& from,
                                                    const EyePose& to,
                                                    float amount) {
  const auto mix = [amount](float a, float b) { return a + (b - a) * amount; };
  return {mix(from.x, to.x),
          mix(from.y, to.y),
          mix(from.width, to.width),
          mix(from.height, to.height),
          mix(from.roundness, to.roundness),
          mix(from.upperLid, to.upperLid),
          mix(from.upperLidTilt, to.upperLidTilt),
          mix(from.lowerLid, to.lowerLid),
          mix(from.browY, to.browY),
          mix(from.browTilt, to.browTilt),
          mix(from.browOpacity, to.browOpacity),
          mix(from.angle, to.angle)};
}

AvatarEngine::Pose AvatarEngine::interpolate(const Pose& from, const Pose& to,
                                              float progress,
                                              Easing easingMode) {
  const float amount = ease(easingMode, progress);
  const auto mix = [amount](float a, float b) { return a + (b - a) * amount; };
  return {interpolateEye(from.leftEye, to.leftEye, amount),
          interpolateEye(from.rightEye, to.rightEye, amount),
          mix(from.faceScale, to.faceScale), mix(from.faceX, to.faceX),
          mix(from.faceY, to.faceY), mix(from.headYaw, to.headYaw),
          mix(from.headPitch, to.headPitch),
          mix(from.headRoll, to.headRoll)};
}

void AvatarEngine::show(ExpressionId expression, uint32_t nowMs,
                        bool autoReturn, uint16_t firstTransitionMs) {
  if (!ready_) return;

  browseExpression_ = expression;
  const ExpressionSpec& expressionSpec = spec(expression);
  if (expressionSpec.persistent) {
    baseExpression_ = expression;
    play(expression, nowMs, expressionSpec.defaultPlaybackMode, false,
         firstTransitionMs);
    return;
  }

  const PlaybackMode mode =
      autoReturn ? PlaybackMode::Once : expressionSpec.defaultPlaybackMode;
  play(expression, nowMs, mode, autoReturn, firstTransitionMs);
}

void AvatarEngine::play(ExpressionId expression, uint32_t nowMs,
                        PlaybackMode mode, bool returnToBase,
                        uint16_t firstTransitionMs) {
  if (!ready_) return;

  targetExpression_ = expression;
  returnToBase_ = returnToBase && !spec(expression).persistent;
  activePlaybackMode_ = returnToBase_ ? PlaybackMode::Once : mode;
  playbackDirection_ = 1;
  playbackComplete_ = false;
  expressionStartedMs_ = nowMs;
  expressionEndsAtMs_ = 0;
  if (returnToBase_) {
    const ExpressionSpec& expressionSpec = spec(expression);
    expressionEndsAtMs_ = nowMs;
    for (uint8_t index = 0; index < expressionSpec.keyframeCount; ++index) {
      expressionEndsAtMs_ += expressionSpec.keyframes[index].transitionMs +
                             expressionSpec.keyframes[index].holdMs;
    }
  }
  scheduleNextBlink(nowMs, true);
  startKeyframe(0, nowMs, firstTransitionMs);
  forceRender_ = true;
}

void AvatarEngine::startKeyframe(uint8_t index, uint32_t nowMs,
                                 uint16_t transitionOverrideMs) {
  const ExpressionSpec& expression = spec(targetExpression_);
  activeKeyframeIndex_ = std::min<uint8_t>(index, expression.keyframeCount - 1);
  const Keyframe& keyframe = expression.keyframes[activeKeyframeIndex_];
  fromPose_ = currentPose_;
  targetPose_ = keyframe.pose;
  transitionStartedMs_ = nowMs;
  transitionDurationMs_ = transitionOverrideMs == 0
                              ? keyframe.transitionMs
                              : transitionOverrideMs;
  transitionEasing_ = keyframe.easing;
}

void AvatarEngine::advanceTimeline(uint32_t nowMs) {
  if (playbackComplete_) return;

  const ExpressionSpec& expression = spec(targetExpression_);
  const Keyframe& keyframe = expression.keyframes[activeKeyframeIndex_];
  const uint32_t keyframeEndsAt =
      transitionStartedMs_ + transitionDurationMs_ + keyframe.holdMs;
  if (!reached(nowMs, keyframeEndsAt)) return;

  const int nextIndex =
      static_cast<int>(activeKeyframeIndex_) + playbackDirection_;
  if (nextIndex >= 0 && nextIndex < expression.keyframeCount) {
    startKeyframe(static_cast<uint8_t>(nextIndex), nowMs);
    return;
  }

  if (activePlaybackMode_ == PlaybackMode::Loop) {
    playbackDirection_ = 1;
    startKeyframe(0, nowMs);
  } else if (activePlaybackMode_ == PlaybackMode::PingPong &&
             expression.keyframeCount > 1) {
    playbackDirection_ = -playbackDirection_;
    const int reflectedIndex =
        static_cast<int>(activeKeyframeIndex_) + playbackDirection_;
    startKeyframe(static_cast<uint8_t>(reflectedIndex), nowMs);
  } else {
    completePlayback(nowMs);
  }
}

void AvatarEngine::completePlayback(uint32_t nowMs) {
  playbackComplete_ = true;
  if (returnToBase_) {
    Serial.printf("Return to base: %s\n", spec(baseExpression_).name);
    play(baseExpression_, nowMs, spec(baseExpression_).defaultPlaybackMode,
         false);
  }
}

ExpressionId AvatarEngine::adjacentExpression(int8_t direction) const {
  int index = static_cast<int>(browseExpression_) + (direction < 0 ? -1 : 1);
  if (index >= static_cast<int>(ExpressionId::Count)) index = 1;
  if (index <= 0) index = static_cast<int>(ExpressionId::Count) - 1;
  return static_cast<ExpressionId>(index);
}

void AvatarEngine::next(uint32_t nowMs, uint16_t firstTransitionMs) {
  show(adjacentExpression(1), nowMs, true, firstTransitionMs);
}

void AvatarEngine::previous(uint32_t nowMs, uint16_t firstTransitionMs) {
  show(adjacentExpression(-1), nowMs, true, firstTransitionMs);
}

bool AvatarEngine::showFromCommand(const String& rawCommand, uint32_t nowMs) {
  String command = rawCommand;
  command.trim();
  command.toLowerCase();

  PlaybackMode requestedMode = PlaybackMode::Once;
  bool hasPlaybackOverride = false;
  if (command.startsWith("loop ")) {
    requestedMode = PlaybackMode::Loop;
    hasPlaybackOverride = true;
    command.remove(0, 5);
    command.trim();
  } else if (command.startsWith("pingpong ")) {
    requestedMode = PlaybackMode::PingPong;
    hasPlaybackOverride = true;
    command.remove(0, 9);
    command.trim();
  } else if (command.startsWith("once ")) {
    requestedMode = PlaybackMode::Once;
    hasPlaybackOverride = true;
    command.remove(0, 5);
    command.trim();
  }

  ExpressionId expression = ExpressionId::Idle;
  if (command == "idle" || command == "neutral") {
    expression = ExpressionId::Idle;
  } else if (command == "listening" || command == "listen") {
    expression = ExpressionId::Listening;
  } else if (command == "thinking" || command == "think") {
    expression = ExpressionId::Thinking;
  } else if (command == "happy" || command == "smile") {
    expression = ExpressionId::Happy;
  } else if (command == "excited" || command == "excite") {
    expression = ExpressionId::Excited;
  } else if (command == "curious" || command == "curiosity") {
    expression = ExpressionId::Curious;
  } else if (command == "confused" || command == "confuse") {
    expression = ExpressionId::Confused;
  } else if (command == "angry") {
    expression = ExpressionId::Angry;
  } else if (command == "surprised" || command == "surprise") {
    expression = ExpressionId::Surprised;
  } else if (command == "sad") {
    expression = ExpressionId::Sad;
  } else if (command == "sleepy" || command == "sleep") {
    expression = ExpressionId::Sleepy;
  } else if (command == "dizzy") {
    expression = ExpressionId::Dizzy;
  } else if (command == "wink") {
    expression = ExpressionId::Wink;
  } else if (command == "squint") {
    expression = ExpressionId::Squint;
  } else if (command == "cozy") {
    expression = ExpressionId::Cozy;
  } else if (command == "pout") {
    expression = ExpressionId::Pout;
  } else if (command == "sweat") {
    expression = ExpressionId::Sweat;
  } else {
    return false;
  }

  if (hasPlaybackOverride) {
    play(expression, nowMs, requestedMode, false);
  } else {
    show(expression, nowMs, !spec(expression).persistent);
  }
  return true;
}

void AvatarEngine::setTouchTarget(int16_t screenX, int16_t screenY) {
  if (!ready_) return;
  const float halfWidth = std::max(1.0f, M5.Display.width() * 0.5f);
  const float halfHeight = std::max(1.0f, M5.Display.height() * 0.5f);
  const float normalizedX = std::max(
      -1.0f, std::min(1.0f, (screenX - halfWidth) / halfWidth));
  const float normalizedY = std::max(
      -1.0f, std::min(1.0f, (screenY - halfHeight) / halfHeight));
  touchTargetX_ = normalizedX * kTouchTravelX;
  touchTargetY_ = normalizedY * kTouchTravelY;
  touchActive_ = true;
}

void AvatarEngine::releaseTouch() {
  touchActive_ = false;
}

void AvatarEngine::setSwipeOffset(float screenDeltaX, float screenDeltaY,
                                  int8_t previewDirection) {
  swipeActive_ = true;
  swipeTargetX_ = std::max(-130.0f, std::min(130.0f, screenDeltaX * 0.96f));
  swipeTargetY_ = std::max(-115.0f, std::min(115.0f, screenDeltaY * 0.90f));
  swipePreviewTarget_ = previewDirection == 0
                            ? 0.0f
                            : std::min(0.34f,
                                       fabsf(screenDeltaX) / 52.0f * 0.34f);
  swipePreviewDirection_ = previewDirection;
}

void AvatarEngine::releaseSwipe() {
  swipeActive_ = false;
  swipeTargetX_ = 0.0f;
  swipeTargetY_ = 0.0f;
  swipePreviewTarget_ = 0.0f;
}

void AvatarEngine::commitSwipe(int8_t direction, uint32_t nowMs,
                               uint16_t firstTransitionMs) {
  if (!ready_ || direction == 0) return;

  const ExpressionId target = adjacentExpression(direction);
  const Pose& previewPose = spec(target).keyframes[0].pose;
  if (swipePreviewAmount_ > 0.01f) {
    currentPose_ = interpolate(currentPose_, previewPose,
                               swipePreviewAmount_, Easing::Smooth);
  }
  // Keep the swipe offset active after the expression changes. The same
  // finger may continue moving, so the new face must remain attached to it
  // until releaseSwipe() is called on finger-up.
  swipePreviewAmount_ = 0.0f;
  swipePreviewTarget_ = 0.0f;
  swipePreviewDirection_ = 0;
  show(target, nowMs, true, firstTransitionMs);
}

void AvatarEngine::setTiltTarget(float normalizedX, float normalizedY,
                                 float motionLeadX, float motionLeadY) {
  tiltTargetX_ = std::max(-1.0f, std::min(1.0f, normalizedX)) * kTiltTravelX;
  tiltTargetY_ = std::max(-1.0f, std::min(1.0f, normalizedY)) * kTiltTravelY;
  tiltLeadTargetX_ =
      std::max(-1.0f, std::min(1.0f, motionLeadX)) * kTiltLeadTravelX;
  tiltLeadTargetY_ =
      std::max(-1.0f, std::min(1.0f, motionLeadY)) * kTiltLeadTravelY;
}

void AvatarEngine::setShakeTarget(float normalizedX, float normalizedY,
                                  float intensity) {
  shakeIntensityTarget_ = clamp01(intensity);
  shakeTargetX_ = std::max(-1.0f, std::min(1.0f, normalizedX)) *
                  kShakeTravelX * shakeIntensityTarget_;
  shakeTargetY_ = std::max(-1.0f, std::min(1.0f, normalizedY)) *
                  kShakeTravelY * shakeIntensityTarget_;
}

void AvatarEngine::updateInteraction(uint32_t nowMs) {
  if (lastInteractionUpdateMs_ == 0) {
    lastInteractionUpdateMs_ = nowMs;
    return;
  }

  const float elapsedSeconds = std::min(
      0.033f, std::max(0.001f, (nowMs - lastInteractionUpdateMs_) / 1000.0f));
  lastInteractionUpdateMs_ = nowMs;

  const float targetX =
      touchActive_ ? touchTargetX_ : tiltTargetX_ + tiltLeadTargetX_;
  const float targetY =
      touchActive_ ? touchTargetY_ : tiltTargetY_ + tiltLeadTargetY_;
  // A damped spring gives direct tracking while pressed and a short, visible
  // rebound when the finger leaves the glass. The values are in design space,
  // so the same feel is retained if the display resolution changes.
  const float stiffness = touchActive_ ? 150.0f : 185.0f;
  const float damping = touchActive_ ? 21.0f : 25.5f;
  interactionVelocityX_ +=
      ((targetX - interactionX_) * stiffness -
       interactionVelocityX_ * damping) * elapsedSeconds;
  interactionVelocityY_ +=
      ((targetY - interactionY_) * stiffness -
       interactionVelocityY_ * damping) * elapsedSeconds;
  interactionX_ += interactionVelocityX_ * elapsedSeconds;
  interactionY_ += interactionVelocityY_ * elapsedSeconds;

  // High-pass IMU acceleration drives a faster spring than ordinary tilt.
  // The small overshoot is intentional: the face appears to have mass instead
  // of merely copying the device position at the instant a shake begins.
  constexpr float kShakeStiffness = 235.0f;
  constexpr float kShakeDamping = 18.0f;
  shakeVelocityX_ +=
      ((shakeTargetX_ - shakeOffsetX_) * kShakeStiffness -
       shakeVelocityX_ * kShakeDamping) * elapsedSeconds;
  shakeVelocityY_ +=
      ((shakeTargetY_ - shakeOffsetY_) * kShakeStiffness -
       shakeVelocityY_ * kShakeDamping) * elapsedSeconds;
  shakeOffsetX_ += shakeVelocityX_ * elapsedSeconds;
  shakeOffsetY_ += shakeVelocityY_ * elapsedSeconds;
  shakeIntensity_ +=
      (shakeIntensityTarget_ - shakeIntensity_) *
      std::min(1.0f, elapsedSeconds * 13.0f);

  const float normalizedX = touchActive_
                                ? touchTargetX_ / kTouchTravelX
                                : tiltTargetX_ / kTiltTravelX;
  const float normalizedY = touchActive_
                                ? touchTargetY_ / kTouchTravelY
                                : tiltTargetY_ / kTiltTravelY;
  const float targetYaw = normalizedX * (touchActive_ ? 32.0f : 21.0f);
  const float targetPitch = normalizedY * (touchActive_ ? 24.0f : 16.0f);
  const float targetRoll = -normalizedX * (touchActive_ ? 7.0f : 4.0f);
  const float headStiffness = touchActive_ ? 46.0f : 15.0f;
  const float headDamping = touchActive_ ? 11.5f : 7.0f;

  const auto updateHeadAxis = [elapsedSeconds, headStiffness, headDamping](
                                  float target, float& value,
                                  float& velocity) {
    velocity += ((target - value) * headStiffness - velocity * headDamping) *
                elapsedSeconds;
    value += velocity * elapsedSeconds;
  };
  updateHeadAxis(targetYaw, headYaw_, headYawVelocity_);
  updateHeadAxis(targetPitch, headPitch_, headPitchVelocity_);
  updateHeadAxis(targetRoll, headRoll_, headRollVelocity_);

  if (swipeActive_) {
    swipeVelocityX_ = std::max(
        -900.0f, std::min(900.0f,
                          (swipeTargetX_ - swipeOffsetX_) / elapsedSeconds));
    swipeVelocityY_ = std::max(
        -900.0f, std::min(900.0f,
                          (swipeTargetY_ - swipeOffsetY_) / elapsedSeconds));
    swipeOffsetX_ = swipeTargetX_;
    swipeOffsetY_ = swipeTargetY_;
    swipePreviewAmount_ = swipePreviewTarget_;
  } else {
    constexpr float kSwipeReturnStiffness = 190.0f;
    constexpr float kSwipeReturnDamping = 24.0f;
    swipeVelocityX_ +=
        ((swipeTargetX_ - swipeOffsetX_) * kSwipeReturnStiffness -
         swipeVelocityX_ * kSwipeReturnDamping) * elapsedSeconds;
    swipeVelocityY_ +=
        ((swipeTargetY_ - swipeOffsetY_) * kSwipeReturnStiffness -
         swipeVelocityY_ * kSwipeReturnDamping) * elapsedSeconds;
    swipeOffsetX_ += swipeVelocityX_ * elapsedSeconds;
    swipeOffsetY_ += swipeVelocityY_ * elapsedSeconds;
    swipePreviewAmount_ +=
        (swipePreviewTarget_ - swipePreviewAmount_) *
        std::min(1.0f, elapsedSeconds * 18.0f);
    if (swipePreviewAmount_ < 0.005f) swipePreviewDirection_ = 0;
  }

  const float tiltMagnitude =
      std::min(1.0f, sqrtf(normalizedX * normalizedX +
                           normalizedY * normalizedY));
  const float tiltControl = clamp01((tiltMagnitude - 0.06f) / 0.40f);
  const float attentionTarget =
      touchActive_ ? 0.08f : 1.0f - tiltControl * 0.90f;
  attentionWeight_ +=
      (attentionTarget - attentionWeight_) *
      std::min(1.0f, elapsedSeconds * (touchActive_ ? 8.0f : 3.5f));
}

void AvatarEngine::invalidate() {
  forceRender_ = true;
  requiresFullClear_ = true;
  previousLeftBounds_.valid = false;
  previousRightBounds_.valid = false;
  previousCustomBounds_.valid = false;
  nextFrameUs_ = 0;
}

void AvatarEngine::scheduleNextBlink(uint32_t nowMs, bool useInitialDelay) {
  const BlinkSettings& blink = spec(targetExpression_).blink;
  blinkStartedMs_ = 0;
  if (!blink.enabled) {
    nextBlinkAtMs_ = 0;
    return;
  }

  uint32_t delayMs = blink.initialDelayMs;
  if (!useInitialDelay) {
    delayMs = blink.minIntervalMs;
    if (blink.maxIntervalMs > blink.minIntervalMs) {
      delayMs += random(0, blink.maxIntervalMs - blink.minIntervalMs + 1);
    }
  }
  nextBlinkAtMs_ = nowMs + delayMs;
}

float AvatarEngine::blinkScale(uint32_t nowMs) {
  const BlinkSettings& blink = spec(targetExpression_).blink;
  if (!blink.enabled) return 1.0f;

  if (blinkStartedMs_ == 0 && reached(nowMs, nextBlinkAtMs_)) {
    blinkStartedMs_ = nowMs;
  }
  if (blinkStartedMs_ == 0) return 1.0f;

  const uint32_t elapsed = nowMs - blinkStartedMs_;
  const uint32_t durationMs = blink.closeMs + blink.openMs;
  if (durationMs == 0 || elapsed >= durationMs) {
    scheduleNextBlink(nowMs, false);
    return 1.0f;
  }
  constexpr float kClosedScale = 0.08f;
  if (elapsed < blink.closeMs) {
    const float progress = smootherStep(
        elapsed / static_cast<float>(std::max<uint16_t>(1, blink.closeMs)));
    return 1.0f + (kClosedScale - 1.0f) * progress;
  }
  const float progress = smootherStep(
      (elapsed - blink.closeMs) /
      static_cast<float>(std::max<uint16_t>(1, blink.openMs)));
  return kClosedScale + (1.0f - kClosedScale) * progress;
}

void AvatarEngine::drawEye(const EyePose& eye, float centerX, float centerY,
                           float blink) {
  const float eyeX = centerX + eye.x;
  const float eyeY = centerY + eye.y;
  const int width = std::max(4, static_cast<int>(lroundf(eye.width)));
  const int height =
      std::max(4, static_cast<int>(lroundf(eye.height * blink)));
  const int left = lroundf(eyeX - width * 0.5f);
  const int top = lroundf(eyeY - height * 0.5f);
  const int radius = std::max(
      2, static_cast<int>(lroundf(std::min(width, height) * 0.5f *
                                  clamp01(eye.roundness))));

  const bool canRotate = fabsf(eye.angle) > 0.25f &&
                         eye.upperLid < 0.01f && eye.lowerLid < 0.01f &&
                         eye.browOpacity < 0.01f && eye.roundness > 0.92f;
  if (canRotate) {
    const float angle = eye.angle * kPi / 180.0f;
    const bool vertical = height >= width;
    const float major = vertical ? height : width;
    const float minor = vertical ? width : height;
    const float lineLength = std::max(0.0f, major - minor);
    const float axisX = vertical ? -sinf(angle) : cosf(angle);
    const float axisY = vertical ? cosf(angle) : sinf(angle);
    if (lineLength < 1.0f) {
      const int circleRadius =
          std::max(2, static_cast<int>(lroundf(minor * 0.5f)));
      M5.Display.fillCircle(lroundf(eyeX), lroundf(eyeY), circleRadius + 1,
                            kEyeEdgeColor);
      M5.Display.fillCircle(lroundf(eyeX), lroundf(eyeY), circleRadius,
                            kEyeColor);
    } else {
      const float halfLine = lineLength * 0.5f;
      const float radius = std::max(2.0f, minor * 0.5f);
      const float startX = eyeX - axisX * halfLine;
      const float startY = eyeY - axisY * halfLine;
      const float endX = eyeX + axisX * halfLine;
      const float endY = eyeY + axisY * halfLine;
      const auto fillCapsule = [&](float capsuleRadius, uint16_t color) {
        const float perpendicularX = -axisY * capsuleRadius;
        const float perpendicularY = axisX * capsuleRadius;
        const int16_t startLeftX = lroundf(startX + perpendicularX);
        const int16_t startLeftY = lroundf(startY + perpendicularY);
        const int16_t startRightX = lroundf(startX - perpendicularX);
        const int16_t startRightY = lroundf(startY - perpendicularY);
        const int16_t endLeftX = lroundf(endX + perpendicularX);
        const int16_t endLeftY = lroundf(endY + perpendicularY);
        const int16_t endRightX = lroundf(endX - perpendicularX);
        const int16_t endRightY = lroundf(endY - perpendicularY);
        M5.Display.fillTriangle(startLeftX, startLeftY, startRightX,
                                startRightY, endLeftX, endLeftY, color);
        M5.Display.fillTriangle(startRightX, startRightY, endRightX,
                                endRightY, endLeftX, endLeftY, color);
        const int capRadius =
            std::max(2, static_cast<int>(lroundf(capsuleRadius)));
        M5.Display.fillCircle(lroundf(startX), lroundf(startY), capRadius,
                              color);
        M5.Display.fillCircle(lroundf(endX), lroundf(endY), capRadius, color);
      };
      fillCapsule(radius + 1.2f, kEyeEdgeColor);
      fillCapsule(radius, kEyeColor);
    }
  } else {
    M5.Display.fillRoundRect(left - 1, top - 1, width + 2, height + 2,
                             radius + 1, kEyeEdgeColor);
    M5.Display.fillRoundRect(left, top, width, height, radius, kEyeColor);
  }

  const int upperCover = lroundf(clamp01(eye.upperLid) * height);
  if (upperCover > 0) {
    M5.Display.fillRect(left - 1, top - 1, width + 2, upperCover + 1,
                        kBackground);
  }
  const int upperTilt =
      lroundf(fabsf(eye.upperLidTilt) * height * 0.34f);
  if (upperTilt > 0) {
    const int lidY = top + upperCover;
    if (eye.upperLidTilt > 0.0f) {
      M5.Display.fillTriangle(left, lidY, left + width, lidY,
                              left + width, lidY + upperTilt, kBackground);
      M5.Display.drawLine(left, lidY, left + width, lidY + upperTilt,
                          kEyeEdgeColor);
    } else {
      M5.Display.fillTriangle(left, lidY + upperTilt, left, lidY,
                              left + width, lidY, kBackground);
      M5.Display.drawLine(left, lidY + upperTilt, left + width, lidY,
                          kEyeEdgeColor);
    }
  }

  const int lowerCover = lroundf(clamp01(eye.lowerLid) * height);
  if (lowerCover > 0) {
    M5.Display.fillRect(left - 1, top + height - lowerCover, width + 2,
                        lowerCover + 1, kBackground);
  }

  const float browOpacity = clamp01(eye.browOpacity);
  if (browOpacity > 0.01f) {
    const float browLength = eye.width * 0.88f;
    const float radians = eye.browTilt * kPi / 180.0f;
    const float dx = cosf(radians) * browLength * 0.5f;
    const float dy = sinf(radians) * browLength * 0.5f;
    const float browCenterY = eyeY + eye.browY;
    const float browRadius =
        std::max(2.0f, std::min(eye.width, eye.height) * 0.04f);
    const uint8_t brightness =
        static_cast<uint8_t>(160.0f + 95.0f * browOpacity);
    const uint16_t browColor =
        M5.Display.color565(brightness, brightness, brightness);
    M5.Display.drawWideLine(lroundf(eyeX - dx), lroundf(browCenterY - dy),
                            lroundf(eyeX + dx), lroundf(browCenterY + dy),
                            browRadius, browColor);
  }
}

void AvatarEngine::drawDizzyEyePattern(const EyePose& eye, float centerX,
                                       float centerY, int8_t side,
                                       uint32_t nowMs) {
  const float eyeX = centerX + eye.x;
  const float eyeY = centerY + eye.y;
  const float radius = std::min(eye.width, eye.height) * 0.5f;
  if (radius < 8.0f) return;

  // Alternating black and white discs create concentric bands. Each smaller
  // disc has a slightly different orbit, turning regular rings into an
  // off-centre vortex that remains readable on a pure-black background.
  const float time = nowMs / 1000.0f;
  const float phase = time * (3.0f + shakeIntensity_ * 1.8f) +
                      (side > 0 ? kPi : 0.0f);
  constexpr float kRadiusScale[] = {0.74f, 0.58f, 0.43f, 0.29f, 0.14f};
  constexpr uint16_t kColors[] = {kBackground, kEyeColor, kBackground,
                                  kEyeColor, kBackground};

  for (uint8_t index = 0; index < 5; ++index) {
    const float orbit = radius * (0.025f + index * 0.014f);
    const float layerPhase = phase + index * 0.82f;
    const int layerX = lroundf(eyeX + cosf(layerPhase) * orbit);
    const int layerY = lroundf(eyeY + sinf(layerPhase) * orbit);
    const int layerRadius =
        std::max(2, static_cast<int>(lroundf(radius * kRadiusScale[index])));
    M5.Display.fillCircle(layerX, layerY, layerRadius + 1, kEyeEdgeColor);
    M5.Display.fillCircle(layerX, layerY, layerRadius, kColors[index]);
  }
}

void AvatarEngine::drawDizzyLightning(const EyePose& eye, float centerX,
                                      float centerY, int8_t side,
                                      uint32_t nowMs) {
  const uint8_t periodSlots = shakeIntensity_ > 0.55f ? 7 : 12;
  const uint8_t sideOffset = side > 0 ? periodSlots / 2 : 0;
  const uint8_t slot = (nowMs / 85 + sideOffset) % periodSlots;
  if (slot > 1) return;

  const float eyeX = centerX + eye.x;
  const float eyeY = centerY + eye.y;
  const float radius = std::max(eye.width, eye.height) * 0.5f;
  const int direction = side < 0 ? -1 : 1;
  const int x0 = lroundf(eyeX + direction * radius * 0.72f);
  const int y0 = lroundf(eyeY - radius * 0.48f);
  const int x1 = x0 + direction * 9;
  const int y1 = y0 - 8;
  const int x2 = x1 - direction * 4;
  const int y2 = y1 - 9;
  const int x3 = x2 + direction * 11;
  const int y3 = y2 - 9;

  const auto drawBoltSegment = [](int startX, int startY, int endX,
                                  int endY) {
    M5.Display.drawLine(startX - 1, startY, endX - 1, endY, kEyeEdgeColor);
    M5.Display.drawLine(startX + 1, startY, endX + 1, endY, kEyeEdgeColor);
    M5.Display.drawLine(startX, startY, endX, endY, kEyeColor);
  };
  drawBoltSegment(x0, y0, x1, y1);
  drawBoltSegment(x1, y1, x2, y2);
  drawBoltSegment(x2, y2, x3, y3);
}

bool AvatarEngine::isCustomExpression(ExpressionId expression) {
  return expression == ExpressionId::Wink ||
         expression == ExpressionId::Squint ||
         expression == ExpressionId::Cozy ||
         expression == ExpressionId::Pout ||
         expression == ExpressionId::Sweat;
}

namespace {

// Stroke geometry for the custom expressions is authored in screen
// percentages of the 466 x 466 face (matching 鸠鸠's reference drawings)
// and then mapped into the design space so face offsets, swipe and shake
// move it exactly like the procedural eyes.
constexpr float kCustomStrokeRadius = 27.0f;  // ~25 px stroke on 466 px

struct CustomCanvas {
  float centerX;
  float centerY;
  float unit;  // pixels per design unit
  float minX = 1e9f;
  float minY = 1e9f;
  float maxX = -1e9f;
  float maxY = -1e9f;

  float px(float designX) const { return centerX + designX * unit; }
  float py(float designY) const { return centerY + designY * unit; }
  float screenToDesignX(float percent) const {
    return (percent / 100.0f - 0.5f) * kDesignSize;
  }
  float screenToDesignY(float percent) const {
    return (percent / 100.0f - 0.5f) * kDesignSize;
  }
  void include(float designX, float designY, float radiusDesign) {
    minX = std::min(minX, px(designX) - radiusDesign * unit);
    maxX = std::max(maxX, px(designX) + radiusDesign * unit);
    minY = std::min(minY, py(designY) - radiusDesign * unit);
    maxY = std::max(maxY, py(designY) + radiusDesign * unit);
  }
};


// ---------------------------------------------------------------------------
// v3: animated custom stroke expressions (鸠鸠's wink / squint / cozy / pout /
// sweat). Each face is a small set of polylines in screen-percent space; every
// frame the polylines are rebuilt from the elapsed expression time, so the
// strokes can morph, bounce, breathe and sway instead of being stamped once.
// Entering morphs the previous eyes (or previous custom strokes) into the new
// shape with an elastic spring; leaving morphs the strokes back into the base
// eyes just before the return, so nothing pops.
// ---------------------------------------------------------------------------

constexpr uint8_t kCustomMaxPoints = 16;
constexpr uint8_t kCustomMaxStrokes = 6;
constexpr uint32_t kCustomEnterMs = 460;
constexpr uint32_t kCustomExitMs = 340;

struct CustomStroke {
  float x[kCustomMaxPoints];
  float y[kCustomMaxPoints];
  uint8_t count = 0;
  float radius = kCustomStrokeRadius;  // design units
  float alpha = 1.0f;                  // 0..1 visibility (sweat drop loop)
};

struct CustomShape {
  CustomStroke strokes[kCustomMaxStrokes];
  uint8_t count = 0;
};

float pctFromDesign(float design) { return design / 10.0f + 50.0f; }

float customSpring(float progress) {
  // Same under-damped spring the original keyframes use for their entrances.
  if (progress >= 1.0f) return 1.0f;
  if (progress <= 0.0f) return 0.0f;
  return 1.0f - expf(-6.5f * progress) * cosf(10.0f * progress);
}

// Elastic pop that starts at 0, overshoots and settles at 1 (for parts that
// grow in, like the sweat drop and the little mouth).
float customPop(float progress) {
  if (progress >= 1.0f) return 1.0f;
  if (progress <= 0.0f) return 0.0f;
  return 1.0f - expf(-5.5f * progress) * cosf(9.0f * progress);
}

void strokeAdd(CustomStroke& stroke, float x, float y) {
  if (stroke.count >= kCustomMaxPoints) return;
  stroke.x[stroke.count] = x;
  stroke.y[stroke.count] = y;
  ++stroke.count;
}

CustomStroke& shapeAdd(CustomShape& shape, float radius = kCustomStrokeRadius) {
  CustomStroke& stroke = shape.strokes[shape.count < kCustomMaxStrokes
                                           ? shape.count
                                           : kCustomMaxStrokes - 1];
  if (shape.count < kCustomMaxStrokes) ++shape.count;
  stroke = CustomStroke{};
  stroke.radius = radius;
  return stroke;
}

void addSegment(CustomShape& shape, float x0, float y0, float x1, float y1,
                float radius = kCustomStrokeRadius) {
  CustomStroke& stroke = shapeAdd(shape, radius);
  strokeAdd(stroke, x0, y0);
  strokeAdd(stroke, x1, y1);
}

void addPolyline(CustomShape& shape, const float* xs, const float* ys,
                 uint8_t count, float radius = kCustomStrokeRadius) {
  CustomStroke& stroke = shapeAdd(shape, radius);
  for (uint8_t i = 0; i < count; ++i) strokeAdd(stroke, xs[i], ys[i]);
}

// U arc opening upward (cozy eyes), sampled like v2's drawCustomU.
void addUArc(CustomShape& shape, float centerX, float topY, float bottomY,
             float width) {
  constexpr int kSegments = 14;
  CustomStroke& stroke = shapeAdd(shape);
  const float halfWidth = width * 0.5f;
  const float depth = bottomY - topY;
  for (int index = 0; index <= kSegments; ++index) {
    const float t = kPi * (1.0f - index / static_cast<float>(kSegments));
    strokeAdd(stroke, centerX + cosf(t) * halfWidth, topY + sinf(t) * depth);
  }
}

// Move / scale / rotate a stroke around a pivot (percent space).
void transformStroke(CustomStroke& stroke, float pivotX, float pivotY,
                     float scaleX, float scaleY, float degrees, float dx,
                     float dy) {
  const float radians = degrees * kPi / 180.0f;
  const float c = cosf(radians);
  const float s = sinf(radians);
  for (uint8_t i = 0; i < stroke.count; ++i) {
    const float px = (stroke.x[i] - pivotX) * scaleX;
    const float py = (stroke.y[i] - pivotY) * scaleY;
    stroke.x[i] = pivotX + px * c - py * s + dx;
    stroke.y[i] = pivotY + px * s + py * c + dy;
  }
}

void strokeCentroid(const CustomStroke& stroke, float& cx, float& cy) {
  cx = 0.0f;
  cy = 0.0f;
  if (stroke.count == 0) return;
  for (uint8_t i = 0; i < stroke.count; ++i) {
    cx += stroke.x[i];
    cy += stroke.y[i];
  }
  cx /= stroke.count;
  cy /= stroke.count;
}

// Point at normalized arc position u (0..1) along a stroke.
void strokeSample(const CustomStroke& stroke, float u, float& x, float& y) {
  if (stroke.count == 0) {
    x = 50.0f;
    y = 50.0f;
    return;
  }
  if (stroke.count == 1) {
    x = stroke.x[0];
    y = stroke.y[0];
    return;
  }
  float total = 0.0f;
  for (uint8_t i = 1; i < stroke.count; ++i) {
    total += hypotf(stroke.x[i] - stroke.x[i - 1], stroke.y[i] - stroke.y[i - 1]);
  }
  if (total < 1e-4f) {
    x = stroke.x[0];
    y = stroke.y[0];
    return;
  }
  float target = clamp01(u) * total;
  for (uint8_t i = 1; i < stroke.count; ++i) {
    const float length = hypotf(stroke.x[i] - stroke.x[i - 1],
                                stroke.y[i] - stroke.y[i - 1]);
    if (target <= length || i == stroke.count - 1) {
      const float f = length < 1e-4f ? 0.0f : std::min(1.0f, target / length);
      x = mixFloat(stroke.x[i - 1], stroke.x[i], f);
      y = mixFloat(stroke.y[i - 1], stroke.y[i], f);
      return;
    }
    target -= length;
  }
  x = stroke.x[stroke.count - 1];
  y = stroke.y[stroke.count - 1];
}

// A procedural eye drawn as one capsule stroke: same centre line, same
// thickness and same angle, so it matches drawEye()'s rounded silhouette.
CustomStroke eyeAsStroke(const AvatarEngine::EyePose& eye, float blink) {
  CustomStroke stroke;
  const float width = std::max(4.0f, eye.width);
  const float height = std::max(4.0f, eye.height * std::max(0.08f, blink));
  const bool tall = height >= width;
  const float radius = std::min(width, height) * 0.5f;
  const float halfCore = std::max(0.0f, (std::max(width, height) - std::min(width, height)) * 0.5f);
  const float radians = eye.angle * kPi / 180.0f;
  // Long axis: vertical (0, 1) for tall eyes, horizontal (1, 0) for flat ones.
  const float ax = tall ? 0.0f : 1.0f;
  const float ay = tall ? 1.0f : 0.0f;
  const float dx = (ax * cosf(radians) - ay * sinf(radians)) * halfCore;
  const float dy = (ax * sinf(radians) + ay * cosf(radians)) * halfCore;
  const float cx = pctFromDesign(eye.x);
  const float cy = pctFromDesign(eye.y);
  strokeAdd(stroke, cx - dx / 10.0f, cy - dy / 10.0f);
  strokeAdd(stroke, cx + dx / 10.0f, cy + dy / 10.0f);
  stroke.radius = radius;
  return stroke;
}

CustomShape poseAsShape(const AvatarEngine::Pose& pose) {
  CustomShape shape;
  shape.strokes[0] = eyeAsStroke(pose.leftEye, 1.0f);
  shape.strokes[1] = eyeAsStroke(pose.rightEye, 1.0f);
  shape.count = 2;
  return shape;
}

// A stroke that has not appeared yet: collapsed onto a point, zero thickness.
CustomStroke collapsedStroke(float x, float y) {
  CustomStroke stroke;
  strokeAdd(stroke, x, y);
  strokeAdd(stroke, x, y);
  stroke.radius = 0.0f;
  stroke.alpha = 0.0f;
  return stroke;
}

// Morph shape a into shape b. Strokes are paired by index; a stroke missing on
// one side grows out of / shrinks into a point near where it belongs.
void morphShapes(const CustomShape& a, const CustomShape& b, float amount,
                 CustomShape& out) {
  out.count = 0;
  const uint8_t count = std::max(a.count, b.count);
  for (uint8_t index = 0; index < count && index < kCustomMaxStrokes; ++index) {
    CustomStroke from;
    CustomStroke to;
    if (index < a.count) {
      from = a.strokes[index];
    } else {
      float cx, cy;
      strokeCentroid(b.strokes[index], cx, cy);
      // Grow from the nearest point of the source shape (e.g. the drop grows
      // out of the right eye stroke).
      float bestX = cx, bestY = cy, best = 1e9f;
      for (uint8_t s = 0; s < a.count; ++s) {
        for (int k = 0; k <= 8; ++k) {
          float px, py;
          strokeSample(a.strokes[s], k / 8.0f, px, py);
          const float d = hypotf(px - cx, py - cy);
          if (d < best) { best = d; bestX = px; bestY = py; }
        }
      }
      from = collapsedStroke(bestX, bestY);
    }
    if (index < b.count) {
      to = b.strokes[index];
    } else {
      float cx, cy;
      strokeCentroid(a.strokes[index], cx, cy);
      float bestX = cx, bestY = cy, best = 1e9f;
      for (uint8_t s = 0; s < b.count; ++s) {
        for (int k = 0; k <= 8; ++k) {
          float px, py;
          strokeSample(b.strokes[s], k / 8.0f, px, py);
          const float d = hypotf(px - cx, py - cy);
          if (d < best) { best = d; bestX = px; bestY = py; }
        }
      }
      to = collapsedStroke(bestX, bestY);
    }
    // Keep polyline direction consistent so strokes don't twist while morphing.
    if (from.count >= 2 && to.count >= 2) {
      const float same = hypotf(from.x[0] - to.x[0], from.y[0] - to.y[0]) +
                         hypotf(from.x[from.count - 1] - to.x[to.count - 1],
                                from.y[from.count - 1] - to.y[to.count - 1]);
      const float flipped = hypotf(from.x[0] - to.x[to.count - 1],
                                   from.y[0] - to.y[to.count - 1]) +
                            hypotf(from.x[from.count - 1] - to.x[0],
                                   from.y[from.count - 1] - to.y[0]);
      if (flipped < same) {
        for (uint8_t i = 0; i < to.count / 2; ++i) {
          std::swap(to.x[i], to.x[to.count - 1 - i]);
          std::swap(to.y[i], to.y[to.count - 1 - i]);
        }
      }
    }

    const uint8_t samples =
        std::max<uint8_t>(2, std::max(from.count, to.count));
    CustomStroke& result = shapeAdd(out);
    for (uint8_t i = 0; i < samples; ++i) {
      const float u = i / static_cast<float>(samples - 1);
      float fx, fy, tx, ty;
      strokeSample(from, u, fx, fy);
      strokeSample(to, u, tx, ty);
      strokeAdd(result, mixFloat(fx, tx, amount), mixFloat(fy, ty, amount));
    }
    result.radius = std::max(0.0f, mixFloat(from.radius, to.radius, amount));
    result.alpha = clamp01(mixFloat(from.alpha, to.alpha, clamp01(amount)));
  }
}

// ---------------------------------------------------------------------------
// Per-expression animated shapes. t = seconds since the expression started.
// ---------------------------------------------------------------------------

void buildWink(CustomShape& shape, float t) {
  // Left eye: the original standard idle eye (155 x 360 design units, fully
  // rounded capsule), so the open eye of the wink matches the other faces.
  // It bobs, breathes and leans playfully like before; breathing scales the
  // whole eye uniformly so its proportions stay those of the original eye.
  {
    CustomStroke left = eyeAsStroke(
        makeEye(-225.0f, -15.0f, 155.0f, 360.0f), 1.0f);
    const float breathe = 1.0f + 0.035f * sinf(t * 3.1f);
    const float bob = sinf(t * 2.7f) * 1.2f;
    const float lean = sinf(t * 1.9f + 0.6f) * 4.0f;
    const float sway = sinf(t * 1.3f) * 1.0f;
    float cx, cy;
    strokeCentroid(left, cx, cy);
    transformStroke(left, cx, cy, breathe, breathe, lean, sway, bob);
    left.radius *= breathe;
    CustomStroke& slot = shapeAdd(shape);
    slot = left;
  }
  // Right eye: closed, slightly tilted bar. It gives a little elastic
  // "re-wink" every ~1.7 s: squeezes thinner/shorter, then springs back.
  {
    CustomStroke& right = shapeAdd(shape);
    strokeAdd(right, 58.0f, 51.5f);
    strokeAdd(right, 83.0f, 53.5f);
    const float cycle = fmodf(t + 0.35f, 1.7f);
    float squeeze = 0.0f;
    float hop = 0.0f;
    if (cycle < 0.62f) {
      const float u = cycle / 0.62f;
      // Quick close, springy release.
      squeeze = sinf(u * kPi) * (1.0f - 0.25f * u);
      hop = -sinf(u * kPi * 1.0f) * 1.6f + sinf(u * kPi * 2.0f) * 0.8f;
    }
    const float wobble = sinf(t * 3.3f) * 2.2f;
    const float bob = sinf(t * 2.7f + 1.2f) * 1.3f;
    transformStroke(right, 70.5f, 52.5f, 1.0f - 0.16f * squeeze,
                    1.0f - 0.10f * squeeze, wobble - 3.0f * squeeze, 0.0f,
                    bob + hop);
    right.radius = kCustomStrokeRadius * (1.0f + 0.10f * squeeze);
  }
}

void buildSquint(CustomShape& shape, float t) {
  // > <  rhythmic squish-and-stretch with a bouncy double beat.
  const float beat = sinf(t * 7.2f);
  const float bounce = beat + 0.30f * sinf(t * 14.4f + 0.4f);
  const float squeeze = 0.5f + 0.5f * bounce;  // ~0..1.15
  const float wiggle = sinf(t * 9.5f) * 1.8f;
  const float hop = -fabsf(sinf(t * 3.6f)) * 1.6f;
  const float lx[3] = {12.0f, 35.0f, 15.0f};
  const float ly[3] = {45.0f, 52.0f, 64.0f};
  const float rx[3] = {89.0f, 65.0f, 86.0f};
  const float ry[3] = {45.0f, 52.0f, 64.0f};
  CustomStroke& left = shapeAdd(shape);
  for (int i = 0; i < 3; ++i) strokeAdd(left, lx[i], ly[i]);
  CustomStroke& right = shapeAdd(shape);
  for (int i = 0; i < 3; ++i) strokeAdd(right, rx[i], ry[i]);
  // Squeeze inward toward the middle and stretch vertically, alternating.
  const float inward = 4.2f * squeeze;
  transformStroke(left, 23.5f, 54.0f, 1.0f - 0.14f * squeeze,
                  1.0f + 0.12f * squeeze, wiggle, inward, hop);
  transformStroke(right, 76.5f, 54.0f, 1.0f - 0.14f * squeeze,
                  1.0f + 0.12f * squeeze, -wiggle, -inward, hop);
}

void buildCozy(CustomShape& shape, float t) {
  // U U  gentle floating, swaying arcs with soft breathing.
  addUArc(shape, 25.0f, 41.0f, 58.0f, 20.0f);
  addUArc(shape, 74.0f, 42.0f, 59.0f, 22.0f);
  const float breath = 1.0f + 0.05f * sinf(t * 1.8f);
  for (uint8_t i = 0; i < 2; ++i) {
    const float phase = i == 0 ? 0.0f : 0.9f;
    const float cx = i == 0 ? 25.0f : 74.0f;
    const float cy = i == 0 ? 49.5f : 50.5f;
    const float bob = sinf(t * 2.1f + phase) * 2.6f;
    const float sway = sinf(t * 1.35f + phase * 0.5f) * 2.2f;
    const float rock = sinf(t * 1.6f + phase) * 5.0f;
    const float squash = 1.0f + 0.045f * sinf(t * 2.1f + phase + 1.0f);
    transformStroke(shape.strokes[i], cx, cy, breath / squash, breath * squash,
                    rock, sway, bob);
  }
}

void buildPout(CustomShape& shape, float t) {
  // / \  sulky droop that deepens and relaxes, with a tiny quiver and sway.
  addSegment(shape, 16.0f, 60.0f, 38.0f, 53.0f);
  addSegment(shape, 64.0f, 51.0f, 87.0f, 60.0f);
  const float droop = 0.5f + 0.5f * sinf(t * 1.5f - 1.2f);
  const float quiver = sinf(t * 17.0f) * 0.35f * (0.4f + 0.6f * droop);
  const float sway = sinf(t * 1.1f) * 1.6f;
  const float sigh = sinf(t * 1.5f - 1.2f) * 1.2f;
  for (uint8_t i = 0; i < 2; ++i) {
    CustomStroke& eye = shape.strokes[i];
    const bool left = i == 0;
    // Outer end is the lower, outer point; drooping pushes it further down
    // and the inner end slightly up, deepening the sad slant.
    const uint8_t outer = left ? 0 : 1;
    const uint8_t inner = left ? 1 : 0;
    eye.y[outer] += 3.4f * droop + quiver;
    eye.y[inner] -= 1.4f * droop - quiver * 0.5f;
    const float cx = left ? 27.0f : 75.5f;
    transformStroke(eye, cx, 56.0f, 1.0f, 1.0f, 0.0f,
                    sway + (left ? 1.0f : -1.0f) * 0.8f * droop,
                    sigh + 1.0f * droop);
  }
}

void buildSweat(CustomShape& shape, float t) {
  // - ^ -  flat eyes that shift and pulse.
  const float shift = sinf(t * 1.6f) * 1.4f;
  const float pulse = sinf(t * 2.8f) * 0.7f;
  const float tilt = sinf(t * 1.2f) * 1.6f;
  addSegment(shape, 13.0f, 54.0f, 36.0f, 55.0f);
  addSegment(shape, 64.0f, 56.0f, 89.0f, 55.0f);
  transformStroke(shape.strokes[0], 24.5f, 54.5f, 1.0f, 1.0f, tilt,
                  shift, pulse);
  transformStroke(shape.strokes[1], 76.5f, 55.5f, 1.0f, 1.0f, -tilt,
                  shift, -pulse * 0.6f);

  // Hollow sweat drop hanging under the right eye, sliding down and looping.
  {
    constexpr float kDropRadius = 16.0f;
    constexpr int kDropSegments = 10;
    CustomStroke& drop = shapeAdd(shape, kDropRadius);
    strokeAdd(drop, 79.0f, 57.5f);
    strokeAdd(drop, 78.5f, 63.0f);
    for (int index = 1; index <= kDropSegments; ++index) {
      const float a = kPi * index / static_cast<float>(kDropSegments);
      strokeAdd(drop, 84.5f - cosf(a) * 6.0f, 63.0f + sinf(a) * 6.0f);
    }
    strokeAdd(drop, 90.5f, 63.0f);
    strokeAdd(drop, 90.0f, 57.0f);
    // Loop: swell in place, slide down while stretching, shrink away at the
    // bottom, then a new drop swells at the top.
    constexpr float kLoopSeconds = 2.6f;
    const float u = fmodf(t + 0.2f, kLoopSeconds) / kLoopSeconds;
    float slide = 0.0f;
    float size = 1.0f;
    float stretch = 1.0f;
    if (u < 0.18f) {
      size = customPop(u / 0.18f);
    } else if (u < 0.78f) {
      const float s = (u - 0.18f) / 0.60f;
      slide = smootherStep(s) * 9.0f;
      stretch = 1.0f + 0.18f * sinf(s * kPi);
    } else {
      const float s = (u - 0.78f) / 0.22f;
      slide = 9.0f + s * 2.0f;
      size = 1.0f - smootherStep(s);
    }
    size = std::max(0.0f, size);
    const float wobble = sinf(t * 5.0f) * 0.4f;
    transformStroke(drop, 84.5f, 57.5f, std::max(0.02f, size),
                    std::max(0.02f, size * stretch), 0.0f, wobble, slide);
    drop.radius = kDropRadius * std::max(0.05f, size);
    drop.alpha = size;
  }

  // Small ^ mouth that bobs and occasionally twitches.
  {
    constexpr float kMouthRadius = 19.0f;
    CustomStroke& mouth = shapeAdd(shape, kMouthRadius);
    strokeAdd(mouth, 45.0f, 76.0f);
    strokeAdd(mouth, 50.0f, 70.0f);
    strokeAdd(mouth, 56.0f, 75.0f);
    const float bob = sinf(t * 3.4f) * 1.3f;
    const float cycle = fmodf(t, 1.9f);
    float twitch = 0.0f;
    if (cycle < 0.32f) twitch = sinf(cycle / 0.32f * kPi);
    const float scale = 1.0f + 0.10f * twitch;
    transformStroke(mouth, 50.5f, 73.5f, scale, scale + 0.08f * twitch,
                    sinf(t * 2.2f) * 3.0f + 4.0f * twitch,
                    twitch * 1.2f, bob - twitch * 0.8f);
  }
}

void buildCustomShape(ExpressionId expression, float t, CustomShape& shape) {
  shape.count = 0;
  switch (expression) {
    case ExpressionId::Wink: buildWink(shape, t); break;
    case ExpressionId::Squint: buildSquint(shape, t); break;
    case ExpressionId::Cozy: buildCozy(shape, t); break;
    case ExpressionId::Pout: buildPout(shape, t); break;
    case ExpressionId::Sweat: buildSweat(shape, t); break;
    default: break;
  }
}

uint16_t fadeWhite(float alpha) {
  const int level = static_cast<int>(lroundf(clamp01(alpha) * 255.0f));
  return M5.Display.color565(level, level, level);
}

// Filled capsule (thick line with round caps) built from two triangles and
// two circles. Unlike drawWideLine(), which scan-converts its bounding box
// with a sqrtf per pixel and writes pixel by pixel (and blends the
// antialiased fringe with a read-modify-write per pixel), these are plain
// span fills, so a stroke costs a small fraction of the time.
void fillCapsuleSpan(float x0, float y0, float x1, float y1, float radius,
                     uint16_t color) {
  const int capRadius = std::max(1, static_cast<int>(lroundf(radius)));
  const float dx = x1 - x0;
  const float dy = y1 - y0;
  const float length = sqrtf(dx * dx + dy * dy);
  if (length < 0.5f) {
    M5.Display.fillCircle(lroundf(x0), lroundf(y0), capRadius, color);
    return;
  }
  const float nx = -dy / length * radius;
  const float ny = dx / length * radius;
  const int16_t ax0 = static_cast<int16_t>(lroundf(x0 + nx));
  const int16_t ay0 = static_cast<int16_t>(lroundf(y0 + ny));
  const int16_t bx0 = static_cast<int16_t>(lroundf(x0 - nx));
  const int16_t by0 = static_cast<int16_t>(lroundf(y0 - ny));
  const int16_t ax1 = static_cast<int16_t>(lroundf(x1 + nx));
  const int16_t ay1 = static_cast<int16_t>(lroundf(y1 + ny));
  const int16_t bx1 = static_cast<int16_t>(lroundf(x1 - nx));
  const int16_t by1 = static_cast<int16_t>(lroundf(y1 - ny));
  M5.Display.fillTriangle(ax0, ay0, bx0, by0, ax1, ay1, color);
  M5.Display.fillTriangle(bx0, by0, bx1, by1, ax1, ay1, color);
  M5.Display.fillCircle(lroundf(x0), lroundf(y0), capRadius, color);
  M5.Display.fillCircle(lroundf(x1), lroundf(y1), capRadius, color);
}

void drawShapeStroke(CustomCanvas& canvas, const CustomStroke& stroke) {
  if (stroke.count == 0 || stroke.alpha < 0.04f || stroke.radius < 0.6f) {
    return;
  }
  const float radius = std::max(1.0f, stroke.radius * canvas.unit);
  const int capRadius = std::max(1, static_cast<int>(lroundf(radius)));
  const uint16_t edge = stroke.alpha >= 0.999f ? kEyeEdgeColor
                                               : fadeWhite(stroke.alpha * 0.45f);
  const uint16_t core = stroke.alpha >= 0.999f ? kEyeColor
                                               : fadeWhite(stroke.alpha);
  int sx[kCustomMaxPoints];
  int sy[kCustomMaxPoints];
  for (uint8_t i = 0; i < stroke.count; ++i) {
    const float dx = canvas.screenToDesignX(stroke.x[i]);
    const float dy = canvas.screenToDesignY(stroke.y[i]);
    sx[i] = lroundf(canvas.px(dx));
    sy[i] = lroundf(canvas.py(dy));
    canvas.include(dx, dy, stroke.radius + 1.5f);
  }
  // Same layering as before: a slightly wider grey silhouette, then the
  // white core on top, giving the same ~1 px soft edge.
  for (int pass = 0; pass < 2; ++pass) {
    const float passRadius = pass == 0 ? radius + 1.1f : radius;
    const int passCap = pass == 0 ? capRadius + 1 : capRadius;
    const uint16_t color = pass == 0 ? edge : core;
    if (stroke.count == 1) {
      M5.Display.fillCircle(sx[0], sy[0], passCap, color);
      continue;
    }
    for (uint8_t i = 1; i < stroke.count; ++i) {
      fillCapsuleSpan(static_cast<float>(sx[i - 1]),
                      static_cast<float>(sy[i - 1]),
                      static_cast<float>(sx[i]), static_cast<float>(sy[i]),
                      passRadius, color);
    }
  }
}

}  // namespace

// Last drawn custom pose and the shape captured when a custom expression
// started (file-scope because the shape types live in this TU only).
CustomShape lastCustomShape_;
bool lastCustomShapeValid_ = false;
CustomShape customEnterShape_;
bool customEnterCaptured_ = false;
uint32_t customEnterStartedMs_ = 0;
ExpressionId customEnterExpression_ = ExpressionId::Idle;

void AvatarEngine::drawCustomExpression(ExpressionId expression,
                                        float centerX, float centerY,
                                        float scale, DirtyRect& bounds,
                                        uint32_t nowMs) {
  const float t = (nowMs - expressionStartedMs_) / 1000.0f;

  // Capture what was on screen when this custom expression (re)started, so the
  // entrance can morph out of it.
  if (!customEnterCaptured_ || customEnterStartedMs_ != expressionStartedMs_ ||
      customEnterExpression_ != expression) {
    if (isCustomExpression(renderedExpression_) && lastCustomShapeValid_) {
      customEnterShape_ = lastCustomShape_;
    } else {
      customEnterShape_ = poseAsShape(fromPose_);
    }
    customEnterCaptured_ = true;
    customEnterStartedMs_ = expressionStartedMs_;
    customEnterExpression_ = expression;
  }

  CustomShape animated;
  buildCustomShape(expression, t, animated);
  // Keep the pure animated pose (not the morphed one) for a later switch to
  // another custom expression.
  lastCustomShape_ = animated;
  lastCustomShapeValid_ = true;

  CustomShape shown = animated;
  const uint32_t sinceStart = nowMs - expressionStartedMs_;
  if (sinceStart < kCustomEnterMs) {
    const float enter =
        customSpring(sinceStart / static_cast<float>(kCustomEnterMs));
    morphShapes(customEnterShape_, animated, enter, shown);
  }

  if (returnToBase_ && expressionEndsAtMs_ != 0) {
    const int32_t remainingMs =
        static_cast<int32_t>(expressionEndsAtMs_ - nowMs);
    if (remainingMs < static_cast<int32_t>(kCustomExitMs)) {
      const float exitAmount = smootherStep(
          1.0f - remainingMs / static_cast<float>(kCustomExitMs));
      const CustomShape baseShape = poseAsShape(spec(baseExpression_).keyframes[0].pose);
      CustomShape exited;
      morphShapes(shown, baseShape, exitAmount, exited);
      shown = exited;
    }
  }

  CustomCanvas canvas;
  canvas.centerX = centerX;
  canvas.centerY = centerY;
  canvas.unit = scale;
  for (uint8_t i = 0; i < shown.count; ++i) {
    drawShapeStroke(canvas, shown.strokes[i]);
  }

  constexpr int kPadding = 4;
  const bool any = canvas.maxX >= canvas.minX;
  const int left =
      std::max(0, static_cast<int>(floorf(canvas.minX)) - kPadding);
  const int top =
      std::max(0, static_cast<int>(floorf(canvas.minY)) - kPadding);
  const int right = std::min(M5.Display.width(),
                             static_cast<int>(ceilf(canvas.maxX)) + kPadding);
  const int bottom =
      std::min(M5.Display.height(),
               static_cast<int>(ceilf(canvas.maxY)) + kPadding);
  bounds = {static_cast<int16_t>(left), static_cast<int16_t>(top),
            static_cast<int16_t>(std::max(0, right - left)),
            static_cast<int16_t>(std::max(0, bottom - top)),
            any && right > left && bottom > top};
}

AvatarEngine::DirtyRect AvatarEngine::mergeRects(const DirtyRect& first,
                                                  const DirtyRect& second) {
  if (!first.valid) return second;
  if (!second.valid) return first;
  const int left = std::min<int>(first.x, second.x);
  const int top = std::min<int>(first.y, second.y);
  const int right = std::max<int>(first.x + first.width,
                                  second.x + second.width);
  const int bottom = std::max<int>(first.y + first.height,
                                   second.y + second.height);
  return {static_cast<int16_t>(left), static_cast<int16_t>(top),
          static_cast<int16_t>(right - left),
          static_cast<int16_t>(bottom - top), true};
}

AvatarEngine::DirtyRect AvatarEngine::eyeBounds(const EyePose& eye,
                                                 float centerX, float centerY,
                                                 float blink) const {
  const float eyeX = centerX + eye.x;
  const float eyeY = centerY + eye.y;
  const float radians = eye.angle * kPi / 180.0f;
  const float baseHalfWidth = eye.width * 0.5f;
  const float baseHalfHeight = eye.height * blink * 0.5f;
  float halfWidth = fabsf(cosf(radians)) * baseHalfWidth +
                    fabsf(sinf(radians)) * baseHalfHeight;
  float halfHeight = fabsf(sinf(radians)) * baseHalfWidth +
                     fabsf(cosf(radians)) * baseHalfHeight;
  float topExtent = halfHeight;

  if (eye.browOpacity > 0.01f) {
    const float browRadians = eye.browTilt * kPi / 180.0f;
    const float halfBrowWidth = fabsf(cosf(browRadians)) * eye.width * 0.44f;
    const float halfBrowHeight = fabsf(sinf(browRadians)) * eye.width * 0.44f +
                                 std::min(eye.width, eye.height) * 0.04f;
    halfWidth = std::max(halfWidth, halfBrowWidth);
    topExtent = std::max(topExtent, -eye.browY + halfBrowHeight);
  }

  constexpr int kPadding = 4;
  const int left = std::max(0, static_cast<int>(floorf(eyeX - halfWidth)) - kPadding);
  const int top = std::max(0, static_cast<int>(floorf(eyeY - topExtent)) - kPadding);
  const int right = std::min(M5.Display.width(),
                             static_cast<int>(ceilf(eyeX + halfWidth)) + kPadding);
  const int bottom = std::min(M5.Display.height(),
                              static_cast<int>(ceilf(eyeY + halfHeight)) + kPadding);
  return {static_cast<int16_t>(left), static_cast<int16_t>(top),
          static_cast<int16_t>(std::max(0, right - left)),
          static_cast<int16_t>(std::max(0, bottom - top)), true};
}

void AvatarEngine::clearDirtyRect(const DirtyRect& rect) {
  if (!rect.valid || rect.width <= 0 || rect.height <= 0) return;
  M5.Display.fillRect(rect.x, rect.y, rect.width, rect.height, kBackground);
}

void AvatarEngine::render(uint32_t nowMs) {
  const uint32_t renderStartedUs = micros();
  updateInteraction(nowMs);
  const int width = M5.Display.width();
  const int height = M5.Display.height();
  const float designScale = std::min(width, height) / kDesignSize;
  const float time = nowMs / 1000.0f;
  const ExpressionSpec& expression = spec(targetExpression_);
  const MotionSample lifeMotion = sampleMotion(kIdleMotion, time);
  const MotionSample emotionMotion = sampleMotion(expression.motion, time);

  float emotionBlend = 0.0f;
  if (targetExpression_ != ExpressionId::Idle) {
    emotionBlend = smootherStep(
        (nowMs - expressionStartedMs_) /
        static_cast<float>(std::max<uint16_t>(1, expression.motion.blendInMs)));
    if (returnToBase_ && expressionEndsAtMs_ != 0) {
      const int32_t remainingMs =
          static_cast<int32_t>(expressionEndsAtMs_ - nowMs);
      emotionBlend *= smootherStep(
          remainingMs /
          static_cast<float>(std::max<uint16_t>(1,
                                                expression.motion.blendOutMs)));
    }
  }

  const MotionSample motion =
      mixMotion(lifeMotion, emotionMotion, emotionBlend);
  Pose renderedPose = currentPose_;
  const ExpressionId previewExpression =
      swipePreviewDirection_ != 0 ? adjacentExpression(swipePreviewDirection_)
                                  : targetExpression_;
  if (swipePreviewDirection_ != 0 && swipePreviewAmount_ > 0.005f &&
      !isCustomExpression(previewExpression) &&
      !isCustomExpression(targetExpression_)) {
    const Pose& previewPose =
        spec(previewExpression).keyframes[0].pose;
    renderedPose = interpolate(renderedPose, previewPose,
                               swipePreviewAmount_, Easing::Smooth);
  }
  const float swipeTravel = std::min(
      1.0f, (fabsf(swipeOffsetX_) + fabsf(swipeOffsetY_) * 0.6f) / 110.0f);
  const float scale = renderedPose.faceScale * motion.scale *
                      (1.0f - swipeTravel * 0.025f) *
                      (1.0f - shakeIntensity_ * 0.018f);
  AttentionPose attention = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0, 0};
  if (targetExpression_ == ExpressionId::Idle) {
    attention = sampleIdleAttention(nowMs);
    attention.eyeX += microSaccade(nowMs, 17.29f) * 3.8f;
    attention.eyeY += microSaccade(nowMs, 31.73f) * 2.3f;
  }

  const float gazeX = motion.eyeX + interactionX_ + shakeOffsetX_ +
                      attention.eyeX * attentionWeight_;
  const float gazeY = motion.eyeY + interactionY_ + shakeOffsetY_ +
                      attention.eyeY * attentionWeight_;
  renderedPose.leftEye.x += gazeX;
  renderedPose.leftEye.y += gazeY;
  renderedPose.rightEye.x += gazeX;
  renderedPose.rightEye.y += gazeY;

  const float headYaw = renderedPose.headYaw + headYaw_ +
                        attention.yaw * attentionWeight_ +
                        shakeOffsetX_ / kShakeTravelX * 8.0f;
  const float headPitch = renderedPose.headPitch + headPitch_ +
                          attention.pitch * attentionWeight_ +
                          swipeOffsetY_ / 110.0f * 6.0f +
                          shakeOffsetY_ / kShakeTravelY * 6.0f;
  const float headRoll = renderedPose.headRoll + headRoll_ +
                         attention.roll * attentionWeight_ -
                         swipeOffsetX_ / 120.0f * 7.0f -
                         shakeOffsetX_ / kShakeTravelX * 10.0f;
  projectEyeOntoHead(renderedPose.leftEye, -1.0f, headYaw, headPitch,
                     headRoll);
  projectEyeOntoHead(renderedPose.rightEye, 1.0f, headYaw, headPitch,
                     headRoll);

  const float eyeScale = scale * designScale;
  const auto scaleEye = [eyeScale](EyePose& eye) {
    eye.x *= eyeScale;
    eye.y *= eyeScale;
    eye.width *= eyeScale;
    eye.height *= eyeScale;
    eye.browY *= eyeScale;
  };
  scaleEye(renderedPose.leftEye);
  scaleEye(renderedPose.rightEye);

  const int centerX =
      width / 2 +
      lroundf((renderedPose.faceX + motion.faceX) * designScale +
              swipeOffsetX_ + shakeOffsetX_ * designScale * 0.30f);
  const int centerY =
      height / 2 +
      lroundf((renderedPose.faceY + motion.faceY) * designScale +
              swipeOffsetY_ + shakeOffsetY_ * designScale * 0.30f);

  const float blink = blinkScale(nowMs);
  const bool customActive = isCustomExpression(targetExpression_);
  DirtyRect leftBounds =
      eyeBounds(renderedPose.leftEye, centerX, centerY, blink);
  DirtyRect rightBounds =
      eyeBounds(renderedPose.rightEye, centerX, centerY, blink);
  if (targetExpression_ == ExpressionId::Dizzy) {
    const auto expandForLightning = [width, height](DirtyRect& bounds) {
      constexpr int kEffectPadding = 28;
      const int left = std::max(0, bounds.x - kEffectPadding);
      const int top = std::max(0, bounds.y - kEffectPadding);
      const int right =
          std::min(width, bounds.x + bounds.width + kEffectPadding);
      const int bottom =
          std::min(height, bounds.y + bounds.height + kEffectPadding);
      bounds = {static_cast<int16_t>(left), static_cast<int16_t>(top),
                static_cast<int16_t>(right - left),
                static_cast<int16_t>(bottom - top), true};
    };
    expandForLightning(leftBounds);
    expandForLightning(rightBounds);
  }

  M5.Display.startWrite();
  DirtyRect customBounds{};
  if (requiresFullClear_) {
    M5.Display.fillScreen(kBackground);
    requiresFullClear_ = false;
  } else if (customActive || previousCustomBounds_.valid ||
             renderedExpression_ != targetExpression_) {
    // Custom stroke faces (and any expression switch) repaint the whole
    // face area: the union of everything drawn last frame and everything
    // drawn this frame, so no stroke or eye pixels are left behind.
    DirtyRect area = mergeRects(previousLeftBounds_, previousRightBounds_);
    area = mergeRects(area, previousCustomBounds_);
    if (!customActive) {
      area = mergeRects(area, leftBounds);
      area = mergeRects(area, rightBounds);
    } else {
      // Placeholder pose bounds still cover the old eyes while switching.
      area = mergeRects(area, leftBounds);
      area = mergeRects(area, rightBounds);
    }
    clearDirtyRect(area);
  } else {
    clearDirtyRect(mergeRects(previousLeftBounds_, leftBounds));
    clearDirtyRect(mergeRects(previousRightBounds_, rightBounds));
  }
  if (customActive) {
    // Follow touch / tilt like the procedural eyes do.
    drawCustomExpression(targetExpression_,
                         centerX + interactionX_ * designScale,
                         centerY + interactionY_ * designScale, eyeScale,
                         customBounds, nowMs);
    previousLeftBounds_ = DirtyRect{};
    previousRightBounds_ = DirtyRect{};
    previousCustomBounds_ = customBounds;
    renderedExpression_ = targetExpression_;
    M5.Display.endWrite();
    recordRenderMetrics(nowMs, renderStartedUs, micros());
    return;
  }
  drawEye(renderedPose.leftEye, centerX, centerY, blink);
  drawEye(renderedPose.rightEye, centerX, centerY, blink);
  if (targetExpression_ == ExpressionId::Dizzy) {
    drawDizzyEyePattern(renderedPose.leftEye, centerX, centerY, -1, nowMs);
    drawDizzyEyePattern(renderedPose.rightEye, centerX, centerY, 1, nowMs);
    drawDizzyLightning(renderedPose.leftEye, centerX, centerY, -1, nowMs);
    drawDizzyLightning(renderedPose.rightEye, centerX, centerY, 1, nowMs);
  }
  M5.Display.endWrite();

  previousLeftBounds_ = leftBounds;
  previousRightBounds_ = rightBounds;
  previousCustomBounds_ = DirtyRect{};
  renderedExpression_ = targetExpression_;
  recordRenderMetrics(nowMs, renderStartedUs, micros());
}

void AvatarEngine::recordRenderMetrics(uint32_t nowMs,
                                       uint32_t renderStartedUs,
                                       uint32_t renderFinishedUs) {
  const uint32_t renderTimeUs = renderFinishedUs - renderStartedUs;
  totalRenderTimeUs_ += renderTimeUs;
  maximumRenderTimeUs_ = std::max(maximumRenderTimeUs_, renderTimeUs);
  ++metricsFrameCount_;

  if (previousRenderStartedUs_ != 0) {
    const uint32_t intervalUs = renderStartedUs - previousRenderStartedUs_;
    totalFrameIntervalUs_ += intervalUs;
    maximumFrameIntervalUs_ = std::max(maximumFrameIntervalUs_, intervalUs);
  }
  previousRenderStartedUs_ = renderStartedUs;

  const uint32_t windowMs = nowMs - metricsStartedMs_;
  if (windowMs < kMetricsReportIntervalMs || metricsFrameCount_ == 0) return;

  const float fps = metricsFrameCount_ * 1000.0f / windowMs;
  const float averageRenderMs =
      totalRenderTimeUs_ / (metricsFrameCount_ * 1000.0f);
  const uint32_t intervalCount = metricsFrameCount_ > 1 ? metricsFrameCount_ - 1 : 1;
  const float averageIntervalMs =
      totalFrameIntervalUs_ / (intervalCount * 1000.0f);
  Serial.printf(
      "[avatar perf] fps=%.1f render_avg=%.2fms render_max=%.2fms "
      "frame_avg=%.2fms frame_max=%.2fms\n",
      fps, averageRenderMs, maximumRenderTimeUs_ / 1000.0f,
      averageIntervalMs, maximumFrameIntervalUs_ / 1000.0f);

  metricsStartedMs_ = nowMs;
  metricsFrameCount_ = 0;
  totalRenderTimeUs_ = 0;
  maximumRenderTimeUs_ = 0;
  totalFrameIntervalUs_ = 0;
  maximumFrameIntervalUs_ = 0;
  previousRenderStartedUs_ = 0;
}

void AvatarEngine::update(uint32_t nowMs) {
  if (!ready_) return;

  const uint32_t elapsed = nowMs - transitionStartedMs_;
  if (transitionDurationMs_ > 0 && elapsed < transitionDurationMs_) {
    currentPose_ = interpolate(fromPose_, targetPose_,
                               elapsed / static_cast<float>(transitionDurationMs_),
                               transitionEasing_);
  } else {
    currentPose_ = targetPose_;
  }

  advanceTimeline(nowMs);

  const uint32_t nowUs = micros();
  const bool frameDue =
      nextFrameUs_ == 0 || static_cast<int32_t>(nowUs - nextFrameUs_) >= 0;
  if (!forceRender_ && !frameDue) return;

  if (forceRender_ || nextFrameUs_ == 0) {
    nextFrameUs_ = nowUs + kFrameIntervalUs;
  } else {
    nextFrameUs_ += kFrameIntervalUs;
    if (static_cast<int32_t>(nowUs - nextFrameUs_) >=
        static_cast<int32_t>(kFrameIntervalUs * 2)) {
      nextFrameUs_ = nowUs + kFrameIntervalUs;
    }
  }
  forceRender_ = false;
  render(nowMs);
}
