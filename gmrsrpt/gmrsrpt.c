/* Open-UV5R-Mini: GMRS repeater scanner.
 *
 * Scans channels 1-14 on their simplex frequencies, channels 15-22 on the
 * 462 MHz repeater outputs, and the matching 467 MHz repeater inputs.
 * Receive-only with USER_APP_RX. MENU holds the scan, UP/DOWN step it.
 * * toggles green night mode.
 */
#include <stdbool.h>
#include <stdint.h>

#include "app/userapp.h"

#define APP_VERSION "1.47"
#define APP_NEEDS "SYS_FEATURE_INPUT"
#define NUM_GMRS_SLOTS 30
#define GMRS_RPT_OFFSET_HZ 5000000UL
#define SCAN_DWELL_TICKS 80
#define LOCK_HANG_TICKS 250
#define METER_BARS 16
#define RSSI_LOW_RAW 40
#define RSSI_HIGH_RAW 160
#define SPECTRUM_BAR_FILL 1
#define BRIGHTNESS_MIN_PCT 28

#ifndef RGB565
#define RGB565(r, g, b) ((uint16_t)(((((uint16_t)(r)) & 0xF8u) << 8) | \
	((((uint16_t)(g)) & 0xFCu) << 3) | ((((uint16_t)(b)) & 0xF8u) >> 3)))
#endif

#define COLOR_LIGHT_GREEN RGB565(120, 255, 140)
#define COLOR_NIGHT_GREEN RGB565(0, 230, 60)
#define COLOR_NIGHT_DIM RGB565(0, 120, 30)
#define COLOR_STANDBY RGB565(64, 64, 64)
#define COLOR_CLEAR_BG RGB565(0, 0, 0)

enum {
	MODE_SIMPLEX = 0,
	MODE_DUPLEX,
	MODE_RPT_IN
};

typedef struct {
	uint8_t gmrs_ch;
	uint8_t mode;
	uint32_t scan_hz;
	uint32_t rx_hz;
	uint32_t tx_hz;
	const char *mode_tag;
} gmrs_slot_t;

