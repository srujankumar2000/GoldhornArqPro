#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace goldhorn {

constexpr int kPresetSlotCount = 8;
constexpr int kMasterVolMin = 0;
constexpr int kMasterVolMax = 100;
constexpr int kMasterStepMin = 0;
constexpr int kMasterStepMax = 60;  // Goldhorn P2 DSPA Pro hardware VOLUME_LEVEL_MAX=60
constexpr int kDefaultSubMin = 0;
constexpr int kDefaultSubMax = 30;

enum class PresetSlotStatus : uint8_t {
    Empty = 0,
    Saved = 1,
    Active = 2,
};

struct PresetSlot {
    int index = 0;  // 0..7
    PresetSlotStatus status = PresetSlotStatus::Empty;
    std::string name;
};

struct GoldhornDspState {
    int masterVolume = 50;      // 0..100 from MPD :6600
    bool mpdMuted = false;      // mute: 0/1 from MPD :6600

    int subVolume = 15;         // dsp_sb_vol from :3331
    int subMin = kDefaultSubMin;
    int subMax = kDefaultSubMax;
    bool subAvailable = true;   // exist_dsp_sb_vol / use_dsp_sb_vol

    int activePresetIndex = 0;  // 0..7
    bool dspSwitching = false;  // true while dspswitchmode=1

    std::array<PresetSlot, kPresetSlotCount> presets{};

    GoldhornDspState();

    std::vector<int> populatedPresetIndices() const;
    std::string displayPresetName(int index) const;
};

enum class MpdLineKind : uint8_t {
    None = 0,
    Banner,
    Volume,
    Mute,
    ChangedMixer,
    Ok,
    AckError,
};

struct MpdParseResult {
    MpdLineKind kind = MpdLineKind::None;
    int value = 0;
};

enum class DspLineKind : uint8_t {
    None = 0,
    HeartbeatOk,
    DspMode,
    SubVolume,
    SubLimits,
    PresetMap,
    PresetNames,
    SwitchStarted,
    SwitchCompleted,
    IgnoredDuringSwitch,
};

// --- Command Formatters ---
std::string formatMpdStatus();
std::string formatMpdSetVol(int volume);
std::string formatMpdIdle();
std::string formatMpdNoIdle();

std::string formatDspHeartbeat();
std::string formatDspReadIdle();
std::string formatDspReadConfig();
std::string formatDspSetSubVol(int volume, int minVol = kDefaultSubMin, int maxVol = kDefaultSubMax);
std::string formatDspReadPresetMap();
std::string formatDspReadPresetNames();
std::string formatDspSetPreset(int presetIndex);

// --- Response Line Parsers ---
MpdParseResult parseMpdLine(const std::string& rawLine, GoldhornDspState& state);
DspLineKind parseDspLine(const std::string& rawLine, GoldhornDspState& state);

// --- Utility ---
std::string trimLine(const std::string& raw);
int masterStepToMpdVol(int step);
int mpdVolToMasterStep(int mpdVol);

}  // namespace goldhorn
