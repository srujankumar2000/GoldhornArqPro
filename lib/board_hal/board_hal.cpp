#include "board_hal.h"

#include <Wire.h>
#include <driver/pcnt.h>
#include <esp_sleep.h>
#include <TouchDrvChipshine.hpp>
#include <TouchDrvCST.hpp>
#include "pin_config.h"

namespace {

constexpr uint8_t kBuzzerLedcChannel = 0;
constexpr uint32_t kDebounceMs = 25;
constexpr uint32_t kLongPressMs = 600;
constexpr uint32_t kDoubleTapWindowMs = 250;
constexpr uint32_t kTouchPollActiveMs = 16;   // ~60 Hz while finger is down
constexpr uint32_t kTouchPollIdleMs   = 25;   // ~40 Hz idle (cuts I2C bus load by 25x!)
constexpr int16_t kSwipeThresholdPx = 52;
constexpr int16_t kTapMaxDriftPx = 28;

// LILYGO T-Encoder Pro hollow-shaft ring encoder: 2 quadrature edges per mechanical detent
constexpr pcnt_unit_t kEncoderPcntUnit = PCNT_UNIT_0;
constexpr int32_t kEncoderEdgesPerDetent = 2;
constexpr uint16_t kEncoderGlitchFilterApbCycles = 1023;  // ~12.8 us hardware glitch filter at 80 MHz APB

// Exact SH8601 QSPI init sequence (for Rev 1 LILYGO T-Encoder Pro DXQ120MYB2416A).
// Shares identical CASET/PASET/RAMWR/0x51 brightness registers with CO5300.
class TEncoderSH8601 : public Arduino_CO5300 {
public:
    using Arduino_CO5300::Arduino_CO5300;

protected:
    void tftInit() override {
        if (_rst != GFX_NOT_DEFINED) {
            pinMode(_rst, OUTPUT);
            digitalWrite(_rst, HIGH);
            delay(10);
            digitalWrite(_rst, LOW);
            delay(200);
            digitalWrite(_rst, HIGH);
            delay(200);
        } else {
            _bus->sendCommand(0x01);
            delay(200);
        }

        static const uint8_t kSh8601InitOps[] = {
            BEGIN_WRITE,
            WRITE_COMMAND_8, 0x11,        // SLPOUT
            END_WRITE,
            DELAY, 120,
            BEGIN_WRITE,
            WRITE_COMMAND_8, 0x13,        // NORON
            WRITE_COMMAND_8, 0x20,        // INVOFF
            WRITE_C8_D8, 0x3A, 0x05,      // PIXFMT 16-bit RGB565
            WRITE_COMMAND_8, 0x29,        // DISPON
            WRITE_C8_D8, 0x53, 0x28,      // WCTRLD1 brightness & dimming on
            WRITE_C8_D8, 0x51, 0xD0,      // WDBRIGHTNESSVALNOR
            WRITE_C8_D8, 0x58, 0x00,      // WCE off
            END_WRITE,
            DELAY, 10,
        };
        _bus->batchOperation(kSh8601InitOps, sizeof(kSh8601InitOps));
    }
};

}  // namespace

const char* BoardHal::revisionName() const {
    switch (revision_) {
        case BoardRevision::Rev1_SH8601_CHSC5816:
            return "Rev1: SH8601 + CHSC5816";
        case BoardRevision::Rev2_CO5300_CST816:
            return "Rev2: CO5300 + CST816";
        default:
            return "Unknown (SH8601 fallback)";
    }
}

bool BoardHal::begin() {
    // 1. Enable AMOLED/touch analog power rail first
    pinMode(LCD_VCI_EN, OUTPUT);
    digitalWrite(LCD_VCI_EN, HIGH);
    delay(30);

    // 2. Hardware-reset touch IC before I2C scan so it ACKs cleanly
    pinMode(TOUCH_RST, OUTPUT);
    digitalWrite(TOUCH_RST, LOW);
    delay(15);
    digitalWrite(TOUCH_RST, HIGH);
    delay(60);

    // 3. Scan I2C bus to auto-detect board revision
    Wire.begin(TOUCH_SDA, TOUCH_SCL);
    Wire.setClock(400000);
    scanI2C();

    if (foundChsc5816_) {
        revision_ = BoardRevision::Rev1_SH8601_CHSC5816;
    } else if (foundCst816_) {
        revision_ = BoardRevision::Rev2_CO5300_CST816;
    } else {
        revision_ = BoardRevision::Unknown;
    }

    Serial.printf("[HAL] Detected board revision: %s\n", revisionName());

    // 4. Bring up peripherals
    initBuzzer();
    initEncoder();
    const bool dispOk = initDisplay();
    const bool touchOk = initTouch();

    Serial.printf("[HAL] Init status -> Display: %s | Touch: %s | PSRAM: %u bytes\n",
                  dispOk ? "OK" : "FAIL",
                  touchOk ? "OK" : "FAIL",
                  static_cast<unsigned>(ESP.getPsramSize()));

    return dispOk;
}

