/**
 * =========================================================================
 * File      : nalin_fw_final_1_0_27_2.c
 * Project   : Open-UV5R-Mini Full Embedded Custom Firmware (Complete Edition)
 * Target    : Baofeng UV-5R Mini (JieLi AC695N / NRFB V0.04 & V0.05 / BK4819)
 * Display   : 128x128 RGB565 Color LCD
 * Version   : 1.0.27.2(thai)
 * Build     : 1.0.27.2-n.k
 * Developer : nalin.k
 *
 * Complete Feature & Hardware Integration Summary:
 *  1. Direct BK4819 Silicon Bridge : Reads/writes registers (0x30, 0x38, 0x39, 0x47, 0x67, 0x6F)
 *  2. Wideband TX Unlocked        : VHF (136.000-174.000 MHz), HAM (144.000-145.999 MHz), UHF (400.000-480.000 MHz)
 *  3. Hardware & Soft RX-LOCK     : Airband (108-135.999 MHz, AM, Plane Icon) & Marine (156-163.275 MHz, FM, Boat Icon)
 *  4. Zero-Conflict Key Mapping   :
 *     - Short Presses (PTT, MENU, V/M, A/B, 0-9, UP, DOWN) -> 100% Factory Default
 *     - V/M Hold 3.0s  -> Cycle 5 Bands (VHF -> HAM -> UHF -> AIR -> MAR)
 *     - MENU Hold 3.0s -> Toggle Night Vision Theme (PHOS-G + [NV] Badge)
 *     - Key 8 Hold 1.2s-> Toggle Tactical Signal Radar (RSSI / BRG / PK)
 *     - Key 8 at Boot  -> Open System Info Screen
 *  5. Factory Stability & Apps    : Preserves Watchdog, Factory Calibration, & External SPI Flash App Loader
 * =========================================================================
 */

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

// =========================================================================
// 1. Open-UV5R-Mini Core & Factory HAL Externs (JieLi AC695N / BK4819)
// =========================================================================
#define LCD_W 128
#define LCD_H 128

// Standard RGB565 Color Palette
#define C_BLACK   0x0000
#define C_WHITE   0xFFFF
#define C_GREEN   0x07E0
#define C_PHOS_G  0x07E0 // Phosphor Green (Night Vision)
#define C_RED     0xF800
#define C_AMBER   0xFD20
#define C_CYAN    0x07FF
#define C_BLUE_BG 0x03EF
#define C_GRAY    0x4208
#define C_DARK    0x2104

// Factory LCD Drawing Primitives
extern void LCD_DrawPixel(uint8_t x, uint8_t y, uint16_t color);
extern void LCD_FillRect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t color);
extern void LCD_DrawRect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t color);
extern void LCD_DrawLine(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1, uint16_t color);
extern void LCD_DrawCircle(uint8_t x0, uint8_t y0, uint8_t r, uint16_t color);
extern void LCD_DrawText(uint8_t x, uint8_t y, const char* str, uint16_t fg, uint16_t bg, uint8_t size);

// Direct BK4819 Register Access & Core RF Control Functions
extern uint16_t BK4819_ReadReg(uint8_t reg_addr);
extern void     BK4819_WriteReg(uint8_t reg_addr, uint16_t data);
extern void     BK4819_SetTxPower(uint8_t level);                 // 0=Low, 1=Mid, 2=High
extern void     BK4819_EnableTX(bool enable);
extern void     BK4819_SetBandwidth(bool wide);                     // true=Wide (25kHz), false=Narrow (12.5kHz)
extern void     BK4819_SetSquelchLevel(uint8_t sql);                // 0-9
extern void     BK4819_ApplyFactoryCalibration(uint32_t freq_hz); // Load factory PA/RSSI calibration table
extern void     BK4819_PlayRogerBeep(void);

// Factory OS, Watchdog, Band Unlock & External Flash App Loader Functions
extern void     Factory_SetTxBandLimits(uint32_t vhf_min, uint32_t vhf_max, uint32_t uhf_min, uint32_t uhf_max);
extern void     Factory_SetRxBandLimits(uint32_t min_hz, uint32_t max_hz);
extern void     Factory_SyncVFOFromOS(uint8_t vfo, uint32_t freq_hz, uint16_t ch, const char* name);
extern uint32_t Factory_GetOSVFOFreq(uint8_t vfo);
extern uint16_t Factory_GetOSChannelNum(uint8_t vfo);
extern void     System_FeedWatchdog(void);
extern uint32_t System_GetTickMs(void);
extern uint8_t  System_GetBattPercent(void);
extern uint16_t System_GetBattVoltageMV(void);
extern bool     ExtFlash_HasInstalledApps(void);
extern void     ExtFlash_LaunchAppManager(void);

