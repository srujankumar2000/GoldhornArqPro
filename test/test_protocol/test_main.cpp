#include <unity.h>
#include "goldhorn_protocol.h"

using namespace goldhorn;

void setUp() {}
void tearDown() {}

void test_command_formatting() {
    TEST_ASSERT_EQUAL_STRING("status\n", formatMpdStatus().c_str());
    TEST_ASSERT_EQUAL_STRING("setvol 0\n", formatMpdSetVol(-5).c_str());
    TEST_ASSERT_EQUAL_STRING("setvol 85\n", formatMpdSetVol(85).c_str());
    TEST_ASSERT_EQUAL_STRING("setvol 100\n", formatMpdSetVol(150).c_str());
    TEST_ASSERT_EQUAL_STRING("idle\n", formatMpdIdle().c_str());

    // Exact two spaces after 'o'
    TEST_ASSERT_EQUAL_STRING("o  heartbeat=1:\n", formatDspHeartbeat().c_str());
    TEST_ASSERT_EQUAL_STRING("g read=idle:\n", formatDspReadIdle().c_str());
    TEST_ASSERT_EQUAL_STRING("SET read=ConfigValue:\n", formatDspReadConfig().c_str());
    TEST_ASSERT_EQUAL_STRING("SET DSP_SB_VOLUME=0:\n", formatDspSetSubVol(-3).c_str());
    TEST_ASSERT_EQUAL_STRING("SET DSP_SB_VOLUME=28:\n", formatDspSetSubVol(28).c_str());
    TEST_ASSERT_EQUAL_STRING("SET DSP_SB_VOLUME=30:\n", formatDspSetSubVol(99).c_str());
    TEST_ASSERT_EQUAL_STRING("H read=DSPmode:\n", formatDspReadPresetMap().c_str());
    TEST_ASSERT_EQUAL_STRING("SET read=DSP_MODE_NAME_LIST:\n", formatDspReadPresetNames().c_str());
    TEST_ASSERT_EQUAL_STRING("G setDSPmode=0:\n", formatDspSetPreset(-1).c_str());
    TEST_ASSERT_EQUAL_STRING("G setDSPmode=3:\n", formatDspSetPreset(3).c_str());
    TEST_ASSERT_EQUAL_STRING("G setDSPmode=7:\n", formatDspSetPreset(12).c_str());
}

void test_mpd_parsing() {
    GoldhornDspState st;
    TEST_ASSERT_EQUAL_INT(static_cast<int>(MpdLineKind::Banner),
                          static_cast<int>(parseMpdLine("OK MPD 0.20.0\n", st).kind));

    auto rVol = parseMpdLine("volume: 85\n", st);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(MpdLineKind::Volume), static_cast<int>(rVol.kind));
    TEST_ASSERT_EQUAL_INT(85, st.masterVolume);

    auto rMute = parseMpdLine("mute: 1\n", st);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(MpdLineKind::Mute), static_cast<int>(rMute.kind));
    TEST_ASSERT_TRUE(st.mpdMuted);

    auto rChg = parseMpdLine("changed: mixer\n", st);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(MpdLineKind::ChangedMixer), static_cast<int>(rChg.kind));

    auto rOk = parseMpdLine("OK\n", st);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(MpdLineKind::Ok), static_cast<int>(rOk.kind));
}

void test_dsp_preset_map_and_names() {
    GoldhornDspState st;
    TEST_ASSERT_EQUAL_INT(static_cast<int>(DspLineKind::PresetMap),
                          static_cast<int>(parseDspLine("DSPmode=12100010:\n", st)));

    TEST_ASSERT_EQUAL_INT(1, st.activePresetIndex);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(PresetSlotStatus::Saved), static_cast<int>(st.presets[0].status));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(PresetSlotStatus::Active), static_cast<int>(st.presets[1].status));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(PresetSlotStatus::Saved), static_cast<int>(st.presets[2].status));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(PresetSlotStatus::Empty), static_cast<int>(st.presets[3].status));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(PresetSlotStatus::Saved), static_cast<int>(st.presets[6].status));

    const auto populated = st.populatedPresetIndices();
    TEST_ASSERT_EQUAL_UINT32(4, populated.size());
    TEST_ASSERT_EQUAL_INT(0, populated[0]);
    TEST_ASSERT_EQUAL_INT(1, populated[1]);
    TEST_ASSERT_EQUAL_INT(2, populated[2]);
    TEST_ASSERT_EQUAL_INT(6, populated[3]);

    TEST_ASSERT_EQUAL_INT(static_cast<int>(DspLineKind::PresetNames),
                          static_cast<int>(parseDspLine("DSP_MODE_NAME_LIST=Driver/All Seats/Bass Boost///Night/SQ/:\n", st)));
    TEST_ASSERT_EQUAL_STRING("Driver", st.displayPresetName(0).c_str());
    TEST_ASSERT_EQUAL_STRING("All Seats", st.displayPresetName(1).c_str());
    TEST_ASSERT_EQUAL_STRING("Bass Boost", st.displayPresetName(2).c_str());
    TEST_ASSERT_EQUAL_STRING("Preset 4", st.displayPresetName(3).c_str());  // Empty falls back cleanly
    TEST_ASSERT_EQUAL_STRING("SQ", st.displayPresetName(6).c_str());
}

void test_dsp_switch_mode_ignores_intermediate_sub_zero() {
    GoldhornDspState st;
    st.subVolume = 24;
    st.subAvailable = true;

    TEST_ASSERT_EQUAL_INT(static_cast<int>(DspLineKind::SwitchStarted),
                          static_cast<int>(parseDspLine("dspswitchmode=1:\n", st)));
    TEST_ASSERT_TRUE(st.dspSwitching);

    // Transient frames during preset switch MUST be ignored
    TEST_ASSERT_EQUAL_INT(static_cast<int>(DspLineKind::IgnoredDuringSwitch),
                          static_cast<int>(parseDspLine("use_dsp_sb_vol=0:\n", st)));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(DspLineKind::IgnoredDuringSwitch),
                          static_cast<int>(parseDspLine("dsp_sb_vol=0:\n", st)));
    TEST_ASSERT_EQUAL_INT(24, st.subVolume);
    TEST_ASSERT_TRUE(st.subAvailable);

    // Switch completes -> subsequent sub volume & mode apply cleanly
    TEST_ASSERT_EQUAL_INT(static_cast<int>(DspLineKind::SwitchCompleted),
                          static_cast<int>(parseDspLine("dspswitchmode=0:\n", st)));
    TEST_ASSERT_FALSE(st.dspSwitching);

    TEST_ASSERT_EQUAL_INT(static_cast<int>(DspLineKind::DspMode),
                          static_cast<int>(parseDspLine("dspmode=2:\n", st)));
    TEST_ASSERT_EQUAL_INT(2, st.activePresetIndex);

    TEST_ASSERT_EQUAL_INT(static_cast<int>(DspLineKind::SubVolume),
                          static_cast<int>(parseDspLine("dsp_sb_vol=28:\n", st)));
    TEST_ASSERT_EQUAL_INT(28, st.subVolume);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_command_formatting);
    RUN_TEST(test_mpd_parsing);
    RUN_TEST(test_dsp_preset_map_and_names);
    RUN_TEST(test_dsp_switch_mode_ignores_intermediate_sub_zero);
    return UNITY_END();
}