static const gmrs_slot_t kSlots[NUM_GMRS_SLOTS] = {
	{ 1, MODE_SIMPLEX, 462562500UL, 462562500UL, 462562500UL, "SMPLX" },
	{ 2, MODE_SIMPLEX, 462587500UL, 462587500UL, 462587500UL, "SMPLX" },
	{ 3, MODE_SIMPLEX, 462612500UL, 462612500UL, 462612500UL, "SMPLX" },
	{ 4, MODE_SIMPLEX, 462637500UL, 462637500UL, 462637500UL, "SMPLX" },
	{ 5, MODE_SIMPLEX, 462662500UL, 462662500UL, 462662500UL, "SMPLX" },
	{ 6, MODE_SIMPLEX, 462687500UL, 462687500UL, 462687500UL, "SMPLX" },
	{ 7, MODE_SIMPLEX, 462712500UL, 462712500UL, 462712500UL, "SMPLX" },
	{ 8, MODE_SIMPLEX, 467562500UL, 467562500UL, 467562500UL, "SMPLX" },
	{ 9, MODE_SIMPLEX, 467587500UL, 467587500UL, 467587500UL, "SMPLX" },
	{ 10, MODE_SIMPLEX, 467612500UL, 467612500UL, 467612500UL, "SMPLX" },
	{ 11, MODE_SIMPLEX, 467637500UL, 467637500UL, 467637500UL, "SMPLX" },
	{ 12, MODE_SIMPLEX, 467662500UL, 467662500UL, 467662500UL, "SMPLX" },
	{ 13, MODE_SIMPLEX, 467687500UL, 467687500UL, 467687500UL, "SMPLX" },
	{ 14, MODE_SIMPLEX, 467712500UL, 467712500UL, 467712500UL, "SMPLX" },
	{ 15, MODE_DUPLEX, 462550000UL, 462550000UL, 462550000UL + GMRS_RPT_OFFSET_HZ, "DUPLEX" },
	{ 16, MODE_DUPLEX, 462575000UL, 462575000UL, 462575000UL + GMRS_RPT_OFFSET_HZ, "DUPLEX" },
	{ 17, MODE_DUPLEX, 462600000UL, 462600000UL, 462600000UL + GMRS_RPT_OFFSET_HZ, "DUPLEX" },
	{ 18, MODE_DUPLEX, 462625000UL, 462625000UL, 462625000UL + GMRS_RPT_OFFSET_HZ, "DUPLEX" },
	{ 19, MODE_DUPLEX, 462650000UL, 462650000UL, 462650000UL + GMRS_RPT_OFFSET_HZ, "DUPLEX" },
	{ 20, MODE_DUPLEX, 462675000UL, 462675000UL, 462675000UL + GMRS_RPT_OFFSET_HZ, "DUPLEX" },
	{ 21, MODE_DUPLEX, 462700000UL, 462700000UL, 462700000UL + GMRS_RPT_OFFSET_HZ, "DUPLEX" },
	{ 22, MODE_DUPLEX, 462725000UL, 462725000UL, 462725000UL + GMRS_RPT_OFFSET_HZ, "DUPLEX" },
	{ 15, MODE_RPT_IN, 467550000UL, 462550000UL, 467550000UL, "IN:467" },
	{ 16, MODE_RPT_IN, 467575000UL, 462575000UL, 467575000UL, "IN:467" },
	{ 17, MODE_RPT_IN, 467600000UL, 462600000UL, 467600000UL, "IN:467" },
	{ 18, MODE_RPT_IN, 467625000UL, 462625000UL, 467625000UL, "IN:467" },
	{ 19, MODE_RPT_IN, 467650000UL, 462650000UL, 467650000UL, "IN:467" },
	{ 20, MODE_RPT_IN, 467675000UL, 462675000UL, 467675000UL, "IN:467" },
	{ 21, MODE_RPT_IN, 467700000UL, 462700000UL, 467700000UL, "IN:467" },
	{ 22, MODE_RPT_IN, 467725000UL, 462725000UL, 467725000UL, "IN:467" }
};

enum {
	ST_SCAN = 0,
	ST_LOCKED,
	ST_HOLD
};

static uint8_t s_state;
static uint8_t s_idx;
static uint16_t s_ticks;
static uint16_t s_hang_ticks;
static bool s_redraw;
static bool s_night_mode;
static const LightFeature_t *s_light;
static const InputFeature_t *s_input;
static bool s_key5_down;
static bool s_key5_toggled;
static uint32_t s_key5_down_ms;
static int s_last_pos;
static uint16_t s_last_color;

static void night_set(bool active)
{
	if (s_night_mode == active)
		return;
	s_night_mode = active;
	if (s_light && s_light->level)
		s_light->level(LIGHT_SCREEN, active ? 80u : 15u);
	s_last_pos = -1;
	s_last_color = 0;
	s_redraw = true;
}

static void night_toggle(void)
{
	night_set(!s_night_mode);
}

static char *append_mhz(char *p, uint32_t hz)
{
	uint32_t mhz = hz / 1000000UL;
	uint32_t frac = (hz % 1000000UL) / 100UL;

	p = PutInt(p, (int)mhz);
	p = Put(p, ".");
	if (frac < 1000U)
		p = Put(p, "0");
	if (frac < 100U)
		p = Put(p, "0");
	if (frac < 10U)
		p = Put(p, "0");
	return PutInt(p, (int)frac);
}

static int str_len(const char *s)
{
	int n = 0;
	while (s[n] != '\0')
		n++;
	return n;
}