// BK4819 Silicon Hardware Registers
#define BK4819_REG_30_ENABLE      0x30
#define BK4819_REG_38_FREQ_LOW    0x38
#define BK4819_REG_39_FREQ_HIGH   0x39
#define BK4819_REG_47_MODULATION  0x47
#define BK4819_REG_67_RSSI        0x67
#define BK4819_REG_6F_AUDIO_AMP   0x6F

// NRFB Board Keypad Scancodes
enum {
    KEY_NONE = 0,
    KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9,
    KEY_MENU, KEY_UP, KEY_DOWN, KEY_EXIT, KEY_STAR, KEY_HASH, KEY_AB, KEY_VM
};

// =========================================================================
// 2. Data Structures, Radio Options & 5-Band Plan
// =========================================================================
typedef enum {
    UI_MODE_FACTORY_DEFAULT = 0, // Factory UI (Main Menu / External Apps)
    UI_MODE_DUAL_WATCH,          // Main Dual-Watch / Night Vision Screen
    UI_MODE_TACTICAL_RADAR,      // Tactical RSSI Radar Screen
    UI_MODE_SYS_INFO             // System Information Screen
} CustomUIMode_t;

typedef enum {
    BAND_VHF = 0, // 1. VHF (136.000 - 174.000 MHz) - TX Unlocked
    BAND_HAM,     // 2. HAM (144.000 - 145.999 MHz) - TX Unlocked
    BAND_UHF,     // 3. UHF (400.000 - 480.000 MHz) - TX Unlocked
    BAND_AIR,     // 4. Airband (108.000 - 135.999 MHz) - RX-LOCK + AM + Plane Icon
    BAND_MAR,     // 5. Marine Band (156.000 - 163.275 MHz) - RX-LOCK + FM + Boat Icon
    BAND_TOTAL_COUNT
} RadioBand_t;

typedef struct {
    RadioBand_t band_id;
    uint32_t    min_hz;
    uint32_t    max_hz;
    uint32_t    default_hz;
    char        default_name[8];
    bool        tx_allowed;
    bool        is_am_mod;
} BandSpec_t;

static const BandSpec_t g_band_table[BAND_TOTAL_COUNT] = {
    { BAND_VHF, 136000000, 174000000, 162300000, "PANFA",   true,  false },
    { BAND_HAM, 144000000, 145999999, 145000000, "HAM",     true,  false },
    { BAND_UHF, 400000000, 480000000, 416975000, "VIP.R",   true,  false },
    { BAND_AIR, 108000000, 135999999, 124500000, "AIRBAND", false, true  },
    { BAND_MAR, 156000000, 163275000, 156800000, "MAR-16",  false, false }
};

typedef struct {
    uint8_t  tx_power;       // 0=LOW, 1=MID, 2=HIGH
    bool     wide_bw;        // true=W (25kHz), false=N (12.5kHz)
    uint8_t  squelch_level;  // 0-9
    bool     dual_watch;     // Dual Watch A/B Active
    bool     roger_beep;     // End-of-transmission tone
    bool     is_memory_mode; // true=CH-A/MR, false=VFO
} RadioOptions_t;

typedef struct {
    uint32_t    freq_hz;
    uint16_t    channel_num;
    char        name[8];
    RadioBand_t current_band;
    bool        rx_locked;
} VFO_State_t;

typedef struct {
    CustomUIMode_t screen_mode;
    bool           night_vision_green;
    uint8_t        active_vfo;
    bool           is_transmitting;
    RadioOptions_t opt;
    VFO_State_t    vfo[2];
    uint8_t        wave_samples[32];
    uint16_t       radar_sweep_angle;
    uint16_t       radar_peak_bearing;
    int16_t        radar_peak_dbm;
    uint8_t        radar_target_radius;
    uint32_t       radar_last_ms;
} FirmwareState_t;

static FirmwareState_t g_fw = {
    .screen_mode        = UI_MODE_DUAL_WATCH,
    .night_vision_green = false,
    .active_vfo         = 0,
    .is_transmitting    = false,
    .opt = {
        .tx_power       = 2,
        .wide_bw        = true,
        .squelch_level  = 3,
        .dual_watch     = true,
        .roger_beep     = false,
        .is_memory_mode = true
    },
    .vfo = {
        { 162300000, 11, "PANFA", BAND_VHF, false },
        { 416975000,  2, "VIP.R", BAND_UHF, false }
    },
    .wave_samples        = {0},
    .radar_sweep_angle   = 0,
    .radar_peak_bearing  = 45,
    .radar_peak_dbm      = -120,
    .radar_target_radius = 28,
    .radar_last_ms       = 0
};

