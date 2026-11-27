#pragma once

#include <cstdint>

namespace goldhorn {

enum class ThermalLevel : uint8_t {
    Normal = 0,
    Throttled = 1,  // Cap AMOLED brightness to Low (65) while keeping all controls active
    Critical = 2,   // Show HIGH TEMP warning & shut down to deep sleep
};

// Pure C++17 two-stage thermal protection state machine (unit-tested natively).
// Calibrated against live LILYGO T-Encoder Pro measurements (~61.6 C die at ~26 C ambient while active;
// ~0 C self-heating offset when cold-booting or waking from Deep Sleep).
class ThermalGuard {
public:
    static constexpr float kThrottleEnterC  = 80.0f;  // Active die (~45 C cabin) -> cap AMOLED to Low
    static constexpr float kThrottleExitC   = 74.0f;  // Hysteresis recovery
    static constexpr float kShutdownEnterC  = 95.0f;  // Active die (~60 C cabin) -> HIGH TEMP & Deep Sleep
    static constexpr float kBootOverheatC   = 72.0f;  // Cold/asleep enclosure (>=72 C sun-baked) -> warn & shut down
    static constexpr float kWakeCoolSafeC   = 65.0f;  // Resume from thermal sleep once cooled below 65 C
    static constexpr uint8_t kCriticalConfirmSamples = 2;

    ThermalLevel update(float dieTempC) {
        lastTempC_ = dieTempC;

        if (dieTempC >= kShutdownEnterC) {
            if (criticalStreak_ < 255) {
                ++criticalStreak_;
            }
            if (criticalStreak_ >= kCriticalConfirmSamples) {
                level_ = ThermalLevel::Critical;
                return level_;
            }
            // Even on the first critical sample, immediately throttle brightness
            level_ = ThermalLevel::Throttled;
            return level_;
        }

        criticalStreak_ = 0;

        if (level_ == ThermalLevel::Normal) {
            if (dieTempC >= kThrottleEnterC) {
                level_ = ThermalLevel::Throttled;
            }
        } else if (level_ == ThermalLevel::Throttled) {
            if (dieTempC < kThrottleExitC) {
                level_ = ThermalLevel::Normal;
            }
        } else if (level_ == ThermalLevel::Critical) {
            if (dieTempC < kWakeCoolSafeC) {
                level_ = (dieTempC >= kThrottleEnterC) ? ThermalLevel::Throttled : ThermalLevel::Normal;
            }
        }
        return level_;
    }

    static bool isBootOverheated(float dieTempC, bool wokeFromThermalSleep) {
        return wokeFromThermalSleep ? (dieTempC >= kWakeCoolSafeC) : (dieTempC >= kBootOverheatC);
    }

    static bool isSafeToResumeFromSleep(float dieTempC) {
        return dieTempC < kWakeCoolSafeC;
    }

    ThermalLevel level() const { return level_; }
    bool isThrottled() const { return level_ != ThermalLevel::Normal; }
    bool isCritical() const { return level_ == ThermalLevel::Critical; }
    float lastTempC() const { return lastTempC_; }

private:
    ThermalLevel level_ = ThermalLevel::Normal;
    uint8_t criticalStreak_ = 0;
    float lastTempC_ = 0.0f;
};

}  // namespace goldhorn
