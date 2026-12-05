#include "amoled_qspi.h"

#include <esp_heap_caps.h>
#include <algorithm>
#include <cstring>

namespace goldhorn {

namespace {

constexpr uint8_t kCmdSwReset        = 0x01;
constexpr uint8_t kCmdSleepIn        = 0x10;
constexpr uint8_t kCmdSleepOut       = 0x11;
constexpr uint8_t kCmdNorOn          = 0x13;
constexpr uint8_t kCmdInvOff         = 0x20;
constexpr uint8_t kCmdDispOff        = 0x28;
constexpr uint8_t kCmdDispOn         = 0x29;
constexpr uint8_t kCmdCaSet          = 0x2A;
constexpr uint8_t kCmdPaSet          = 0x2B;
constexpr uint8_t kCmdPixFmt         = 0x3A;
constexpr uint8_t kCmdBrightnessNor  = 0x51;
constexpr uint8_t kCmdCtrlD1         = 0x53;
constexpr uint8_t kCmdWce            = 0x58;
constexpr uint8_t kCmdBrightnessHbm  = 0x63;
constexpr uint8_t kCmdSpiModeCtl     = 0xC4;

// QSPI MIPI-DBI opcodes (1-1-1 for commands, 1-1-4 for pixel data)
constexpr uint8_t  kQspiCmdPrefix    = 0x02;
constexpr uint8_t  kQspiPixPrefix    = 0x32;
constexpr uint32_t kAddrRamWr        = 0x002C00;
constexpr uint32_t kAddrRamWrCont    = 0x003C00;

constexpr size_t kDefaultChunkPixels = 8192;  // 16 KB per DMA staging buffer (x2 = 32 KB internal SRAM)

// Fast 32-bit word byte-swap (2 RGB565 pixels per loop iteration, little-endian -> big-endian)
inline void copySwapRgb565(uint16_t* dst, const uint16_t* src, size_t count) {
    size_t i = 0;
    if ((reinterpret_cast<uintptr_t>(src) & 3u) == 0 && (reinterpret_cast<uintptr_t>(dst) & 3u) == 0) {
        auto* d32 = reinterpret_cast<uint32_t*>(dst);
        const auto* s32 = reinterpret_cast<const uint32_t*>(src);
        const size_t pairs = count >> 1;
        for (size_t p = 0; p < pairs; ++p) {
            const uint32_t v = s32[p];
            d32[p] = ((v & 0x00FF00FFu) << 8) | ((v & 0xFF00FF00u) >> 8);
        }
        i = pairs << 1;
    }
    for (; i < count; ++i) {
        const uint16_t v = src[i];
        dst[i] = static_cast<uint16_t>((v << 8) | (v >> 8));
    }
}

}  // namespace

AmoledQspiDisplay::~AmoledQspiDisplay() {
    for (int i = 0; i < 2; ++i) {
        if (dmaBuf_[i]) {
            heap_caps_free(dmaBuf_[i]);
            dmaBuf_[i] = nullptr;
        }
    }
    if (spi_) {
        spi_bus_remove_device(spi_);
        spi_ = nullptr;
    }
}

bool AmoledQspiDisplay::begin(AmoledPanelType panel,
                              int8_t cs, int8_t sclk,
                              int8_t d0, int8_t d1, int8_t d2, int8_t d3,
                              int8_t rst,
                              int16_t width, int16_t height,
                              uint32_t freqHz) {
    rstPin_ = rst;
    width_ = width;
    height_ = height;

    chunkPixels_ = kDefaultChunkPixels;
    dmaBuf_[0] = static_cast<uint16_t*>(heap_caps_malloc(chunkPixels_ * sizeof(uint16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
    dmaBuf_[1] = static_cast<uint16_t*>(heap_caps_malloc(chunkPixels_ * sizeof(uint16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
    if (!dmaBuf_[0] || !dmaBuf_[1]) {
        if (dmaBuf_[0]) heap_caps_free(dmaBuf_[0]);
        if (dmaBuf_[1]) heap_caps_free(dmaBuf_[1]);
        chunkPixels_ = 4096;
        dmaBuf_[0] = static_cast<uint16_t*>(heap_caps_malloc(chunkPixels_ * sizeof(uint16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
        dmaBuf_[1] = static_cast<uint16_t*>(heap_caps_malloc(chunkPixels_ * sizeof(uint16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
        if (!dmaBuf_[0] || !dmaBuf_[1]) {
            Serial.println("[HAL] ERROR: Failed to allocate QSPI DMA staging buffers");
            return false;
        }
    }

    spi_bus_config_t busCfg = {};
    busCfg.data0_io_num = d0;
    busCfg.data1_io_num = d1;
    busCfg.sclk_io_num = sclk;
    busCfg.data2_io_num = d2;
    busCfg.data3_io_num = d3;
    busCfg.max_transfer_sz = static_cast<int>(chunkPixels_ * sizeof(uint16_t) + 16);
    busCfg.flags = SPICOMMON_BUSFLAG_MASTER | SPICOMMON_BUSFLAG_QUAD;

    esp_err_t err = spi_bus_initialize(SPI2_HOST, &busCfg, SPI_DMA_CH_AUTO);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        Serial.printf("[HAL] ERROR: spi_bus_initialize failed (0x%X)\n", static_cast<unsigned>(err));
        return false;
    }

    spi_device_interface_config_t devCfg = {};
    devCfg.command_bits = 8;
    devCfg.address_bits = 24;
    devCfg.dummy_bits = 0;
    devCfg.mode = 0;
    devCfg.clock_speed_hz = static_cast<int>(freqHz);
    devCfg.spics_io_num = cs;
    devCfg.flags = SPI_DEVICE_HALFDUPLEX;
    devCfg.queue_size = 4;

    err = spi_bus_add_device(SPI2_HOST, &devCfg, &spi_);
    if (err != ESP_OK) {
        Serial.printf("[HAL] ERROR: spi_bus_add_device failed (0x%X)\n", static_cast<unsigned>(err));
        return false;
    }

    initPanel(panel);
    return true;
}

void AmoledQspiDisplay::writeCmd(uint8_t cmd) {
    writeCmdData(cmd, nullptr, 0);
}

void AmoledQspiDisplay::writeCmdByte(uint8_t cmd, uint8_t val) {
    writeCmdData(cmd, &val, 1);
}

void AmoledQspiDisplay::writeCmdData(uint8_t cmd, const uint8_t* data, size_t len) {
    if (!spi_) return;
    spi_transaction_t t = {};
    t.cmd = kQspiCmdPrefix;
    t.addr = static_cast<uint32_t>(cmd) << 8;
    t.length = len * 8;
    t.tx_buffer = (len > 0) ? data : nullptr;
    spi_device_polling_transmit(spi_, &t);
}

void AmoledQspiDisplay::initPanel(AmoledPanelType panel) {
    if (rstPin_ >= 0) {
        pinMode(rstPin_, OUTPUT);
        digitalWrite(rstPin_, HIGH);
        delay(10);
        digitalWrite(rstPin_, LOW);
        delay(200);
        digitalWrite(rstPin_, HIGH);
        delay(200);
    } else {
        writeCmd(kCmdSwReset);
        delay(200);
    }

    if (panel == AmoledPanelType::CO5300) {
        // LILYGO T-Encoder Pro Rev 2 (CO5300)
        writeCmd(kCmdSleepOut);
        delay(120);
        writeCmdByte(0xFE, 0x00);
        writeCmdByte(kCmdSpiModeCtl, 0x80);
        writeCmdByte(kCmdPixFmt, 0x55);         // 16-bit RGB565
        writeCmdByte(kCmdCtrlD1, 0x20);
        writeCmdByte(kCmdBrightnessHbm, 0xFF);
        writeCmd(kCmdDispOn);
        writeCmdByte(kCmdBrightnessNor, 0xD0);
        writeCmdByte(kCmdWce, 0x00);
        writeCmd(kCmdInvOff);
        delay(10);
    } else {
        // LILYGO T-Encoder Pro Rev 1 (SH8601)
        writeCmd(kCmdSleepOut);
        delay(120);
        writeCmd(kCmdNorOn);
        writeCmd(kCmdInvOff);
        writeCmdByte(kCmdPixFmt, 0x05);         // 16-bit RGB565
        writeCmd(kCmdDispOn);
        writeCmdByte(kCmdCtrlD1, 0x28);
        writeCmdByte(kCmdBrightnessNor, 0xD0);
        writeCmdByte(kCmdWce, 0x00);
        delay(10);
    }
}

void AmoledQspiDisplay::setAddrWindow(int16_t x, int16_t y, int16_t w, int16_t h) {
    if (x == curX_ && y == curY_ && w == curW_ && h == curH_) {
        return;
    }
    curX_ = x;
    curY_ = y;
    curW_ = w;
    curH_ = h;

    const uint16_t x0 = static_cast<uint16_t>(x);
    const uint16_t x1 = static_cast<uint16_t>(x + w - 1);
    const uint16_t y0 = static_cast<uint16_t>(y);
    const uint16_t y1 = static_cast<uint16_t>(y + h - 1);

    const uint8_t ca[4] = {
        static_cast<uint8_t>(x0 >> 8), static_cast<uint8_t>(x0 & 0xFF),
        static_cast<uint8_t>(x1 >> 8), static_cast<uint8_t>(x1 & 0xFF),
    };
    const uint8_t pa[4] = {
        static_cast<uint8_t>(y0 >> 8), static_cast<uint8_t>(y0 & 0xFF),
        static_cast<uint8_t>(y1 >> 8), static_cast<uint8_t>(y1 & 0xFF),
    };
    writeCmdData(kCmdCaSet, ca, 4);
    writeCmdData(kCmdPaSet, pa, 4);
}

void AmoledQspiDisplay::draw16bitRGBBitmap(int16_t x, int16_t y, const uint16_t* pixels, int16_t w, int16_t h) {
    if (!spi_ || !pixels || w <= 0 || h <= 0) return;

    setAddrWindow(x, y, w, h);

    const size_t totalPixels = static_cast<size_t>(w) * static_cast<size_t>(h);
    spi_transaction_t trans[2] = {};
    int inFlight = 0;
    int slot = 0;
    size_t sent = 0;
    bool firstChunk = true;

    while (sent < totalPixels) {
        // Wait for the oldest in-flight DMA chunk BEFORE reusing its buffer slot
        if (inFlight >= 2) {
            spi_transaction_t* done = nullptr;
            spi_device_get_trans_result(spi_, &done, pdMS_TO_TICKS(100));
            --inFlight;
        }

        const size_t n = std::min(chunkPixels_, totalPixels - sent);
        copySwapRgb565(dmaBuf_[slot], pixels + sent, n);

        spi_transaction_t& t = trans[slot];
        memset(&t, 0, sizeof(t));
        t.flags = SPI_TRANS_MODE_QIO;
        t.cmd = kQspiPixPrefix;
        t.addr = firstChunk ? kAddrRamWr : kAddrRamWrCont;
        t.length = n * 16;  // bits
        t.tx_buffer = dmaBuf_[slot];

        if (spi_device_queue_trans(spi_, &t, pdMS_TO_TICKS(100)) == ESP_OK) {
            ++inFlight;
        }
        firstChunk = false;
        sent += n;
        slot ^= 1;
    }

    while (inFlight > 0) {
        spi_transaction_t* done = nullptr;
        spi_device_get_trans_result(spi_, &done, pdMS_TO_TICKS(100));
        --inFlight;
    }
}

void AmoledQspiDisplay::fillScreen(uint16_t colorRgb565) {
    if (!spi_ || width_ <= 0 || height_ <= 0) return;
    setAddrWindow(0, 0, width_, height_);

    const uint16_t swapped = static_cast<uint16_t>((colorRgb565 << 8) | (colorRgb565 >> 8));
    for (size_t i = 0; i < chunkPixels_; ++i) {
        dmaBuf_[0][i] = swapped;
    }

    const size_t totalPixels = static_cast<size_t>(width_) * static_cast<size_t>(height_);
    size_t sent = 0;
    bool firstChunk = true;
    while (sent < totalPixels) {
        const size_t n = std::min(chunkPixels_, totalPixels - sent);
        spi_transaction_t t = {};
        t.flags = SPI_TRANS_MODE_QIO;
        t.cmd = kQspiPixPrefix;
        t.addr = firstChunk ? kAddrRamWr : kAddrRamWrCont;
        t.length = n * 16;
        t.tx_buffer = dmaBuf_[0];
        spi_device_transmit(spi_, &t);
        firstChunk = false;
        sent += n;
    }
}

void AmoledQspiDisplay::setBrightness(uint8_t level) {
    writeCmdByte(kCmdBrightnessNor, level);
}

void AmoledQspiDisplay::displayOff() {
    writeCmd(kCmdDispOff);
    delay(120);
    writeCmd(kCmdSleepIn);
    delay(120);
}

void AmoledQspiDisplay::displayOn() {
    writeCmd(kCmdDispOn);
    delay(120);
    writeCmd(kCmdSleepOut);
    delay(120);
}

}  // namespace goldhorn
