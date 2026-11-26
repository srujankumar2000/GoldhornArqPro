#pragma once

// Verified hardware pinout for LILYGO T-Encoder Pro (ESP32-S3-R8, 16MB Flash, 8MB OPI PSRAM)
// Reference: https://github.com/Xinyuan-LilyGO/T-Encoder-Pro

// --- 390x390 Circular QSPI AMOLED (SH8601 Rev 1 / CO5300 Rev 2) ---
#define LCD_WIDTH   390
#define LCD_HEIGHT  390

#define LCD_CS      10
#define LCD_SCLK    12
#define LCD_SDIO0   11
#define LCD_SDIO1   13
#define LCD_SDIO2   7
#define LCD_SDIO3   14
#define LCD_RST     4
#define LCD_VCI_EN  3   // Panel analog power enable (drive HIGH before display init)

// --- Capacitive I2C Touchscreen (CHSC5816 @ 0x2E Rev 1 / CST816 @ 0x15 Rev 2) ---
#define TOUCH_SDA   5
#define TOUCH_SCL   6
#define TOUCH_RST   8
#define TOUCH_INT   9

#define TOUCH_I2C_ADDR_CHSC5816  0x2E
#define TOUCH_I2C_ADDR_CST816    0x15

// --- Mechanical Rotary Encoder + Push Button ---
#define KNOB_DATA_A 1
#define KNOB_DATA_B 2
#define KNOB_KEY    0   // Active-LOW push switch (also ESP32-S3 BOOT strapping pin)

// --- Onboard Piezo Buzzer ---
#define BUZZER_DATA 17