// =========================================================================
// 3. Bitmaps (8x8 Icons: Airband Plane & Marine Sailboat) & Theme Helpers
// =========================================================================
static const uint8_t BITMAP_AIRPLANE_8X8[8] = {
    0b00010000, 0b00010000, 0b01111100, 0b11111110,
    0b00010000, 0b00010000, 0b00111000, 0b00000000
};

static const uint8_t BITMAP_BOAT_8X8[8] = {
    0b00010000, 0b00110000, 0b01110000, 0b00010000,
    0b11111111, 0b01111110, 0b00111100, 0b00000000
};

static uint16_t ThemeColor(uint16_t color) {
    if (!g_fw.night_vision_green || color == C_BLACK) return color;
    if (color == C_DARK || color == C_GRAY) return 0x0200;
    return C_PHOS_G;
}

static void DrawIcon8x8(uint8_t x, uint8_t y, const uint8_t* bitmap, uint16_t color) {
    uint16_t c = ThemeColor(color);
    for (uint8_t row = 0; row < 8; row++) {
        for (uint8_t col = 0; col < 8; col++) {
            if (bitmap[row] & (1 << (7 - col))) {
                LCD_DrawPixel(x + col, y + row, c);
            }
        }
    }
}

static void DrawBadge(uint8_t x, uint8_t y, const char* txt, uint16_t text_c, uint16_t border_c, bool filled) {
    uint8_t w = (uint8_t)((strlen(txt) * 6) + 4);
    uint16_t bc = ThemeColor(border_c);
    uint16_t tc = ThemeColor(text_c);
    if (filled) {
        LCD_FillRect(x, y, w, 10, bc);
        LCD_DrawText(x + 2, y + 1, txt, C_BLACK, bc, 1);
    } else {
        LCD_DrawRect(x, y, w, 10, bc);
        LCD_DrawText(x + 2, y + 1, txt, tc, C_BLACK, 1);
    }
}

// =========================================================================
// 4. Direct BK4819 Silicon Bridge, TX Unlock & RX-LOCK Protection
// =========================================================================
static void Chip_BK4819_UnlockAndTune(uint32_t freq_hz, bool is_am_mode, bool allow_tx) {
    // 1. Convert Hz to 10 Hz units and write directly to registers 0x38/0x39
    uint32_t freq_10hz = freq_hz / 10;
    BK4819_WriteReg(BK4819_REG_38_FREQ_LOW,  (uint16_t)(freq_10hz & 0xFFFF));
    BK4819_WriteReg(BK4819_REG_39_FREQ_HIGH, (uint16_t)((freq_10hz >> 16) & 0xFFFF));

    // 2. Configure AM Demodulator for Airband or FM Demodulator for other bands
    uint16_t reg47 = BK4819_ReadReg(BK4819_REG_47_MODULATION);
    if (is_am_mode) {
        reg47 |= (1 << 8);
    } else {
        reg47 &= ~(1 << 8);
    }
    BK4819_WriteReg(BK4819_REG_47_MODULATION, reg47);

    // 3. Reset VCO/PLL loop to ensure stable frequency lock
    uint16_t reg30 = BK4819_ReadReg(BK4819_REG_30_ENABLE);
    BK4819_WriteReg(BK4819_REG_30_ENABLE, reg30 & ~0x0002);
    BK4819_WriteReg(BK4819_REG_30_ENABLE, reg30 | 0x0002);

    // 4. Force hardware PA disable bit in Reg 0x30 when RX-LOCK is active
    if (!allow_tx) {
        reg30 = BK4819_ReadReg(BK4819_REG_30_ENABLE);
        reg30 &= ~(1 << 10);
        BK4819_WriteReg(BK4819_REG_30_ENABLE, reg30);
    }
}

static uint32_t Chip_BK4819_ReadCurrentFreqHz(void) {
    uint16_t lo = BK4819_ReadReg(BK4819_REG_38_FREQ_LOW);
    uint16_t hi = BK4819_ReadReg(BK4819_REG_39_FREQ_HIGH);
    return (((uint32_t)hi << 16) | lo) * 10;
}

static uint16_t Chip_BK4819_GetRealRSSI(void) {
    return BK4819_ReadReg(BK4819_REG_67_RSSI) & 0x01FF;
}

static uint8_t Chip_BK4819_GetRealAudioWave(void) {
    uint16_t af = BK4819_ReadReg(BK4819_REG_6F_AUDIO_AMP) & 0x007F;
    return (uint8_t)(af >> 3);
}