static void print_centered(int row, const char *text, uint16_t color)
{
	static const char kBlank[] = " ";
	const int cols = 24;
	char line[32];
	int len = str_len(text);
	int pad = (cols - len) / 2;
	int i = 0;

	if (pad < 0)
		pad = 0;
	if (len > cols)
		len = cols;
	for (i = 0; i < pad && i < 30; i++)
		line[i] = ' ';
	for (int j = 0; j < len && i < 30; j++, i++)
		line[i] = text[j];
	line[i] = '\0';
	Print(row, kBlank, COLOR_CLEAR_BG);
	Print(row, line, color);
}

static void clear_rows(void)
{
	static const char kBlank[] = " ";
	Print(1, kBlank, COLOR_CLEAR_BG);
	Print(4, kBlank, COLOR_CLEAR_BG);
	Print(5, kBlank, COLOR_CLEAR_BG);
	Print(6, kBlank, COLOR_CLEAR_BG);
	Print(7, kBlank, COLOR_CLEAR_BG);
	Print(8, kBlank, COLOR_CLEAR_BG);
	Print(9, kBlank, COLOR_CLEAR_BG);
}

static void tune_freq(uint32_t freq_hz)
{
	(void)APP_TuneFreq(freq_hz / 10UL);
}

static int read_rssi_raw(void)
{
	return (int)RADIO_Rssi();
}

static int rssi_to_strength_pct(int rssi, bool rx_open)
{
	int pct = 0;

	if (rssi < 0) {
		if (rssi <= -100)
			pct = 0;
		else if (rssi >= -30)
			pct = 100;
		else
			pct = ((rssi + 100) * 100) / 70;
	} else {
		if (rssi <= RSSI_LOW_RAW)
			pct = 0;
		else if (rssi >= RSSI_HIGH_RAW)
			pct = 100;
		else
			pct = ((rssi - RSSI_LOW_RAW) * 100) / (RSSI_HIGH_RAW - RSSI_LOW_RAW);
	}
	if (!rx_open && pct > 25)
		pct = 25;
	return pct;
}

static uint8_t lerp_u8(uint8_t a, uint8_t b, int num, int den)
{
	int diff = (int)b - (int)a;
	return (uint8_t)((int)a + (diff * num) / den);
}

static uint8_t scale_channel(uint8_t ch, int brightness_pct)
{
	int v = ((int)ch * brightness_pct) / 100;
	if (v < 0)
		v = 0;
	if (v > 255)
		v = 255;
	return (uint8_t)v;
}

static uint16_t spectrum_color_bright(int pct, int brightness_pct)
{
	if (s_night_mode) {
		uint8_t g = scale_channel(240, brightness_pct);
		return RGB565(0, g, 35);
	}

	static const uint8_t stops[][3] = {
		{ 195, 35, 45 },
		{ 230, 65, 55 },
		{ 245, 115, 55 },
		{ 250, 175, 55 },
		{ 245, 225, 65 },
		{ 115, 215, 65 },
		{ 20, 175, 65 }
	};
	const int seg_count = (int)(sizeof(stops) / sizeof(stops[0])) - 1;
	int scaled, seg, rem;
	uint8_t r, g, b;

	if (pct < 0)
		pct = 0;
	if (pct > 100)
		pct = 100;
	if (brightness_pct < BRIGHTNESS_MIN_PCT)
		brightness_pct = BRIGHTNESS_MIN_PCT;
	if (brightness_pct > 100)
		brightness_pct = 100;
	if (pct == 100) {
		r = stops[seg_count][0];
		g = stops[seg_count][1];
		b = stops[seg_count][2];
	} else {
		scaled = pct * seg_count;
		seg = scaled / 100;
		rem = scaled % 100;
		r = lerp_u8(stops[seg][0], stops[seg + 1][0], rem, 100);
		g = lerp_u8(stops[seg][1], stops[seg + 1][1], rem, 100);
		b = lerp_u8(stops[seg][2], stops[seg + 1][2], rem, 100);
	}
	return RGB565(
		scale_channel(r, brightness_pct),
		scale_channel(g, brightness_pct),
		scale_channel(b, brightness_pct)
	);
}

