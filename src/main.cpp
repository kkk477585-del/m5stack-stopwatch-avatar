// SPDX-License-Identifier: AGPL-3.0-or-later

#include <Arduino.h>
#include <M5IOE1.h>
#include <M5Unified.h>

#include "avatar_engine.h"
#include "remote_control.h"

namespace {

constexpr uint8_t kIoeAddress = 0x4F;
constexpr uint8_t kVibrationPwmRegister = 0x1B;
constexpr uint32_t kIoeBusFrequency = M5IOE1_I2C_FREQ_100K;
constexpr uint32_t kDiagnosticRefreshIntervalMs = 100;
constexpr uint32_t kImuInteractionIntervalMs = 20;
constexpr uint32_t kShakeReleaseDelayMs = 650;
constexpr uint32_t kShakeSequenceTimeoutMs = 1500;
constexpr uint32_t kShakeMaximumSwingGapMs = 480;
constexpr uint32_t kShakeMinimumSwingGapMs = 90;
constexpr float kStrongShakeAxisDelta = 0.32f;
constexpr float kStrongShakeJerk = 0.50f;
constexpr uint8_t kRequiredShakeSwings = 4;
constexpr uint16_t kImuCalibrationSamples = 30;
constexpr int16_t kGestureDirectionLockPx = 12;
constexpr int16_t kGestureCommitPx = 52;
constexpr uint16_t kSwipeTransitionMs = 160;

enum class GestureAxis : uint8_t { None, Horizontal, Vertical };

M5IOE1 ioe;
AvatarEngine avatar;
RemoteControl remoteControl;
bool vibrationReady = false;
bool diagnosticMode = false;
bool diagnosticToggleLatched = false;
bool wifiPortalToggleLatched = false;
bool wasPortalActive = false;
uint32_t lastPortalHintDrawMs = 0;
uint32_t vibrationStopsAtMs = 0;
// Non-blocking multi-pulse pattern player for remote haptics.
constexpr uint8_t kMaxVibrationSteps = 5;
struct VibrationStep {
  bool on;
  uint16_t durationMs;
};
VibrationStep vibrationPattern[kMaxVibrationSteps] = {};
uint8_t vibrationPatternLength = 0;
uint8_t vibrationPatternIndex = 0;
uint8_t vibrationPatternStrength = 0;
uint32_t vibrationStepEndsAtMs = 0;
bool vibrationPatternActive = false;
uint32_t lastRemoteCommandMs = 0;
bool remoteCommandSeen = false;
uint32_t nextIdleVarietyMs = 0;
uint32_t autoThinkingEndsAtMs = 0;
uint32_t autoThinkingStartedMs = 0;
bool autoThinkingActive = false;
ExpressionId lastVarietyExpression = ExpressionId::Count;
uint32_t lastBumpReactionMs = 0;
bool bumpReactionSeen = false;
uint8_t bumpMotionSamples = 0;
uint32_t lastDiagnosticRefreshMs = 0;
uint32_t lastImuInteractionMs = 0;
uint32_t shakeQuietStartedMs = 0;
uint16_t imuCalibrationCount = 0;
float filteredAccelX = 0.0f;
float filteredAccelY = 0.0f;
float neutralAccelX = 0.0f;
float neutralAccelY = 0.0f;
float previousAccelX = 0.0f;
float previousAccelY = 0.0f;
float previousAccelZ = 0.0f;
float shakeEnergy = 0.0f;
bool shakeReactionActive = false;
uint8_t shakeSwingCount = 0;
int8_t previousShakeDirection = 0;
uint32_t shakeSequenceStartedMs = 0;
uint32_t lastStrongShakeMs = 0;
String lastDiagnosticEvent = "Waiting for input";
String serialCommand;
GestureAxis gestureAxis = GestureAxis::None;
bool gestureCommitted = false;

bool reached(uint32_t now, uint32_t deadline) {
  return deadline != 0 && static_cast<int32_t>(now - deadline) >= 0;
}

void resetShakeSequence() {
  shakeSwingCount = 0;
  previousShakeDirection = 0;
  shakeSequenceStartedMs = 0;
  lastStrongShakeMs = 0;
}

void setFont() {
  M5.Display.setFont(&fonts::efontCN_16);
  M5.Display.setTextSize(1);
  M5.Display.setTextDatum(top_left);
}

void drawDiagnosticLine(int y, const String& label, const String& value,
                        uint16_t color = TFT_WHITE) {
  M5.Display.fillRect(46, y, 374, 22, TFT_BLACK);
  M5.Display.setTextColor(TFT_DARKGREY, TFT_BLACK);
  M5.Display.drawString(label, 46, y);
  M5.Display.setTextColor(color, TFT_BLACK);
  M5.Display.drawString(value, 156, y);
}

void drawDiagnosticFrame() {
  M5.Display.fillScreen(TFT_BLACK);
  const int cx = M5.Display.width() / 2;
  const int cy = M5.Display.height() / 2;
  M5.Display.drawCircle(cx, cy, min(cx, cy) - 3, TFT_DARKGREY);
  M5.Display.drawCircle(cx, cy, min(cx, cy) - 12, TFT_NAVY);

  setFont();
  M5.Display.setTextDatum(top_center);
  M5.Display.setTextColor(TFT_CYAN, TFT_BLACK);
  M5.Display.drawString("Hardware Check", cx, 45);
  M5.Display.setTextColor(TFT_DARKGREY, TFT_BLACK);
  M5.Display.drawString("Hold A+B to return", cx, 72);
  M5.Display.setTextDatum(top_left);

  drawDiagnosticLine(112, "Display",
                     String(M5.Display.width()) + " x " + String(M5.Display.height()),
                     TFT_GREEN);
  drawDiagnosticLine(146, "IMU", "initializing...");
  drawDiagnosticLine(180, "Touch", M5.Touch.isEnabled() ? "enabled" : "not detected");
  drawDiagnosticLine(214, "Vibration", vibrationReady ? "ready" : "not detected");
  drawDiagnosticLine(264, "Last event", lastDiagnosticEvent, TFT_YELLOW);

  M5.Display.setTextDatum(top_center);
  M5.Display.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  M5.Display.drawString("A: vibrate", cx, 340);
  M5.Display.drawString("B: redraw", cx, 370);
  M5.Display.drawString("Touch: show coordinates", cx, 400);
  M5.Display.setTextDatum(top_left);
}

void setDiagnosticEvent(const String& event) {
  lastDiagnosticEvent = event;
  drawDiagnosticLine(264, "Last event", lastDiagnosticEvent, TFT_YELLOW);
  Serial.println(event);
}

void writeVibrationPwm(uint8_t strength) {
  if (!vibrationReady) return;
  if (strength == 0) {
    const uint8_t pwmData[2] = {0, 0x80};
    M5.In_I2C.writeRegister(kIoeAddress, kVibrationPwmRegister, pwmData,
                            sizeof(pwmData), kIoeBusFrequency);
    return;
  }
  const uint16_t duty12 =
      static_cast<uint16_t>(strength) * 0x0FFF / 0xFF;
  const uint8_t pwmData[2] = {
      static_cast<uint8_t>(duty12 & 0xFF),
      static_cast<uint8_t>(0x80 | ((duty12 >> 8) & 0x0F)),
  };
  if (!M5.In_I2C.writeRegister(kIoeAddress, kVibrationPwmRegister, pwmData,
                               sizeof(pwmData), kIoeBusFrequency)) {
    Serial.println("Vibration PWM write failed");
  }
}

void stopVibration() {
  vibrationPatternActive = false;
  vibrationPatternLength = 0;
  vibrationStepEndsAtMs = 0;
  if (!vibrationReady) return;
  const uint8_t pwmData[2] = {0, 0x80};
  M5.In_I2C.writeRegister(kIoeAddress, kVibrationPwmRegister, pwmData,
                          sizeof(pwmData), kIoeBusFrequency);
  vibrationStopsAtMs = 0;
}

void startVibration(uint8_t strength = 160, uint16_t durationMs = 45) {
  if (!vibrationReady) return;
  // Local haptics take over from any running remote pattern.
  vibrationPatternActive = false;
  vibrationPatternLength = 0;
  vibrationStepEndsAtMs = 0;
  writeVibrationPwm(strength);
  vibrationStopsAtMs = millis() + durationMs;
}

// level 1: 255 strength, 160 on / 80 off / 160 on
// level 2: 255 strength, 180 on / 80 off / 180 on / 80 off / 180 on
void startRemoteVibration(uint8_t level) {
  if (!vibrationReady || level == 0) return;
  vibrationPatternLength = 0;
  if (level >= 2) {
    vibrationPattern[vibrationPatternLength++] = {true, 180};
    vibrationPattern[vibrationPatternLength++] = {false, 80};
    vibrationPattern[vibrationPatternLength++] = {true, 180};
    vibrationPattern[vibrationPatternLength++] = {false, 80};
    vibrationPattern[vibrationPatternLength++] = {true, 180};
  } else {
    vibrationPattern[vibrationPatternLength++] = {true, 160};
    vibrationPattern[vibrationPatternLength++] = {false, 80};
    vibrationPattern[vibrationPatternLength++] = {true, 160};
  }
  vibrationPatternStrength = 255;
  vibrationPatternIndex = 0;
  vibrationPatternActive = true;
  vibrationStopsAtMs = 0;
  writeVibrationPwm(vibrationPatternStrength);
  vibrationStepEndsAtMs = millis() + vibrationPattern[0].durationMs;
  if (vibrationStepEndsAtMs == 0) vibrationStepEndsAtMs = 1;
}

void updateVibration(uint32_t nowMs) {
  if (vibrationPatternActive) {
    if (!reached(nowMs, vibrationStepEndsAtMs)) return;
    ++vibrationPatternIndex;
    if (vibrationPatternIndex >= vibrationPatternLength) {
      stopVibration();
      return;
    }
    const VibrationStep& step = vibrationPattern[vibrationPatternIndex];
    writeVibrationPwm(step.on ? vibrationPatternStrength : 0);
    vibrationStepEndsAtMs = nowMs + step.durationMs;
    if (vibrationStepEndsAtMs == 0) vibrationStepEndsAtMs = 1;
    return;
  }
  if (reached(nowMs, vibrationStopsAtMs)) stopVibration();
}

void setupVibration() {
  const m5ioe1_err_t error =
      ioe.begin(&M5.In_I2C, kIoeAddress, M5IOE1_I2C_FREQ_100K);
  vibrationReady = error == M5IOE1_OK;
  if (vibrationReady) {
    ioe.setPwmFrequency(200);
    // Configure the PWM pin once through the verified driver. Runtime haptics
    // then need only one two-byte register write instead of a write/readback/
    // GPIO-mode sequence that can stall an animation frame.
    vibrationReady =
        ioe.setPwmDuty12bit(M5IOE1_PWM_CH1, 0, false, true) == M5IOE1_OK;
  }
}

void trigger(ExpressionId expression, uint32_t nowMs,
             uint16_t firstTransitionMs = 0) {
  avatar.show(expression, nowMs, true, firstTransitionMs);
  startVibration();
  Serial.printf("Expression: %s\n", avatar.activeName());
}

ExpressionId pickVariety(const ExpressionId* pool, size_t count) {
  if (count == 0) return ExpressionId::Happy;
  ExpressionId picked = pool[random(0, static_cast<long>(count))];
  if (count > 1 && picked == lastVarietyExpression) {
    picked = pool[(static_cast<size_t>(random(0, static_cast<long>(count - 1))) +
                   1) % count];
    if (picked == lastVarietyExpression) {
      picked = pool[0] == lastVarietyExpression ? pool[1] : pool[0];
    }
  }
  lastVarietyExpression = picked;
  return picked;
}

void handleProductTouch(uint32_t nowMs) {
  if (!M5.Touch.isEnabled()) return;
  const auto touch = M5.Touch.getDetail(0);

  if (touch.wasPressed()) {
    gestureAxis = GestureAxis::None;
    gestureCommitted = false;
  }

  if (touch.wasHold() && gestureAxis == GestureAxis::None &&
      !gestureCommitted) {
    gestureCommitted = true;
    avatar.releaseTouch();
    trigger(ExpressionId::Angry, nowMs);
    return;
  }

  if (touch.isPressed()) {
    const bool moving = touch.isFlicking() || touch.isDragging();
    const int deltaX = moving ? touch.distanceX() : 0;
    const int deltaY = moving ? touch.distanceY() : 0;

    if (gestureAxis == GestureAxis::None &&
        std::max(abs(deltaX), abs(deltaY)) >= kGestureDirectionLockPx) {
      gestureAxis = abs(deltaX) >= abs(deltaY) ? GestureAxis::Horizontal
                                               : GestureAxis::Vertical;
    }

    if (gestureAxis == GestureAxis::Horizontal) {
      avatar.releaseTouch();
      const int8_t direction = deltaX > 0 ? -1 : 1;
      avatar.setSwipeOffset(deltaX, 0.0f,
                            gestureCommitted ? 0 : direction);
      if (!gestureCommitted && abs(deltaX) >= kGestureCommitPx) {
        avatar.commitSwipe(direction, nowMs, kSwipeTransitionMs);
        gestureCommitted = true;
        startVibration(125, 35);
        Serial.printf("Swipe commit: %s dx=%d\n", avatar.activeName(),
                      deltaX);
      }
      return;
    }

    if (gestureAxis == GestureAxis::Vertical) {
      avatar.releaseTouch();
      avatar.setSwipeOffset(0.0f, deltaY, 0);
      if (!gestureCommitted && abs(deltaY) >= kGestureCommitPx) {
        trigger(deltaY > 0 ? ExpressionId::Sleepy
                           : ExpressionId::Surprised,
                nowMs, kSwipeTransitionMs);
        gestureCommitted = true;
        Serial.printf("Vertical swipe commit: %s dy=%d\n",
                      avatar.activeName(), deltaY);
      }
      return;
    }

    if (!gestureCommitted) avatar.setTouchTarget(touch.x, touch.y);
  }

  if (touch.wasReleased()) {
    const bool consumed =
        gestureCommitted || gestureAxis != GestureAxis::None;
    avatar.releaseTouch();
    avatar.releaseSwipe();
    gestureAxis = GestureAxis::None;
    gestureCommitted = false;
    if (consumed) return;
  }

  if (gestureCommitted) {
    return;
  }

  if (touch.wasClicked()) {
    const bool doubleTap = touch.getClickCount() >= 2;
    static const ExpressionId kSingleTapPool[] = {
        ExpressionId::Happy, ExpressionId::Wink, ExpressionId::Cozy,
        ExpressionId::Squint, ExpressionId::Curious};
    static const ExpressionId kDoubleTapPool[] = {
        ExpressionId::Surprised, ExpressionId::Excited, ExpressionId::Squint,
        ExpressionId::Sweat, ExpressionId::Pout};
    const ExpressionId picked =
        doubleTap ? pickVariety(kDoubleTapPool,
                                sizeof(kDoubleTapPool) / sizeof(kDoubleTapPool[0]))
                  : pickVariety(kSingleTapPool,
                                sizeof(kSingleTapPool) / sizeof(kSingleTapPool[0]));
    avatar.show(picked, nowMs, true);
    if (doubleTap) {
      startVibration(220, 65);
    } else {
      startVibration(210, 55);
    }
    Serial.printf("%s -> %s\n", doubleTap ? "Double tap" : "Tap",
                  avatar.activeName());
  }
}

void handleImuInteraction(uint32_t nowMs) {
  if (nowMs - lastImuInteractionMs < kImuInteractionIntervalMs) return;
  lastImuInteractionMs = nowMs;
  if (!M5.Imu.update()) return;

  const auto imu = M5.Imu.getImuData();
  // The official StopWatch demo swaps the BMI270 sensor's raw X/Y values to
  // obtain screen coordinates. Keep all avatar interaction in that same
  // coordinate system: X is screen-left/right and Y is screen-up/down.
  const float screenAccelX = imu.accel.y;
  const float screenAccelY = imu.accel.x;
  const float screenAccelZ = imu.accel.z;
  const float screenGyroX = imu.gyro.y;
  const float screenGyroY = imu.gyro.x;
  constexpr float kFilterAmount = 0.32f;
  if (imuCalibrationCount == 0) {
    filteredAccelX = screenAccelX;
    filteredAccelY = screenAccelY;
    previousAccelX = screenAccelX;
    previousAccelY = screenAccelY;
    previousAccelZ = screenAccelZ;
  } else {
    filteredAccelX += (screenAccelX - filteredAccelX) * kFilterAmount;
    filteredAccelY += (screenAccelY - filteredAccelY) * kFilterAmount;
  }

  if (imuCalibrationCount < kImuCalibrationSamples) {
    neutralAccelX += screenAccelX / kImuCalibrationSamples;
    neutralAccelY += screenAccelY / kImuCalibrationSamples;
    ++imuCalibrationCount;
    if (imuCalibrationCount == kImuCalibrationSamples) {
      Serial.printf("IMU interaction ready: neutral x=%.2f y=%.2f\n",
                    neutralAccelX, neutralAccelY);
    }
  } else {
    // Roughly 0.28 g of tilt reaches full gaze travel. Neutral adaptation is
    // deliberately very slow so eyes keep looking in the chosen direction
    // while the user holds the device at an angle. Gyroscope feed-forward
    // makes the eyes lead during rotation; gravity keeps the final direction.
    neutralAccelX += (filteredAccelX - neutralAccelX) * 0.00015f;
    neutralAccelY += (filteredAccelY - neutralAccelY) * 0.00015f;
    avatar.setTiltTarget(-(filteredAccelX - neutralAccelX) / 0.28f,
                         -(filteredAccelY - neutralAccelY) / 0.28f,
                         -screenGyroY / 180.0f, screenGyroX / 180.0f);
  }

  const float deltaX = screenAccelX - previousAccelX;
  const float deltaY = screenAccelY - previousAccelY;
  const float deltaZ = screenAccelZ - previousAccelZ;
  const float jerk = fabsf(deltaX) + fabsf(deltaY) + fabsf(deltaZ);
  previousAccelX = screenAccelX;
  previousAccelY = screenAccelY;
  previousAccelZ = screenAccelZ;
  shakeEnergy = shakeEnergy * 0.72f + jerk * 0.28f;

  if (imuCalibrationCount < kImuCalibrationSamples) return;

  const float shakeIntensity = std::max(
      0.0f, std::min(1.0f, (shakeEnergy - 0.055f) / 0.48f));
  const float shakeDirectionX =
      std::max(-1.0f, std::min(1.0f, -deltaX / 0.28f));
  const float shakeDirectionY =
      std::max(-1.0f, std::min(1.0f, -deltaY / 0.28f));
  avatar.setShakeTarget(shakeDirectionX, shakeDirectionY, shakeIntensity);

  // Medium bump / quick shake: stronger than desk vibration, weaker than
  // the deliberate 4-swing dizzy gesture. Needs two lively samples and a
  // cooldown so walking or a bag does not spam reactions.
  constexpr float kBumpJerk = 0.34f;
  constexpr uint32_t kBumpCooldownMs = 4000;
  if (jerk >= kBumpJerk) {
    if (bumpMotionSamples < 8) ++bumpMotionSamples;
  } else if (bumpMotionSamples > 0) {
    --bumpMotionSamples;
  }
  const bool bumpReady =
      !bumpReactionSeen || (nowMs - lastBumpReactionMs >= kBumpCooldownMs);
  if (!shakeReactionActive && bumpMotionSamples >= 2 && bumpReady &&
      shakeSwingCount == 0 && jerk >= kBumpJerk) {
    static const ExpressionId kBumpPool[] = {
        ExpressionId::Squint, ExpressionId::Wink, ExpressionId::Sweat,
        ExpressionId::Pout, ExpressionId::Surprised, ExpressionId::Excited,
        ExpressionId::Dizzy};
    const ExpressionId picked =
        pickVariety(kBumpPool, sizeof(kBumpPool) / sizeof(kBumpPool[0]));
    avatar.show(picked, nowMs, true, 140);
    startVibration(200, 60);
    lastBumpReactionMs = nowMs;
    bumpReactionSeen = true;
    bumpMotionSamples = 0;
    Serial.printf("IMU bump -> %s jerk=%.2f\n", avatar.activeName(), jerk);
  }

  if (!shakeReactionActive) {
    if (shakeSwingCount > 0 &&
        (nowMs - shakeSequenceStartedMs > kShakeSequenceTimeoutMs ||
         nowMs - lastStrongShakeMs > kShakeMaximumSwingGapMs)) {
      resetShakeSequence();
    }

    if (shakeSwingCount == 0 && jerk >= kStrongShakeJerk) {
      if (fabsf(deltaX) >= kStrongShakeAxisDelta) {
        shakeSwingCount = 1;
        previousShakeDirection = deltaX >= 0.0f ? 1 : -1;
        shakeSequenceStartedMs = nowMs;
        lastStrongShakeMs = nowMs;
        Serial.printf("IMU horizontal swing 1/%u delta=%.2f\n",
                      kRequiredShakeSwings, deltaX);
      }
    } else if (shakeSwingCount > 0) {
      const int8_t direction = deltaX >= 0.0f ? 1 : -1;
      const uint32_t swingGapMs = nowMs - lastStrongShakeMs;
      const bool strongEnough = jerk >= kStrongShakeJerk &&
                                fabsf(deltaX) >= kStrongShakeAxisDelta;
      if (strongEnough && direction != previousShakeDirection &&
          swingGapMs >= kShakeMinimumSwingGapMs &&
          swingGapMs <= kShakeMaximumSwingGapMs) {
        ++shakeSwingCount;
        previousShakeDirection = direction;
        lastStrongShakeMs = nowMs;
        Serial.printf("IMU horizontal swing %u/%u delta=%.2f gap=%lums\n",
                      shakeSwingCount, kRequiredShakeSwings, deltaX,
                      static_cast<unsigned long>(swingGapMs));
      }
    }

    if (shakeSwingCount >= kRequiredShakeSwings) {
      shakeReactionActive = true;
      shakeQuietStartedMs = 0;
      resetShakeSequence();
      avatar.play(ExpressionId::Dizzy, nowMs,
                  AvatarEngine::PlaybackMode::Loop, false, 150);
      startVibration(190, 80);
      Serial.printf("IMU repeated horizontal shake -> DIZZY energy=%.2f\n",
                    shakeEnergy);
    }
    return;
  }

  if (shakeIntensity > 0.10f) {
    shakeQuietStartedMs = 0;
    return;
  }

  if (shakeQuietStartedMs == 0) {
    shakeQuietStartedMs = nowMs;
  } else if (nowMs - shakeQuietStartedMs >= kShakeReleaseDelayMs) {
    shakeReactionActive = false;
    shakeQuietStartedMs = 0;
    resetShakeSequence();
    if (avatar.activeExpression() == ExpressionId::Dizzy) {
      avatar.show(avatar.baseExpression(), nowMs, false, 260);
    }
    Serial.println("IMU shake settled -> BASE");
  }
}

void handleSerialCommands(uint32_t nowMs) {
  while (Serial.available() > 0) {
    const char character = static_cast<char>(Serial.read());
    if (character == '\n' || character == '\r') {
      if (serialCommand.length() == 0) continue;
      if (avatar.showFromCommand(serialCommand, nowMs)) {
        startVibration();
        Serial.printf("Command accepted: %s\n", avatar.activeName());
      } else {
        Serial.printf("Unknown command: %s\n", serialCommand.c_str());
      }
      serialCommand = "";
    } else if (serialCommand.length() < 32) {
      serialCommand += character;
    }
  }
}

void refreshDiagnosticSensors() {
  if (M5.Imu.update()) {
    const auto imu = M5.Imu.getImuData();
    char values[64];
    snprintf(values, sizeof(values), "H %.2f  V %.2f  Z %.2f", imu.accel.y,
             imu.accel.x, imu.accel.z);
    drawDiagnosticLine(146, "IMU", values, TFT_GREEN);
  } else {
    drawDiagnosticLine(146, "IMU", "no data", TFT_RED);
  }

  if (M5.Touch.getCount() > 0) {
    const auto touch = M5.Touch.getDetail(0);
    drawDiagnosticLine(180, "Touch",
                       "x " + String(touch.x) + "  y " + String(touch.y),
                       TFT_GREEN);
  } else {
    drawDiagnosticLine(180, "Touch",
                       M5.Touch.isEnabled() ? "enabled" : "not detected",
                       M5.Touch.isEnabled() ? TFT_GREEN : TFT_RED);
  }
}

void setDiagnosticMode(bool enabled) {
  diagnosticMode = enabled;
  stopVibration();
  if (diagnosticMode) {
    drawDiagnosticFrame();
    Serial.println("Diagnostic mode entered");
  } else {
    avatar.invalidate();
    Serial.println("Expression mode entered");
  }
}

void handleDiagnosticInput(uint32_t nowMs) {
  if (M5.BtnA.wasClicked()) {
    setDiagnosticEvent("Button A clicked");
    startVibration(180, 70);
  }
  if (M5.BtnB.wasClicked()) {
    lastDiagnosticEvent = "Button B clicked";
    drawDiagnosticFrame();
    Serial.println(lastDiagnosticEvent);
  }

  const auto touch = M5.Touch.getDetail(0);
  if (touch.wasPressed()) {
    setDiagnosticEvent("Touch " + String(touch.x) + "," + String(touch.y));
  }

  if (nowMs - lastDiagnosticRefreshMs >= kDiagnosticRefreshIntervalMs) {
    lastDiagnosticRefreshMs = nowMs;
    refreshDiagnosticSensors();
  }
}

void handleWifiPortalToggle() {
  const bool holdBOnly = M5.BtnB.pressedFor(3000) && !M5.BtnA.isPressed();
  if (holdBOnly && !wifiPortalToggleLatched && !diagnosticMode) {
    wifiPortalToggleLatched = true;
    remoteControl.triggerPortal();
    startVibration(180, 90);
    Serial.println("Wi-Fi setup portal triggered (hold B 3s)");
  } else if (!M5.BtnB.isPressed()) {
    wifiPortalToggleLatched = false;
  }
}

void handleRemoteCommands(uint32_t nowMs) {
  RemoteCommand cmd{};
  if (remoteControl.takePendingCommand(cmd)) {
    if (avatar.showFromCommand(String(cmd.expression), nowMs)) {
      lastRemoteCommandMs = nowMs;
      remoteCommandSeen = true;
      if (cmd.vibrateLevel > 0) {
        startRemoteVibration(cmd.vibrateLevel);
      }
      Serial.printf("Remote command accepted: %s (seq=%ld, vib=%u)\n",
                    avatar.activeName(), static_cast<long>(cmd.seq),
                    static_cast<unsigned>(cmd.vibrateLevel));
    }
  }
}

void handleIdleVariety(uint32_t nowMs) {
  if (remoteControl.isPortalActive()) return;
  // Thinking is persistent, so an idle-variety Thinking is returned to idle
  // by this timer instead of the engine's own return-to-base.
  if (autoThinkingActive) {
    if (avatar.activeExpression() != ExpressionId::Thinking ||
        (remoteCommandSeen &&
         static_cast<int32_t>(lastRemoteCommandMs - autoThinkingStartedMs) > 0)) {
      autoThinkingActive = false;
    } else if (static_cast<int32_t>(nowMs - autoThinkingEndsAtMs) >= 0) {
      autoThinkingActive = false;
      avatar.show(ExpressionId::Idle, nowMs, false);
      return;
    } else {
      return;
    }
  }
  if (avatar.activeExpression() != ExpressionId::Idle ||
      avatar.baseExpression() != ExpressionId::Idle) {
    nextIdleVarietyMs = 0;
    return;
  }
  if (remoteCommandSeen && nowMs - lastRemoteCommandMs < 12000) {
    nextIdleVarietyMs = 0;
    return;
  }
  if (nextIdleVarietyMs == 0) {
    nextIdleVarietyMs = nowMs + 10000 + random(0, 8001);
    return;
  }
  if (static_cast<int32_t>(nowMs - nextIdleVarietyMs) < 0) return;

  static const ExpressionId kIdlePool[] = {
      ExpressionId::Wink,   ExpressionId::Cozy,    ExpressionId::Squint,
      ExpressionId::Pout,   ExpressionId::Sweat,   ExpressionId::Happy,
      ExpressionId::Curious, ExpressionId::Sleepy, ExpressionId::Thinking};
  const ExpressionId picked =
      pickVariety(kIdlePool, sizeof(kIdlePool) / sizeof(kIdlePool[0]));
  // Silent on purpose: idle variety must never buzz by itself.
  avatar.show(picked, nowMs, true);
  if (picked == ExpressionId::Thinking) {
    autoThinkingActive = true;
    autoThinkingEndsAtMs = nowMs + 5000;
    autoThinkingStartedMs = nowMs;
  }
  nextIdleVarietyMs = 0;
  Serial.printf("Idle variety -> %s\n", avatar.activeName());
}

void drawWifiPortalHintIfNeeded(uint32_t nowMs) {
  const bool portalNow = remoteControl.isPortalActive();
  if (portalNow) {
    if (!wasPortalActive || (nowMs - lastPortalHintDrawMs >= 1000)) {
      lastPortalHintDrawMs = nowMs;
      const int cx = M5.Display.width() / 2;
      const int h = M5.Display.height();
      M5.Display.startWrite();
      M5.Display.setFont(&fonts::Font2);
      M5.Display.setTextSize(1);
      M5.Display.setTextDatum(top_center);
      M5.Display.setTextColor(TFT_CYAN, TFT_BLACK);
      M5.Display.drawString("WiFi: StopWatch-WiFi", cx, h - 68);
      M5.Display.setTextColor(TFT_DARKGREY, TFT_BLACK);
      M5.Display.drawString("192.168.4.1", cx, h - 48);
      M5.Display.endWrite();
    }
  } else if (wasPortalActive) {
    avatar.invalidate();
  }
  wasPortalActive = portalNow;
}

void handleDiagnosticToggle() {
  const bool bothHeld = M5.BtnA.pressedFor(1000) && M5.BtnB.pressedFor(1000);
  if (bothHeld && !diagnosticToggleLatched) {
    diagnosticToggleLatched = true;
    setDiagnosticMode(!diagnosticMode);
  } else if (!M5.BtnA.isPressed() && !M5.BtnB.isPressed()) {
    diagnosticToggleLatched = false;
  }
}

}  // namespace