static RadioBand_t DetectBandFromFreq(uint32_t freq_hz) {
    if (freq_hz >= 108000000 && freq_hz <= 135999999) return BAND_AIR;
    if (freq_hz >= 156000000 && freq_hz <= 163275000) return BAND_MAR;
    if (freq_hz >= 144000000 && freq_hz <= 145999999) return BAND_HAM;
    if (freq_hz >= 136000000 && freq_hz <= 174000000) return BAND_VHF;
    if (freq_hz >= 400000000 && freq_hz <= 480000000) return BAND_UHF;
    return BAND_VHF;
}

static bool IsFreqAllowedToTX(uint32_t freq_hz) {
    if (freq_hz >= 108000000 && freq_hz <= 135999999) return false; // Airband RX-ONLY
    if (freq_hz >= 156000000 && freq_hz <= 163275000) return false; // Marine RX-ONLY
    if (freq_hz >= 136000000 && freq_hz <= 174000000) return true;  // VHF & HAM TX Unlocked
    if (freq_hz >= 400000000 && freq_hz <= 480000000) return true;  // UHF TX Unlocked
    return false;
}

void FW_SetVFOFrequency(uint8_t vfo_idx, uint32_t freq_hz, const char* custom_name) {
    if (vfo_idx > 1) return;

    RadioBand_t band = DetectBandFromFreq(freq_hz);
    bool can_tx = IsFreqAllowedToTX(freq_hz);

    g_fw.vfo[vfo_idx].freq_hz = freq_hz;
    g_fw.vfo[vfo_idx].current_band = band;
    g_fw.vfo[vfo_idx].rx_locked = !can_tx;

    if (custom_name != NULL) {
        strncpy(g_fw.vfo[vfo_idx].name, custom_name, 7);
        g_fw.vfo[vfo_idx].name[7] = '\0';
    }

    Factory_SyncVFOFromOS(vfo_idx, freq_hz, g_fw.vfo[vfo_idx].channel_num, g_fw.vfo[vfo_idx].name);

    if (vfo_idx == g_fw.active_vfo) {
        Chip_BK4819_UnlockAndTune(freq_hz, band == BAND_AIR, can_tx);
        BK4819_ApplyFactoryCalibration(freq_hz);
        BK4819_SetBandwidth(g_fw.opt.wide_bw);
        BK4819_SetSquelchLevel(g_fw.opt.squelch_level);
    }
}

// V/M Hold 3.0s -> Cycle 5 Bands: VHF -> HAM -> UHF -> AIR -> MAR
void FW_CycleActiveBand(void) {
    if (g_fw.is_transmitting) return;
    RadioBand_t current = g_fw.vfo[g_fw.active_vfo].current_band;
    RadioBand_t next = (RadioBand_t)((current + 1) % BAND_TOTAL_COUNT);

    g_fw.screen_mode = UI_MODE_DUAL_WATCH;
    const BandSpec_t* spec = &g_band_table[next];
    FW_SetVFOFrequency(g_fw.active_vfo, spec->default_hz, spec->default_name);
}

// PTT Transmit Control with Dual-Layer RX-LOCK Enforcement
void FW_ProcessPTT(bool ptt_pressed) {
    VFO_State_t* active = &g_fw.vfo[g_fw.active_vfo];

    if (active->rx_locked || !IsFreqAllowedToTX(active->freq_hz) ||
        active->current_band == BAND_AIR || active->current_band == BAND_MAR) {
        if (g_fw.is_transmitting) {
            g_fw.is_transmitting = false;
            BK4819_EnableTX(false);
        }
        uint16_t reg30 = BK4819_ReadReg(BK4819_REG_30_ENABLE);
        BK4819_WriteReg(BK4819_REG_30_ENABLE, reg30 & ~(1 << 10));
        return;
    }

    if (ptt_pressed) {
        if (!g_fw.is_transmitting) {
            g_fw.is_transmitting = true;
            BK4819_ApplyFactoryCalibration(active->freq_hz);
            BK4819_SetTxPower(g_fw.opt.tx_power);
            BK4819_EnableTX(true);
        }
    } else {
        if (g_fw.is_transmitting) {
            if (g_fw.opt.roger_beep) {
                BK4819_PlayRogerBeep();
            }
            g_fw.is_transmitting = false;
            BK4819_EnableTX(false);
        }
    }
}

