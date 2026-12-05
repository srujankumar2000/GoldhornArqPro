#pragma once

#include <Arduino.h>
#include <TouchDrv.hpp>
#include "amoled_qspi.h"

enum class BoardRevision : uint8_t {
    Unknown = 0,
    Rev1_SH8601_CHSC5816,
    Rev2_CO5300_CST816,
};

enum class ButtonEvent : uint8_t {
    None = 0,
    ShortPress,
    LongPress,
    HardReset,
};

enum class TouchGesture : uint8_t {
    None = 0,
    Tap,
    DoubleTap,
    SwipeUp,
    SwipeDown,
    SwipeLeft,
    SwipeRight,
};

struct TouchState {
    bool pressed = false;
    int16_t x = 0;
    int16_t y = 0;
    TouchGesture gesture = TouchGesture::None;
};

class BoardHal {
public:
    bool begin();

    BoardRevision revision() const { return revision_; }
    const char* revisionName() const;

    // Direct QSPI display driver (used by LVGL flush callback)
    goldhorn::AmoledQspiDisplay* display() { return gfx_; }
    void setBrightness(uint8_t level);
    uint8_t brightness() const { return brightness_; }
    void powerOffDisplay();

    // ESP32-S3 internal silicon die temperature & thermal deep sleep
    static float readChipTempC();
    void enterThermalDeepSleep(uint32_t recheckSec = 60);

    // Rotary encoder (returns signed detent delta since last call)
    int32_t consumeEncoderDelta();

    // Debounced push-button on KNOB_KEY (IO0)
    ButtonEvent pollButton();

    // Rate-limited capacitive touch + tap / double-tap / vertical swipe detector
    TouchState pollTouch();

    // Non-blocking piezo buzzer helpers on IO17
    void beepClick();
    void beepModeSwitch();
    void beepDoubleTap();
    void beepStartup();
    void updateBuzzer();

private:
    void scanI2C();
    bool initDisplay();
    bool initTouch();
    void initEncoder();
    void initBuzzer();
    void startTone(uint32_t freqHz, uint32_t durationMs);

    BoardRevision revision_ = BoardRevision::Unknown;
    bool foundChsc5816_ = false;
    bool foundCst816_ = false;

    goldhorn::AmoledQspiDisplay* gfx_ = nullptr;
    TouchDrvInterface* touch_ = nullptr;

    uint8_t brightness_ = 200;

    // Hardware PCNT rotary encoder tracking
    int16_t encPrevCount_ = 0;
    int32_t encRemainder_ = 0;

    // Button debounce & long-press state
    bool btnRawPrev_ = HIGH;
    bool btnStable_ = HIGH;
    uint32_t btnLastDebounceMs_ = 0;
    uint32_t btnPressedAtMs_ = 0;
    bool btnLongFired_ = false;
    bool btnHardResetFired_ = false;

    // Touch gesture tracking (throttled I2C polling)
    uint32_t touchLastPollMs_ = 0;
    bool touchWasDown_ = false;
    int16_t touchStartX_ = 0;
    int16_t touchStartY_ = 0;
    int16_t touchLastX_ = 0;
    int16_t touchLastY_ = 0;
    uint32_t touchDownMs_ = 0;
    uint32_t lastTapMs_ = 0;
    bool pendingSingleTap_ = false;

    // Non-blocking buzzer state
    bool buzzerActive_ = false;
    uint32_t buzzerStopAtMs_ = 0;
};