void setup() {
  auto config = M5.config();
  config.serial_baudrate = 115200;
  M5.begin(config);
  Serial.begin(115200);

  M5.Display.setRotation(0);
  M5.Display.setBrightness(150);
  M5.Touch.setHoldThresh(650);
  M5.Touch.setFlickThresh(10);
  setupVibration();

  if (!avatar.begin()) {
    M5.Display.fillScreen(TFT_BLACK);
    M5.Display.setTextColor(TFT_RED, TFT_BLACK);
    M5.Display.setTextDatum(middle_center);
    M5.Display.drawString("Avatar buffer failed", M5.Display.width() / 2,
                          M5.Display.height() / 2);
    Serial.println("Avatar sprite allocation failed");
  }

  Serial.println("Expression device started");
  Serial.println(
      "Commands: idle listening thinking happy excited curious confused "
      "angry surprised sad sleepy dizzy wink squint cozy pout sweat");
  Serial.println("Playback test: once|loop|pingpong <expression>");
  remoteControl.begin();
  Serial.println("Hold A+B for hardware diagnostics | Hold B 3s for Wi-Fi setup");
}

void loop() {
  M5.update();
  const uint32_t nowMs = millis();
  updateVibration(nowMs);
  handleDiagnosticToggle();
  handleWifiPortalToggle();

  if (diagnosticMode) {
    handleDiagnosticInput(nowMs);
  } else {
    if (M5.BtnA.wasClicked()) {
      avatar.previous(nowMs);
      startVibration(125, 35);
    }
    if (M5.BtnB.wasClicked()) {
      avatar.next(nowMs);
      startVibration(125, 35);
    }
    handleProductTouch(nowMs);
    handleImuInteraction(nowMs);
    handleSerialCommands(nowMs);
    handleRemoteCommands(nowMs);
    handleIdleVariety(nowMs);
    avatar.update(nowMs);
    drawWifiPortalHintIfNeeded(nowMs);
  }

  // A short cooperative yield keeps input responsive without quantizing the
  // 60 fps renderer onto a coarse 5 ms loop cadence.
  delay(1);
}