// =========================================================================
// 5. Tactical Signal Radar Task
// =========================================================================
static void Radar_UpdateTask(void) {
    uint32_t now = System_GetTickMs();
    if ((now - g_fw.radar_last_ms) < 40) return;
    g_fw.radar_last_ms = now;

    g_fw.radar_sweep_angle = (g_fw.radar_sweep_angle + 6) % 360;

    uint16_t raw_rssi = Chip_BK4819_GetRealRSSI();
    int16_t current_dbm = -120 + (int16_t)((raw_rssi > 160 ? 160 : raw_rssi) / 2);

    if (current_dbm >= g_fw.radar_peak_dbm) {
        g_fw.radar_peak_dbm = current_dbm;
        g_fw.radar_peak_bearing = g_fw.radar_sweep_angle;
    }

    int16_t strength = current_dbm + 120;
    if (strength < 0) strength = 0;
    if (strength > 80) strength = 80;
    g_fw.radar_target_radius = (uint8_t)(35 - ((strength * 30) / 80));
}

// =========================================================================
// 6. UI Screen Renderers (Dual-Watch, Night Vision [NV], Radar, SysInfo)
// =========================================================================
static const char* GetBandLabel(RadioBand_t b) {
    switch (b) {
        case BAND_VHF: return "VHF";
        case BAND_HAM: return "HAM";
        case BAND_UHF: return "UHF";
        default:       return "VHF";
    }
}

static void DrawTopStatusBar(uint8_t batt_pct, uint16_t rssi) {
    LCD_DrawText(4, 2, "S 1 3 5 7 9", ThemeColor(C_WHITE), C_BLACK, 1);
    uint8_t active_bars = (rssi > 100) ? 10 : (rssi / 10);
    for (uint8_t i = 0; i < 10; i++) {
        uint16_t c = (i < 7) ? C_GREEN : (i < 9 ? C_AMBER : C_RED);
        LCD_FillRect(4 + (i * 7), 11, 5, 4, (i < active_bars) ? ThemeColor(c) : ThemeColor(C_DARK));
    }

    // Display [NV] badge when Night Vision mode is enabled
    if (g_fw.night_vision_green) {
        DrawBadge(82, 3, "NV", C_BLACK, C_PHOS_G, true);
    }

    // 5-Segment Battery Icon (Top Right)
    LCD_DrawRect(102, 3, 20, 10, ThemeColor(C_WHITE));
    LCD_FillRect(122, 6, 2, 4, ThemeColor(C_WHITE));
    uint8_t bars = (batt_pct + 19) / 20;
    for (uint8_t b = 0; b < bars && b < 5; b++) {
        LCD_FillRect(104 + (b * 3), 5, 2, 6, ThemeColor(C_GREEN));
    }
}

static void DrawVFOBadges(uint8_t vfo_idx, uint8_t y_pos) {
    RadioBand_t b = g_fw.vfo[vfo_idx].current_band;
    const char* mod_str = (b == BAND_AIR) ? "AM" : "FM";
    const char* bw_str  = g_fw.opt.wide_bw ? "W" : "N";
    const char* pwr_str = (g_fw.opt.tx_power == 2) ? "H" : ((g_fw.opt.tx_power == 1) ? "M" : "L");

    if (vfo_idx == 0) {
        DrawBadge(4,  y_pos, g_fw.opt.is_memory_mode ? "CH-A" : "VFO", C_WHITE, C_GRAY, false);
        DrawBadge(34, y_pos, mod_str, C_WHITE, C_GRAY, false);
        DrawBadge(52, y_pos, bw_str,  C_WHITE, C_GRAY, false);
        DrawBadge(66, y_pos, pwr_str, C_WHITE, C_GRAY, false);
    } else {
        DrawBadge(4,  y_pos, "VFO",   C_WHITE, C_GRAY, false);
        DrawBadge(28, y_pos, mod_str, C_WHITE, C_GRAY, false);
        DrawBadge(46, y_pos, bw_str,  C_WHITE, C_GRAY, false);
        DrawBadge(60, y_pos, pwr_str, C_WHITE, C_GRAY, false);
    }

    uint8_t band_x = (vfo_idx == 0) ? 82 : 76;
    if (b == BAND_AIR) {
        LCD_DrawRect(band_x, y_pos, 14, 10, ThemeColor(C_CYAN));
        DrawIcon8x8(band_x + 3, y_pos + 1, BITMAP_AIRPLANE_8X8, C_CYAN);
    } else if (b == BAND_MAR) {
        LCD_DrawRect(band_x, y_pos, 14, 10, ThemeColor(C_CYAN));
        DrawIcon8x8(band_x + 3, y_pos + 1, BITMAP_BOAT_8X8, C_CYAN);
    } else {
        DrawBadge(band_x, y_pos, GetBandLabel(b), C_CYAN, C_GRAY, false);
    }

    uint8_t lock_x = (vfo_idx == 0) ? 104 : 102;
    if (g_fw.vfo[vfo_idx].rx_locked) {
        DrawBadge(lock_x, y_pos, "RXL", C_WHITE, C_RED, true);
    } else {
        DrawBadge(lock_x, y_pos, (vfo_idx == 0) ? "SQL" : (g_fw.opt.dual_watch ? "DW" : "D0"), C_WHITE, C_GRAY, false);
    }
}