void BoardHal::scanI2C() {
    Serial.println("[HAL] Scanning I2C bus (SDA=IO5, SCL=IO6)...");
    uint8_t count = 0;
    for (uint8_t addr = 0x08; addr < 0x78; ++addr) {
        Wire.beginTransmission(addr);
        if (Wire.endTransmission() == 0) {
            Serial.printf("[HAL]   Found I2C device at 0x%02X\n", addr);
            if (addr == TOUCH_I2C_ADDR_CHSC5816) foundChsc5816_ = true;
            if (addr == TOUCH_I2C_ADDR_CST816) foundCst816_ = true;
            ++count;
        }
    }
    if (count == 0) {
        Serial.println("[HAL]   No I2C devices responded!");
    }
}

bool BoardHal::initDisplay() {
    bus_ = new Arduino_ESP32QSPI(
        LCD_CS,
        LCD_SCLK,
        LCD_SDIO0,
        LCD_SDIO1,
        LCD_SDIO2,
        LCD_SDIO3
    );

    if (revision_ == BoardRevision::Rev2_CO5300_CST816) {
        gfx_ = new Arduino_CO5300(bus_, LCD_RST, 0 /* rotation */, false /* ips */, LCD_WIDTH, LCD_HEIGHT);
    } else {
        gfx_ = new TEncoderSH8601(bus_, LCD_RST, 0 /* rotation */, false /* ips */, LCD_WIDTH, LCD_HEIGHT);
    }

    if (!gfx_->begin(80000000)) {
        Serial.println("[HAL] ERROR: gfx_->begin() failed!");
        return false;
    }

    gfx_->fillScreen(BLACK);
    setBrightness(brightness_);
    return true;
}

bool BoardHal::initTouch() {
    if (revision_ == BoardRevision::Rev2_CO5300_CST816) {
        auto* drv = new TouchDrvCSTXXX();
        drv->setPins(TOUCH_RST, TOUCH_INT);
        if (drv->begin(Wire, TOUCH_I2C_ADDR_CST816)) {
            touch_ = drv;
            return true;
        }
        delete drv;
    } else {
        auto* drv = new TouchDrvCHSC5816();
        drv->setPins(TOUCH_RST, TOUCH_INT);
        if (drv->begin(Wire, TOUCH_I2C_ADDR_CHSC5816)) {
            touch_ = drv;
            return true;
        }
        delete drv;
    }

    Serial.println("[HAL] WARN: Touch controller failed to initialize");
    return false;
}

void BoardHal::initEncoder() {
    pinMode(KNOB_DATA_A, INPUT_PULLUP);
    pinMode(KNOB_DATA_B, INPUT_PULLUP);
    pinMode(KNOB_KEY, INPUT_PULLUP);

    // Full 4x quadrature in ESP32-S3 PCNT silicon hardware (zero missed edges during QSPI/Wi-Fi)
    pcnt_config_t ch0 = {};
    ch0.pulse_gpio_num = KNOB_DATA_A;
    ch0.ctrl_gpio_num = KNOB_DATA_B;
    ch0.channel = PCNT_CHANNEL_0;
    ch0.unit = kEncoderPcntUnit;
    ch0.pos_mode = PCNT_COUNT_INC;
    ch0.neg_mode = PCNT_COUNT_DEC;
    ch0.lctrl_mode = PCNT_MODE_KEEP;
    ch0.hctrl_mode = PCNT_MODE_REVERSE;
    ch0.counter_h_lim = 30000;
    ch0.counter_l_lim = -30000;
    pcnt_unit_config(&ch0);

    pcnt_config_t ch1 = {};
    ch1.pulse_gpio_num = KNOB_DATA_B;
    ch1.ctrl_gpio_num = KNOB_DATA_A;
    ch1.channel = PCNT_CHANNEL_1;
    ch1.unit = kEncoderPcntUnit;
    ch1.pos_mode = PCNT_COUNT_DEC;
    ch1.neg_mode = PCNT_COUNT_INC;
    ch1.lctrl_mode = PCNT_MODE_KEEP;
    ch1.hctrl_mode = PCNT_MODE_REVERSE;
    ch1.counter_h_lim = 30000;
    ch1.counter_l_lim = -30000;
    pcnt_unit_config(&ch1);

    pcnt_set_filter_value(kEncoderPcntUnit, kEncoderGlitchFilterApbCycles);
    pcnt_filter_enable(kEncoderPcntUnit);

    pcnt_counter_pause(kEncoderPcntUnit);
    pcnt_counter_clear(kEncoderPcntUnit);
    pcnt_counter_resume(kEncoderPcntUnit);

    encPrevCount_ = 0;
    encRemainder_ = 0;
}