static void draw_spectrum_meter(int pct, bool rx_open, bool force)
{
	char b[32];
	char *p;
	int i;
	int pos = (pct * (METER_BARS - 1) + 50) / 100;
	int brightness = rx_open
		? (BRIGHTNESS_MIN_PCT + (pct * (100 - BRIGHTNESS_MIN_PCT)) / 100)
		: BRIGHTNESS_MIN_PCT;
	uint16_t color = spectrum_color_bright(pct, brightness);

	if (pos < 0)
		pos = 0;
	if (pos >= METER_BARS)
		pos = METER_BARS - 1;
	if (!force && pos == s_last_pos && color == s_last_color)
		return;
	s_last_pos = pos;
	s_last_color = color;
	p = Put(b, "|");
	for (i = 0; i < METER_BARS; i++) {
		if (i > 0 && (i % 4) == 0)
			p = Put(p, "|");
#if SPECTRUM_BAR_FILL
		p = Put(p, (i <= pos) ? "#" : ".");
#else
		p = Put(p, (i == pos) ? "^" : "=");
#endif
	}
	Put(p, "|");
	print_centered(8, b, color);
	Print(7, " ", COLOR_CLEAR_BG);
}

static bool is_rx_active(void)
{
	return RADIO_Carrier();
}

static void step_to(uint8_t idx)
{
	s_idx = (uint8_t)(idx % NUM_GMRS_SLOTS);
	s_ticks = 0;
	s_hang_ticks = 0;
	s_last_pos = -1;
	s_last_color = 0;
	tune_freq(kSlots[s_idx].scan_hz);
	s_redraw = true;
}

static void enter(void)
{
	const uint16_t input_size = (uint16_t)(offsetof(InputFeature_t, release) + sizeof(s_input->release));
	const uint16_t light_size = (uint16_t)(offsetof(LightFeature_t, level) + sizeof(s_light->level));

	s_state = ST_SCAN;
	s_night_mode = false;
	s_light = (const LightFeature_t *)SYS_Feature(SYS_FEATURE_LIGHT, LIGHT_FEATURE_REV);
	if (s_light && (s_light->size < light_size || !s_light->level))
		s_light = 0;
	if (s_light)
		s_light->level(LIGHT_SCREEN, 15u);
	s_key5_down = false;
	s_key5_toggled = false;
	s_key5_down_ms = 0;
	s_input = (const InputFeature_t *)SYS_Feature(SYS_FEATURE_INPUT, INPUT_FEATURE_REV);
	if (s_input && (s_input->size < input_size || !s_input->claim(INPUT_BIT(KEY_5))))
		s_input = 0;
	s_hang_ticks = 0;
	s_last_pos = -1;
	s_last_color = 0;
	step_to(0);
}

static void leave(void)
{
}

static AppsResult_t key(KEY_Code_t k)
{
	if (k == KEY_ACT_EXIT) {
		if (s_state == ST_HOLD || s_state == ST_LOCKED) {
			s_state = ST_SCAN;
			step_to((uint8_t)(s_idx + 1));
			return APPS_STAY;
		}
		return APPS_EXIT;
	}
	if (k == KEY_ACT_MENU) {
		if (s_state == ST_SCAN || s_state == ST_LOCKED) {
			s_state = ST_HOLD;
			s_hang_ticks = 0;
			s_redraw = true;
		} else {
			s_state = ST_SCAN;
			step_to((uint8_t)(s_idx + 1));
		}
	} else if (k == KEY_ACT_UP) {
		s_state = ST_SCAN;
		step_to((uint8_t)(s_idx + 1));
	} else if (k == KEY_ACT_DOWN) {
		s_state = ST_SCAN;
		step_to((uint8_t)((s_idx + (NUM_GMRS_SLOTS - 1)) % NUM_GMRS_SLOTS));
	} else if (k == KEY_STAR) {
		night_toggle();
	}
	return APPS_STAY;
}