static void Render_DualWatchScreen(void) {
    char buf[24];
    uint16_t rssi = Chip_BK4819_GetRealRSSI();

    // Sync real frequency from BK4819 silicon registers to active VFO
    uint32_t chip_hz = Chip_BK4819_ReadCurrentFreqHz();
    if (chip_hz >= 108000000 && chip_hz <= 480000000) {
        g_fw.vfo[g_fw.active_vfo].freq_hz = chip_hz;
        g_fw.vfo[g_fw.active_vfo].current_band = DetectBandFromFreq(chip_hz);
        g_fw.vfo[g_fw.active_vfo].rx_locked = !IsFreqAllowedToTX(chip_hz);
    }

    LCD_FillRect(0, 0, LCD_W, LCD_H, C_BLACK);
    DrawTopStatusBar(System_GetBattPercent(), rssi);

    // --- VFO [A] ---
    uint32_t fA = g_fw.vfo[0].freq_hz;
    LCD_DrawText(4, 19, "[A]", ThemeColor(g_fw.active_vfo == 0 ? C_GREEN : C_WHITE), C_BLACK, 1);
    snprintf(buf, sizeof(buf), "%03u", g_fw.vfo[0].channel_num);
    LCD_DrawText(4, 28, buf, ThemeColor(C_CYAN), C_BLACK, 1);

    snprintf(buf, sizeof(buf), "%03lu.%03lu", fA / 1000000, (fA % 1000000) / 1000);
    LCD_DrawText(26, 20, buf, ThemeColor(C_WHITE), C_BLACK, 2);
    LCD_DrawText(94, 24, g_fw.vfo[0].name, ThemeColor(C_WHITE), C_BLACK, 1);
    DrawVFOBadges(0, 40);

    // --- Center RX / Audio Waveform / TX / RX-LK Bar ---
    LCD_DrawLine(0, 54, 128, 54, ThemeColor(C_DARK));
    DrawBadge(4, 62, "RX", C_WHITE, !g_fw.is_transmitting ? C_GREEN : C_DARK, !g_fw.is_transmitting);

    memmove(&g_fw.wave_samples[0], &g_fw.wave_samples[1], 31);
    g_fw.wave_samples[31] = Chip_BK4819_GetRealAudioWave();
    LCD_DrawLine(26, 67, 90, 67, ThemeColor(C_DARK));
    for (uint8_t x = 0; x < 32; x++) {
        uint8_t amp = g_fw.wave_samples[x];
        LCD_DrawLine(27 + (x * 2), 67 - amp, 27 + (x * 2), 67 + amp, ThemeColor(C_GREEN));
    }

    if (g_fw.vfo[g_fw.active_vfo].rx_locked) {
        DrawBadge(94, 62, "RX-LK", C_WHITE, C_RED, true);
    } else {
        const char* pwr_label = (g_fw.opt.tx_power == 2) ? "HIGH" : ((g_fw.opt.tx_power == 1) ? "MID" : "LOW");
        DrawBadge(96, 56, "TX", C_WHITE, g_fw.is_transmitting ? C_RED : C_DARK, g_fw.is_transmitting);
        snprintf(buf, sizeof(buf), "-%udBm", 120 - (rssi % 80));
        LCD_DrawText(92, 67, buf, ThemeColor(C_WHITE), C_BLACK, 1);
        LCD_DrawText(96, 75, pwr_label, ThemeColor(C_AMBER), C_BLACK, 1);
    }
    LCD_DrawLine(0, 84, 128, 84, ThemeColor(C_DARK));

    // --- VFO [B] ---
    uint32_t fB = g_fw.vfo[1].freq_hz;
    LCD_DrawText(4, 88, "[B]", ThemeColor(g_fw.active_vfo == 1 ? C_GREEN : C_WHITE), C_BLACK, 1);
    snprintf(buf, sizeof(buf), "%03u", g_fw.vfo[1].channel_num);
    LCD_DrawText(4, 97, buf, ThemeColor(C_CYAN), C_BLACK, 1);

    snprintf(buf, sizeof(buf), "%03lu.%03lu", fB / 1000000, (fB % 1000000) / 1000);
    LCD_DrawText(26, 89, buf, ThemeColor(C_WHITE), C_BLACK, 2);
    LCD_DrawText(94, 93, g_fw.vfo[1].name, ThemeColor(C_WHITE), C_BLACK, 1);
    DrawVFOBadges(1, 110);
}