void BoardHal::initBuzzer() {
    ledcSetup(kBuzzerLedcChannel, 2000, 8);
    ledcAttachPin(BUZZER_DATA, kBuzzerLedcChannel);
    ledcWriteTone(kBuzzerLedcChannel, 0);
}

void BoardHal::setBrightness(uint8_t level) {
    brightness_ = level;
    if (!gfx_) return;
    static_cast<Arduino_CO5300*>(gfx_)->setBrightness(level);
}

void BoardHal::powerOffDisplay() {
    ledcWriteTone(kBuzzerLedcChannel, 0);
    buzzerActive_ = false;
    if (gfx_) {
        static_cast<Arduino_CO5300*>(gfx_)->setBrightness(0);
        gfx_->displayOff();
        delay(20);
    }
    pinMode(LCD_VCI_EN, OUTPUT);
    digitalWrite(LCD_VCI_EN, LOW);
}

float BoardHal::readChipTempC() {
    return temperatureRead();
}

void BoardHal::enterThermalDeepSleep(uint32_t recheckSec) {
    powerOffDisplay();

    // If user is currently pressing the knob (IO0 active LOW), wait briefly for release so ext0 doesn't re-fire instantly
    pinMode(KNOB_KEY, INPUT_PULLUP);
    const uint32_t waitStart = millis();
    while (digitalRead(KNOB_KEY) == LOW && static_cast<uint32_t>(millis() - waitStart) < 2000) {
        delay(20);
    }

    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    // Wake if user presses knob (forced switch-on -> shows HIGH TEMP warning if still hot)
    esp_sleep_enable_ext0_wakeup(static_cast<gpio_num_t>(KNOB_KEY), 0);
    // Silent periodic cool-down check (wakes without turning screen on; resumes normally once cooled)
    if (recheckSec > 0) {
        esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(recheckSec) * 1000000ULL);
    }
    Serial.flush();
    delay(40);
    esp_deep_sleep_start();
}

int32_t BoardHal::consumeEncoderDelta() {
    int16_t curr = 0;
    pcnt_get_counter_value(kEncoderPcntUnit, &curr);

    const int32_t rawDelta = static_cast<int32_t>(curr) - static_cast<int32_t>(encPrevCount_);
    encPrevCount_ = curr;

    // Safely recenter hardware counter well before hitting ±30000 limit
    if (curr > 16000 || curr < -16000) {
        pcnt_counter_clear(kEncoderPcntUnit);
        encPrevCount_ = 0;
    }

    const int32_t total = encRemainder_ + rawDelta;
    const int32_t detents = total / kEncoderEdgesPerDetent;
    encRemainder_ = total - (detents * kEncoderEdgesPerDetent);
    return detents;
}

ButtonEvent BoardHal::pollButton() {
    const uint32_t now = millis();
    const bool raw = digitalRead(KNOB_KEY);

    if (raw != btnRawPrev_) {
        btnLastDebounceMs_ = now;
        btnRawPrev_ = raw;
    }

    if ((now - btnLastDebounceMs_) < kDebounceMs) {
        return ButtonEvent::None;
    }

    if (raw != btnStable_) {
        btnStable_ = raw;
        if (btnStable_ == LOW) {
            btnPressedAtMs_ = now;
            btnLongFired_ = false;
        } else {
            if (!btnLongFired_) {
                return ButtonEvent::ShortPress;
            }
        }
    } else if (btnStable_ == LOW && !btnLongFired_ && (now - btnPressedAtMs_) >= kLongPressMs) {
        btnLongFired_ = true;
        return ButtonEvent::LongPress;
    }

    return ButtonEvent::None;
}

