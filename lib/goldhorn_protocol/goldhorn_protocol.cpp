#include "goldhorn_protocol.h"

#include <algorithm>
#include <cstdlib>

namespace goldhorn {

namespace {

int clampInt(int v, int lo, int hi) {
    return std::max(lo, std::min(hi, v));
}

bool parseIntStrict(const std::string& s, int& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    const long val = std::strtol(s.c_str(), &end, 10);
    if (end == s.c_str() || *end != '\0') return false;
    out = static_cast<int>(val);
    return true;
}

}  // namespace

GoldhornDspState::GoldhornDspState() {
    for (int i = 0; i < kPresetSlotCount; ++i) {
        presets[i].index = i;
        presets[i].status = (i == 0) ? PresetSlotStatus::Active : PresetSlotStatus::Empty;
        presets[i].name.clear();
    }
}

std::vector<int> GoldhornDspState::populatedPresetIndices() const {
    std::vector<int> result;
    result.reserve(kPresetSlotCount);
    for (int i = 0; i < kPresetSlotCount; ++i) {
        if (presets[i].status != PresetSlotStatus::Empty) {
            result.push_back(i);
        }
    }
    if (result.empty()) {
        // Fallback so UI always has at least active slot selectable if map hasn't arrived yet
        result.push_back(clampInt(activePresetIndex, 0, kPresetSlotCount - 1));
    }
    return result;
}

std::string GoldhornDspState::displayPresetName(int index) const {
    const int idx = clampInt(index, 0, kPresetSlotCount - 1);
    if (!presets[idx].name.empty()) {
        return presets[idx].name;
    }
    return "Preset " + std::to_string(idx + 1);
}

std::string trimLine(const std::string& raw) {
    size_t start = 0;
    while (start < raw.size() && (raw[start] == ' ' || raw[start] == '\t' || raw[start] == '\r' || raw[start] == '\n')) {
        ++start;
    }
    size_t end = raw.size();
    while (end > start && (raw[end - 1] == ' ' || raw[end - 1] == '\t' || raw[end - 1] == '\r' || raw[end - 1] == '\n')) {
        --end;
    }
    return raw.substr(start, end - start);
}

// Exact Goldhorn P2 DSPA Pro 0..60 hardware step <-> MPD 0..100 mapping:
// Goldhorn snaps incoming MPD volume via ((vol + 1) * 60) / 100; sending round(step * 100 / 60)
// produces exact fixed points for all 61 steps (0..60) with zero delayed bounce-back!
int masterStepToMpdVol(int step) {
    const int s = clampInt(step, kMasterStepMin, kMasterStepMax);
    return (s * kMasterVolMax + (kMasterStepMax / 2)) / kMasterStepMax;
}

int mpdVolToMasterStep(int mpdVol) {
    const int v = clampInt(mpdVol, kMasterVolMin, kMasterVolMax);
    return clampInt(((v + 1) * kMasterStepMax) / kMasterVolMax, kMasterStepMin, kMasterStepMax);
}

// --- MPD :6600 Command Formatters ---
std::string formatMpdStatus() { return "status\n"; }

std::string formatMpdSetVol(int volume) {
    return "setvol " + std::to_string(clampInt(volume, kMasterVolMin, kMasterVolMax)) + "\n";
}

std::string formatMpdIdle() { return "idle mixer\n"; }

std::string formatMpdNoIdle() { return "noidle\n"; }

// --- DSP :3331 Command Formatters ---
std::string formatDspHeartbeat() { return "o  heartbeat=1:\n"; }  // Two spaces after 'o'

std::string formatDspReadIdle() { return "g read=idle:\n"; }

std::string formatDspReadConfig() { return "SET read=ConfigValue:\n"; }

std::string formatDspSetSubVol(int volume, int minVol, int maxVol) {
    const int clamped = clampInt(volume, minVol, maxVol);
    return "SET DSP_SB_VOLUME=" + std::to_string(clamped) + ":\n";
}

std::string formatDspReadPresetMap() { return "H read=DSPmode:\n"; }

std::string formatDspReadPresetNames() { return "SET read=DSP_MODE_NAME_LIST:\n"; }

std::string formatDspSetPreset(int presetIndex) {
    const int clamped = clampInt(presetIndex, 0, kPresetSlotCount - 1);
    return "G setDSPmode=" + std::to_string(clamped) + ":\n";
}

// --- MPD :6600 Parser ---
MpdParseResult parseMpdLine(const std::string& rawLine, GoldhornDspState& state) {
    MpdParseResult res{};
    const std::string line = trimLine(rawLine);
    if (line.empty()) return res;

    if (line.rfind("OK MPD", 0) == 0) {
        res.kind = MpdLineKind::Banner;
        return res;
    }
    if (line == "OK") {
        res.kind = MpdLineKind::Ok;
        return res;
    }
    if (line.rfind("ACK ", 0) == 0) {
        res.kind = MpdLineKind::AckError;
        return res;
    }
    if (line == "changed: mixer") {
        res.kind = MpdLineKind::ChangedMixer;
        return res;
    }
    if (line.rfind("volume:", 0) == 0) {
        int vol = 0;
        if (parseIntStrict(trimLine(line.substr(7)), vol)) {
            vol = clampInt(vol, kMasterVolMin, kMasterVolMax);
            state.masterVolume = vol;
            res.kind = MpdLineKind::Volume;
            res.value = vol;
        }
        return res;
    }
    if (line.rfind("mute:", 0) == 0) {
        int m = 0;
        if (parseIntStrict(trimLine(line.substr(5)), m)) {
            state.mpdMuted = (m != 0);
            res.kind = MpdLineKind::Mute;
            res.value = state.mpdMuted ? 1 : 0;
        }
        return res;
    }
    return res;
}

// --- DSP :3331 Parser ---
DspLineKind parseDspLine(const std::string& rawLine, GoldhornDspState& state) {
    std::string line = trimLine(rawLine);
    if (line.empty()) return DspLineKind::None;

    // Strip trailing ':' terminator used by Goldhorn :3331 responses
    if (!line.empty() && line.back() == ':') {
        line.pop_back();
    }

    const size_t eq = line.find('=');
    if (eq == std::string::npos) return DspLineKind::None;

    const std::string key = line.substr(0, eq);
    const std::string val = line.substr(eq + 1);

    if (key == "result" && val == "ok") {
        return DspLineKind::HeartbeatOk;
    }

    if (key == "dspswitchmode") {
        int sw = 0;
        if (parseIntStrict(val, sw)) {
            if (sw != 0) {
                state.dspSwitching = true;
                return DspLineKind::SwitchStarted;
            } else {
                state.dspSwitching = false;
                return DspLineKind::SwitchCompleted;
            }
        }
        return DspLineKind::None;
    }

    // Ignore intermediate subwoofer disable/zero glitches while DSP is mid-preset-switch
    if (state.dspSwitching && (key == "use_dsp_sb_vol" || key == "dsp_sb_vol")) {
        return DspLineKind::IgnoredDuringSwitch;
    }

    if (key == "dspmode") {
        int idx = 0;
        if (parseIntStrict(val, idx) && idx >= 0 && idx < kPresetSlotCount) {
            state.activePresetIndex = idx;
            for (int i = 0; i < kPresetSlotCount; ++i) {
                if (i == idx) {
                    state.presets[i].status = PresetSlotStatus::Active;
                } else if (state.presets[i].status == PresetSlotStatus::Active) {
                    state.presets[i].status = PresetSlotStatus::Saved;
                }
            }
            return DspLineKind::DspMode;
        }
        return DspLineKind::None;
    }

    if (key == "dsp_sb_vol") {
        int sub = 0;
        if (parseIntStrict(val, sub)) {
            state.subVolume = clampInt(sub, state.subMin, state.subMax);
            return DspLineKind::SubVolume;
        }
        return DspLineKind::None;
    }

    if (key == "dsp_min_sb_vol") {
        int v = 0;
        if (parseIntStrict(val, v)) {
            state.subMin = clampInt(v, -60, 100);
            if (state.subMin >= state.subMax) {
                state.subMax = state.subMin + 1;
            }
            state.subVolume = clampInt(state.subVolume, state.subMin, state.subMax);
            return DspLineKind::SubLimits;
        }
        return DspLineKind::None;
    }

    if (key == "dsp_max_sb_vol") {
        int v = 0;
        if (parseIntStrict(val, v)) {
            state.subMax = clampInt(v, -59, 100);
            if (state.subMax <= state.subMin) {
                state.subMin = state.subMax - 1;
            }
            state.subVolume = clampInt(state.subVolume, state.subMin, state.subMax);
            return DspLineKind::SubLimits;
        }
        return DspLineKind::None;
    }

    if (key == "use_dsp_sb_vol" || key == "exist_dsp_sb_vol") {
        int v = 0;
        if (parseIntStrict(val, v)) {
            state.subAvailable = (v != 0);
            return DspLineKind::SubLimits;
        }
        return DspLineKind::None;
    }

    if (key == "DSPmode") {
        const size_t n = std::min(val.size(), static_cast<size_t>(kPresetSlotCount));
        for (size_t i = 0; i < n; ++i) {
            const char c = val[i];
            if (c == '2') {
                state.presets[i].status = PresetSlotStatus::Active;
                state.activePresetIndex = static_cast<int>(i);
            } else if (c == '1') {
                state.presets[i].status = PresetSlotStatus::Saved;
            } else {
                state.presets[i].status = PresetSlotStatus::Empty;
            }
        }
        return DspLineKind::PresetMap;
    }

    if (key == "DSP_MODE_NAME_LIST") {
        int slot = 0;
        size_t pos = 0;
        while (slot < kPresetSlotCount && pos <= val.size()) {
            const size_t slash = val.find('/', pos);
            if (slash == std::string::npos) {
                if (pos < val.size()) {
                    state.presets[slot].name = trimLine(val.substr(pos));
                }
                break;
            }
            state.presets[slot].name = trimLine(val.substr(pos, slash - pos));
            ++slot;
            pos = slash + 1;
        }
        return DspLineKind::PresetNames;
    }

    return DspLineKind::None;
}

}  // namespace goldhorn