static void Render_TacticalRadarScreen(void) {
    char buf[24];
    LCD_FillRect(0, 0, LCD_W, LCD_H, C_BLACK);
    LCD_DrawText(10, 4, "TACTICAL SIG RADAR", ThemeColor(C_AMBER), C_BLACK, 1);

    uint8_t cx = 64, cy = 58;
    LCD_DrawCircle(cx, cy, 38, ThemeColor(C_GREEN));
    LCD_DrawCircle(cx, cy, 24, ThemeColor(C_DARK));
    LCD_DrawCircle(cx, cy, 12, ThemeColor(C_DARK));
    LCD_DrawLine(cx - 40, cy, cx + 40, cy, ThemeColor(C_GREEN));
    LCD_DrawLine(cx, cy - 40, cx, cy + 40, ThemeColor(C_GREEN));

    int8_t dx = (g_fw.radar_sweep_angle < 180) ? 24 : -24;
    int8_t dy = (g_fw.radar_sweep_angle % 180 < 90) ? -24 : 24;
    LCD_DrawLine(cx, cy, (uint8_t)(cx + dx), (uint8_t)(cy + dy), ThemeColor(C_PHOS_G));
    uint8_t blip_offset = (g_fw.radar_target_radius > 26) ? 26 : g_fw.radar_target_radius;
    LCD_FillRect((uint8_t)(cx + blip_offset), (uint8_t)(cy - blip_offset), 5, 5, ThemeColor(C_WHITE));

    snprintf(buf, sizeof(buf), "BRG:%03u", g_fw.radar_peak_bearing);
    LCD_DrawText(6, 102, buf, ThemeColor(C_WHITE), C_BLACK, 1);
    snprintf(buf, sizeof(buf), "PK:%ddBm", g_fw.radar_peak_dbm);
    LCD_DrawText(68, 102, buf, ThemeColor(C_AMBER), C_BLACK, 1);
    LCD_DrawText(6, 114, "8(HOLD)/EXIT: BACK", ThemeColor(C_CYAN), C_BLACK, 1);
}

static void Render_SysInfoScreen(void) {
    char buf[28];
    LCD_FillRect(0, 0, LCD_W, LCD_H, C_BLACK);

    LCD_FillRect(2, 2, 124, 15, ThemeColor(C_BLUE_BG));
    LCD_DrawText(32, 6, "SYSTEM INFO", ThemeColor(C_WHITE), ThemeColor(C_BLUE_BG), 1);

    LCD_DrawText(4, 22, "MODEL  : UV-5R MINI", ThemeColor(C_WHITE), C_BLACK, 1);
    LCD_DrawText(4, 33, "HW/VER : V0.04 / V0.05", ThemeColor(C_WHITE), C_BLACK, 1);
    LCD_DrawText(4, 44, "RF/LCD : BK4819 128x128", ThemeColor(C_WHITE), C_BLACK, 1);
    LCD_DrawText(4, 55, "DEV    : nalin.k", ThemeColor(C_WHITE), C_BLACK, 1);
    LCD_DrawText(4, 66, "VERSION: 1.0.27.2(thai)", ThemeColor(C_WHITE), C_BLACK, 1);
    LCD_DrawText(4, 77, "BUILD  : 1.0.27.2-n.k", ThemeColor(C_WHITE), C_BLACK, 1);

    uint16_t mv = System_GetBattVoltageMV();
    snprintf(buf, sizeof(buf), "BAT/CH : %u.%02uV %u%% | 93CH", mv / 1000, (mv % 1000) / 10, System_GetBattPercent());
    LCD_DrawText(4, 88, buf, ThemeColor(C_WHITE), C_BLACK, 1);
    LCD_DrawText(4, 99, "RXLOCK : AIR/MAR", ThemeColor(C_AMBER), C_BLACK, 1);

    LCD_DrawLine(0, 110, 128, 110, ThemeColor(C_DARK));
    LCD_DrawText(4, 114, "EXIT: BACK", ThemeColor(C_CYAN), C_BLACK, 1);
}

// =========================================================================
// 7. Embedded Entry Points for Open-UV5R-Mini Core Integration
// =========================================================================
#define HOLD_3_SEC_MS    3000
#define HOLD_RADAR_MS    1200

static uint8_t  g_last_key = KEY_NONE;
static uint32_t g_key_start_ms = 0;
static bool     g_key_long_done = false;

