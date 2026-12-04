#pragma once

#include <Arduino.h>
#include <driver/spi_master.h>
#include <cstdint>

namespace goldhorn {

enum class AmoledPanelType : uint8_t {
    SH8601 = 0,  // LILYGO T-Encoder Pro Rev 1
    CO5300 = 1,  // LILYGO T-Encoder Pro Rev 2
};

// Native ESP-IDF (Apache-2.0) 80 MHz QSPI DMA display driver for SH8601 / CO5300 circular AMOLEDs.
// Uses pipelined double-buffered internal DMA staging for zero-stall 4-wire QSPI pixel streaming.
class AmoledQspiDisplay {
public:
    AmoledQspiDisplay() = default;
    ~AmoledQspiDisplay();

    bool begin(AmoledPanelType panel,
               int8_t cs, int8_t sclk,
               int8_t d0, int8_t d1, int8_t d2, int8_t d3,
               int8_t rst,
               int16_t width, int16_t height,
               uint32_t freqHz = 80000000);

    void draw16bitRGBBitmap(int16_t x, int16_t y, const uint16_t* pixels, int16_t w, int16_t h);
    void fillScreen(uint16_t colorRgb565);
    void setBrightness(uint8_t level);
    void displayOff();
    void displayOn();

private:
    void writeCmd(uint8_t cmd);
    void writeCmdData(uint8_t cmd, const uint8_t* data, size_t len);
    void writeCmdByte(uint8_t cmd, uint8_t val);
    void setAddrWindow(int16_t x, int16_t y, int16_t w, int16_t h);
    void initPanel(AmoledPanelType panel);

    spi_device_handle_t spi_ = nullptr;
    uint16_t* dmaBuf_[2] = {nullptr, nullptr};
    size_t chunkPixels_ = 0;

    int8_t rstPin_ = -1;
    int16_t width_ = 0;
    int16_t height_ = 0;

    int16_t curX_ = -1;
    int16_t curY_ = -1;
    int16_t curW_ = -1;
    int16_t curH_ = -1;
};

}  // namespace goldhorn