TouchState BoardHal::pollTouch() {
    TouchState state{};
    const uint32_t now = millis();

    // Emit delayed single tap if double-tap window elapsed (no I2C read needed)
    if (pendingSingleTap_ && !touchWasDown_ && (now - lastTapMs_) > kDoubleTapWindowMs) {
        pendingSingleTap_ = false;
        state.x = touchLastX_;
        state.y = touchLastY_;
        state.gesture = TouchGesture::Tap;
        return state;
    }

    // Throttle I2C touch polling (40 Hz idle / 60 Hz active) instead of hammering I2C at 1000 Hz!
    const uint32_t pollInterval = (touchWasDown_ || pendingSingleTap_) ? kTouchPollActiveMs : kTouchPollIdleMs;
    if (static_cast<uint32_t>(now - touchLastPollMs_) < pollInterval) {
        return state;
    }
    touchLastPollMs_ = now;

    if (touch_) {
        const TouchPoints& pts = touch_->getTouchPoints();
        if (pts.hasPoints()) {
            const TouchPoint& pt = pts.getPoint(0);
            state.pressed = true;
            state.x = pt.x;
            state.y = pt.y;
            touchLastX_ = pt.x;
            touchLastY_ = pt.y;

            if (!touchWasDown_) {
                touchWasDown_ = true;
                touchStartX_ = pt.x;
                touchStartY_ = pt.y;
                touchDownMs_ = now;
            }
            return state;
        }
    }

    // Finger lifted
    if (touchWasDown_) {
        touchWasDown_ = false;
        const int16_t dx = touchLastX_ - touchStartX_;
        const int16_t dy = touchLastY_ - touchStartY_;
        state.x = touchLastX_;
        state.y = touchLastY_;

        if (abs(dy) >= kSwipeThresholdPx && abs(dy) > abs(dx)) {
            pendingSingleTap_ = false;
            state.gesture = (dy < 0) ? TouchGesture::SwipeUp : TouchGesture::SwipeDown;
            return state;
        }

        if (abs(dx) >= kSwipeThresholdPx && abs(dx) >= abs(dy)) {
            pendingSingleTap_ = false;
            state.gesture = (dx < 0) ? TouchGesture::SwipeLeft : TouchGesture::SwipeRight;
            return state;
        }

        if (abs(dx) <= kTapMaxDriftPx && abs(dy) <= kTapMaxDriftPx && (now - touchDownMs_) < 350) {
            if (pendingSingleTap_ && (now - lastTapMs_) <= kDoubleTapWindowMs) {
                pendingSingleTap_ = false;
                state.gesture = TouchGesture::DoubleTap;
                return state;
            } else {
                pendingSingleTap_ = true;
                lastTapMs_ = now;
            }
        }
    }

    // Emit delayed single tap if double-tap window elapsed
    if (pendingSingleTap_ && (now - lastTapMs_) > kDoubleTapWindowMs) {
        pendingSingleTap_ = false;
        state.x = touchLastX_;
        state.y = touchLastY_;
        state.gesture = TouchGesture::Tap;
    }

    return state;
}

void BoardHal::startTone(uint32_t freqHz, uint32_t durationMs) {
    ledcWriteTone(kBuzzerLedcChannel, freqHz);
    buzzerActive_ = true;
    buzzerStopAtMs_ = millis() + durationMs;
}

void BoardHal::beepClick() {
    startTone(2800, 12);
}

void BoardHal::beepModeSwitch() {
    startTone(2000, 35);
}

void BoardHal::beepDoubleTap() {
    startTone(1400, 55);
}

void BoardHal::beepStartup() {
    ledcWriteTone(kBuzzerLedcChannel, 1800);
    delay(45);
    ledcWriteTone(kBuzzerLedcChannel, 2600);
    delay(55);
    ledcWriteTone(kBuzzerLedcChannel, 0);
}

void BoardHal::updateBuzzer() {
    if (buzzerActive_ && static_cast<int32_t>(millis() - buzzerStopAtMs_) >= 0) {
        ledcWriteTone(kBuzzerLedcChannel, 0);
        buzzerActive_ = false;
    }
}