// 1. Call once at power-on inside main() of Open-UV5R-Mini
void Firmware_Embedded_Init(bool key8_held_at_boot) {
    System_FeedWatchdog();
    Factory_SetTxBandLimits(136000000, 174000000, 400000000, 480000000);
    Factory_SetRxBandLimits(108000000, 480000000);

    FW_SetVFOFrequency(0, 162300000, "PANFA"); // VFO A: VHF 136-174 MHz
    FW_SetVFOFrequency(1, 416975000, "VIP.R"); // VFO B: UHF 400-480 MHz
    g_fw.screen_mode = key8_held_at_boot ? UI_MODE_SYS_INFO : UI_MODE_DUAL_WATCH;
}

// 2. Call inside Open-UV5R-Mini Keypad & Radio Task Loop
bool Firmware_Embedded_KeyHook(uint8_t current_key, bool ptt_pressed) {
    uint32_t now = System_GetTickMs();
    System_FeedWatchdog();

    FW_ProcessPTT(ptt_pressed);

    if (g_fw.screen_mode == UI_MODE_TACTICAL_RADAR) {
        Radar_UpdateTask();
    }

    if (current_key != KEY_NONE) {
        if (current_key != g_last_key) {
            g_last_key = current_key;
            g_key_start_ms = now;
            g_key_long_done = false;
        } else if (!g_key_long_done) {
            uint32_t held = now - g_key_start_ms;

            // V/M Hold 3.0s -> Cycle 5 Bands (VHF -> HAM -> UHF -> AIR -> MAR)
            if (current_key == KEY_VM && held >= HOLD_3_SEC_MS) {
                g_key_long_done = true;
                FW_CycleActiveBand();
                return true;
            }

            // MENU Hold 3.0s -> Toggle Night Vision ([NV])
            if (current_key == KEY_MENU && held >= HOLD_3_SEC_MS) {
                g_key_long_done = true;
                g_fw.night_vision_green = !g_fw.night_vision_green;
                if (g_fw.screen_mode == UI_MODE_FACTORY_DEFAULT) {
                    g_fw.screen_mode = UI_MODE_DUAL_WATCH;
                }
                return true;
            }

            // Key 8 Hold 1.2s -> Toggle Tactical Signal Radar
            if (current_key == KEY_8 && held >= HOLD_RADAR_MS) {
                g_key_long_done = true;
                g_fw.screen_mode = (g_fw.screen_mode == UI_MODE_TACTICAL_RADAR)
                                   ? UI_MODE_DUAL_WATCH : UI_MODE_TACTICAL_RADAR;
                return true;
            }
        }

        if (current_key == KEY_VM || current_key == KEY_MENU) {
            return true;
        }
    } else if (g_last_key != KEY_NONE) {
        uint8_t released = g_last_key;
        bool was_long = g_key_long_done;
        g_last_key = KEY_NONE;
        g_key_long_done = false;

        if (was_long) return true;

        if (released == KEY_EXIT && g_fw.screen_mode != UI_MODE_DUAL_WATCH) {
            g_fw.screen_mode = UI_MODE_DUAL_WATCH;
            return true;
        }

        if (released == KEY_STAR && g_fw.screen_mode == UI_MODE_TACTICAL_RADAR) {
            g_fw.radar_peak_dbm = -120;
            g_fw.radar_target_radius = 35;
            return true;
        }

        if (released == KEY_MENU) {
            g_fw.screen_mode = UI_MODE_FACTORY_DEFAULT;
            return false; // Enter factory main menu normally
        }

        if (released == KEY_VM) {
            g_fw.opt.is_memory_mode = !g_fw.opt.is_memory_mode;
            return false; // Toggle VFO/MR via factory OS
        }

        if (released == KEY_AB) {
            g_fw.active_vfo ^= 1;
            FW_SetVFOFrequency(g_fw.active_vfo, g_fw.vfo[g_fw.active_vfo].freq_hz, NULL);
            return false; // Sync VFO A/B switch with factory OS
        }

        return false; // Digits 0-9, UP, DOWN, and all other keys pass through 100% to factory OS
    }

    return false;
}

// 3. Call inside Open-UV5R-Mini Display Render Loop
bool Firmware_Embedded_RenderHook(void) {
    switch (g_fw.screen_mode) {
        case UI_MODE_DUAL_WATCH:     Render_DualWatchScreen();     return true;
        case UI_MODE_TACTICAL_RADAR: Render_TacticalRadarScreen(); return true;
        case UI_MODE_SYS_INFO:       Render_SysInfoScreen();       return true;
        case UI_MODE_FACTORY_DEFAULT:
        default:
            return false;
    }
}

// 4. Launch External SPI Flash Applications from Factory Menu
void Firmware_OpenExternalApps(void) {
    if (ExtFlash_HasInstalledApps()) {
        g_fw.screen_mode = UI_MODE_FACTORY_DEFAULT;
        ExtFlash_LaunchAppManager();
    }
}

// EOF