static void key5_tick(void)
{
	InputEdge_t edges[4];
	uint8_t n = s_input->edges(edges, (uint8_t)(sizeof(edges) / sizeof(edges[0])));

	for (uint8_t i = 0; i < n; i++) {
		if (edges[i].contact != KEY_5)
			continue;
		if (edges[i].down) {
			s_key5_down = true;
			s_key5_toggled = false;
			s_key5_down_ms = edges[i].ms;
		} else {
			s_key5_down = false;
			s_key5_toggled = false;
		}
	}
	if (s_key5_down && !s_key5_toggled &&
	    (uint32_t)(gAppsUptimeMs - s_key5_down_ms) >= 3000u) {
		night_toggle();
		s_key5_toggled = true;
	}
}

static AppsResult_t tick(bool full)
{
	char b[48];
	char *p;
	bool rx_open = is_rx_active();
	int rssi = read_rssi_raw();
	int pct = rssi_to_strength_pct(rssi, rx_open);

	if (s_input)
		key5_tick();

	switch (s_state) {
	case ST_SCAN:
		if (rx_open) {
			s_state = ST_LOCKED;
			s_ticks = 0;
			s_hang_ticks = LOCK_HANG_TICKS;
			s_redraw = true;
		} else if (++s_ticks >= SCAN_DWELL_TICKS) {
			step_to((uint8_t)(s_idx + 1));
		}
		break;
	case ST_LOCKED:
		if (rx_open)
			s_hang_ticks = LOCK_HANG_TICKS;
		else if (s_hang_ticks > 0)
			s_hang_ticks--;
		else {
			s_state = ST_SCAN;
			step_to((uint8_t)(s_idx + 1));
		}
		break;
	case ST_HOLD:
		break;
	}

	if (full) {
		Clear("GMRS RPT", s_night_mode ? "NV ON" : "NV OFF");
		clear_rows();
		s_redraw = true;
	}
	if (s_redraw) {
		const gmrs_slot_t *slot = &kSlots[s_idx];
		uint16_t col_header = s_night_mode ? COLOR_NIGHT_GREEN : COLOR_LIGHT_GREEN;
		uint16_t col_big = s_night_mode ? COLOR_NIGHT_GREEN : COLOR_ACCENT;
		uint16_t col_text = s_night_mode ? COLOR_NIGHT_DIM : COLOR_TEXT;
		s_redraw = false;
		clear_rows();

		p = Put(b, (s_state == ST_SCAN) ? "SCAN " :
			(s_state == ST_LOCKED) ? "LOCK " : "HOLD ");
		p = Put(p, "CH");
		p = PutInt(p, slot->gmrs_ch);
		p = Put(p, " ");
		p = Put(p, slot->mode_tag);
		if (s_night_mode)
			Put(p, " NV");
		print_centered(1, b, col_header);

		append_mhz(b, slot->scan_hz);
		PrintBig(36, b, col_big);
		print_centered(4, s_night_mode ? "NIGHT VISION ACTIVE" : "NIGHT VISION STANDBY",
			s_night_mode ? COLOR_NIGHT_GREEN : COLOR_STANDBY);

		p = Put(b, "RX:");
		append_mhz(p, slot->rx_hz);
		print_centered(5, b, col_text);

		p = Put(b, "TX:");
		append_mhz(p, slot->tx_hz);
		print_centered(6, b, col_text);

		draw_spectrum_meter(pct, rx_open, true);

		if (s_state == ST_LOCKED || s_state == ST_HOLD)
			print_centered(9, "UP/DN SKIP EX RESUME", col_header);
		else
			print_centered(9, "MN HOLD *NV EX QUIT", col_header);
	} else {
		draw_spectrum_meter(pct, rx_open, false);
	}
	return APPS_STAY;
}

USER_APP_RX("GMRS RPT", enter, key, tick, leave,
	"MN HOLD SCAN\nUP/DN STEP CH\nHOLD 5 3S: NIGHT\n* NIGHT MODE\nEX RESUME/QUIT");
