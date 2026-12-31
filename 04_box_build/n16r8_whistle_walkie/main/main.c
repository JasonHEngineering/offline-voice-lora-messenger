/* Whistle on ESP32-S3: hold the button, say a command, the LED does it.
 *
 * Speech recognition runs entirely on the chip. The depth-4 Whistle model
 * (tools/whistle_strip.py, 14.5 MB) lives in the "model" partition, grown to
 * the end of flash (partitions.csv), and is memory-mapped; the output head is
 * copied to octal PSRAM, which streams faster than the flash mapping.
 *
 *   INMP441  SCK=GPIO4  WS=GPIO5  SD=GPIO6  L/R=GND (left slot)
 *   button   GPIO7 to GND, internal pull-up (0 = pressed)
 *   LED      onboard WS2812 on GPIO48
 *
 * LOCAL CHANGES (esp32s3_local_stt test setup, MS3625 mic):
 *   - mic SCK=GPIO5, WS=GPIO4 (this board's wiring), SD=GPIO6
 *   - push-to-talk on the board's BOOT button (GPIO0), no extra button
 *   - English only, no colour-keyword biasing: prints the plain transcript
 *     (set WH_ENGLISH_ONLY 0 for the original 7-language LED demo)
 *   - optional high-pass filter against low-frequency rumble (WH_HIGHPASS_HZ)
 *   - text link to a second board (XIAO ESP32-S3) over UART1, see link_send()
 *
 * WHISTLE_WALKIE (this app, copied from whistle_demo): proofread before send.
 *   hold talk button  -> record; release -> transcribe -> DRAFT (shown on the
 *                        XIAO, not sent yet; LED steady amber)
 *   tap (< TAP_MS)    -> send the draft ($STT to the XIAO, which radios it)
 *   hold again        -> re-record (the old draft is dropped)
 *   hold discard (>= DISCARD_HOLD_MS), XIAO "$DISCARD" or DRAFT_TIMEOUT_MS
 *                     -> draft dropped ($CANCEL)
 *   Talk button = BOOT (GPIO0) or an external button GPIO15 -> GND.
 *   Discard button = external button GPIO7 -> GND.
 *
 * LED: dim blue for the second it takes to load, then off (listening);
 * white while recording, a dim pulse while transcribing, then the command;
 * two red blinks when nothing was heard, one amber blink for no colour.
 *
 * Out, one line each (the same EVT/ACT vocabulary as needle_demo):
 *   EVT ...     status, levels and per-phase timings
 *   TXT ...     the transcript
 *   ACT led color=<c> mode=<solid|flash> duration=<s>   or   ACT none
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "driver/rmt_tx.h"
#include "driver/uart.h"
#include "esp_heap_caps.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "nd_ledcmd.h"
#include "nd_quant.h"
#include "nd_whistle.h"

#define MIC_SCK_GPIO   5             /* local wiring (original: 4) */
#define MIC_WS_GPIO    4             /* local wiring (original: 5) */
#define MIC_SD_GPIO    6
#define BUTTON_GPIO    0             /* BOOT button (original: 7) */
#define WH_ENGLISH_ONLY 1            /* 1 = plain English transcript */
#define TALK2_GPIO      15           /* external talk button to GND, -1 = none */
#define DISCARD_GPIO    7            /* external discard button to GND, -1 = none */
#define DISCARD_HOLD_MS 1000         /* hold this long to drop the draft; a short press
                                      * is ignored, so a slip cannot lose a message */
#define TAP_MS          400          /* released sooner = tap (send draft) */
#define DRAFT_TIMEOUT_MS 120000      /* unsent draft is dropped after 2 min */
#define WH_HIGHPASS_HZ  80           /* 0 = off; removes rumble below ~80 Hz */

/* Text link to the second board (local addition). 3.3 V UART, 8N1.
 *   N16R8 TX  -> XIAO D7 / GPIO44 (RX)
 *   N16R8 RX  <- XIAO D6 / GPIO43 (TX)   (PING, DISCARD)
 *   GND       -- GND
 * LINK_WIRING picks the N16R8 pins. It must match the hardware, or the XIAO
 * shows no link:
 *   LINK_WIRING_DESKTOP  TX = GPIO17, RX = GPIO18  (jumper-wired units)
 *   LINK_WIRING_PCB      TX = GPIO21, RX = GPIO47  (adaptor board)     */
#define LINK_WIRING_DESKTOP 1
#define LINK_WIRING_PCB     2
#define LINK_WIRING         LINK_WIRING_PCB         /* <-- change here */

#define LINK_UART      UART_NUM_1
#if LINK_WIRING == LINK_WIRING_DESKTOP
#define LINK_TX_GPIO   17
#define LINK_RX_GPIO   18
#elif LINK_WIRING == LINK_WIRING_PCB
#define LINK_TX_GPIO   21
#define LINK_RX_GPIO   47
#else
#error "LINK_WIRING must be LINK_WIRING_DESKTOP or LINK_WIRING_PCB"
#endif
#define LINK_BAUD      115200
#define ONBOARD_GPIO   48
#define RMT_RESOLUTION 10000000      /* 10 MHz -> 100 ns per tick */

#define SAMPLE_RATE    16000
#define MAX_SECS       8             /* the cross-attention cache grows with it */
#define CHUNK          160           /* 10 ms per I2S read */
#define DEBOUNCE_MS    20
#define HEAD_DROP_MS   50            /* press transient: the engine normalises to
                                      * the clip peak, so one click would turn
                                      * every word down */
#define TAIL_DROP_MS   30            /* release transient */
#define FLOOR_WIN      320           /* 20 ms noise-floor windows */
#define FLOOR_HIST     250           /* 5 s of idle history */
#define GATE_DB        12.0f         /* speech must clear the floor by this */
#define KW_BONUS       3.0f          /* tuned on 360 clips: tools/eval_whistle.py */

static const char *const COLORS[] = { "red", "green", "blue", "yellow", "purple", "white" };
static const char *const LANGS[] = { "en", "de", "fr", "es", "it", "nl", "pl" };
#define N_COLORS (sizeof(COLORS) / sizeof(COLORS[0]))
static const uint8_t RGB[][3] = {
    { 64, 0, 0 }, { 0, 64, 0 }, { 0, 0, 64 }, { 48, 40, 0 }, { 40, 0, 56 }, { 40, 40, 40 },
};

static nd_whistle s_w;

static void link_send(const char *type, const char *text);   /* UART link, below */

/* Proofread draft: the last transcript, waiting for tap (send) or hold (redo) */
static char             s_draft[512];
static int64_t          s_draft_at;
static volatile bool    s_discard_req;     /* set by the link task on $DISCARD */

/* A transcript is a command if it names a colour, in any of the seven
 * languages. When the first language Whistle detects gives none, it tries the
 * next ones (nd_whistle.h, accept). */
static int has_command(const char *text, void *ctx)
{
    nd_led_cmd c;
    (void)ctx;
    return nd_led_parse(text, COLORS, N_COLORS, 3.0f, &c);
}

static void *psram_alloc(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM); }

/* ------------------------------------------------------------------ WS2812
 *
 * One task owns the RMT channel. The inference keeps both cores busy for
 * seconds, so the processing pulse is animated here, at a priority above the
 * inference task, rather than by the code doing the work. */

enum { LED_SOLID, LED_PULSE };
static rmt_channel_handle_t s_chan;
static rmt_encoder_handle_t s_encoder;
static volatile int         s_led_mode = LED_SOLID;
static volatile uint8_t     s_led_rgb[3];

static void led_write(uint8_t r, uint8_t g, uint8_t b)
{
    uint8_t grb[3] = { g, r, b };          /* WS2812 wire order */
    rmt_transmit_config_t tx = { .loop_count = 0 };
    rmt_transmit(s_chan, s_encoder, grb, sizeof(grb), &tx);
    rmt_tx_wait_all_done(s_chan, portMAX_DELAY);
}

static void led_task(void *arg)
{
    uint32_t tick = 0;
    uint8_t  last[3] = { 1, 1, 1 };
    (void)arg;
    for (;;) {
        uint8_t c[3];
        if (s_led_mode == LED_PULSE) {
            uint32_t ph = tick % 50;                     /* 1.5 s breath */
            uint8_t  v  = (uint8_t)(1 + (ph < 25 ? ph : 50 - ph) * 12 / 25);
            c[0] = c[1] = c[2] = v;
        } else {
            c[0] = s_led_rgb[0]; c[1] = s_led_rgb[1]; c[2] = s_led_rgb[2];
        }
        if (memcmp(c, last, 3)) {
            led_write(c[0], c[1], c[2]);
            memcpy(last, c, 3);
        }
        tick++;
        vTaskDelay(pdMS_TO_TICKS(30));
    }
}

static void led_init(void)
{
    rmt_tx_channel_config_t chan_cfg = {
        .clk_src           = RMT_CLK_SRC_DEFAULT,
        .gpio_num          = ONBOARD_GPIO,
        .mem_block_symbols = 64,
        .resolution_hz     = RMT_RESOLUTION,
        .trans_queue_depth = 4,
    };
    rmt_bytes_encoder_config_t enc_cfg = {
        .bit0  = { .level0 = 1, .duration0 = 3, .level1 = 0, .duration1 = 9 },
        .bit1  = { .level0 = 1, .duration0 = 9, .level1 = 0, .duration1 = 3 },
        .flags = { .msb_first = 1 },
    };
    ESP_ERROR_CHECK(rmt_new_tx_channel(&chan_cfg, &s_chan));
    ESP_ERROR_CHECK(rmt_new_bytes_encoder(&enc_cfg, &s_encoder));
    ESP_ERROR_CHECK(rmt_enable(s_chan));
    xTaskCreatePinnedToCore(led_task, "led", 3072, NULL, 6, NULL, 0);
}

static void led_set(uint8_t r, uint8_t g, uint8_t b)
{
    s_led_rgb[0] = r; s_led_rgb[1] = g; s_led_rgb[2] = b;
    s_led_mode = LED_SOLID;
}

static void led_blink(uint8_t r, uint8_t g, uint8_t b, int times, int on_ms, int off_ms)
{
    int i;
    for (i = 0; i < times; i++) {
        led_set(r, g, b);
        vTaskDelay(pdMS_TO_TICKS(on_ms));
        led_set(0, 0, 0);
        vTaskDelay(pdMS_TO_TICKS(off_ms));
    }
}

static void led_command(const nd_led_cmd *c)
{
    const uint8_t *k = RGB[c->color];
    if (c->flash) {
        /* "every N seconds" sets the cycle; otherwise 0.4 s */
        float per    = c->period > 0.1f ? c->period : 0.4f;
        int   cycles = (int)(c->seconds / per + 0.5f);
        int   half   = (int)(per * 500.0f);
        led_blink(k[0], k[1], k[2], cycles < 1 ? 1 : cycles, half, half);
    } else {
        led_set(k[0], k[1], k[2]);
        vTaskDelay(pdMS_TO_TICKS((int)(c->seconds * 1000.0f)));
        led_set(0, 0, 0);
    }
}

/* ------------------------------------------------- second-core GEMV worker
 * As needle_demo: every matvec / batched matmul splits its output rows. */

static SemaphoreHandle_t s_go, s_done;
static nd_row_fn         s_fn;
static void             *s_ctx;
static uint32_t          s_r0, s_r1;

static void worker_task(void *arg)
{
    (void)arg;
    for (;;) {
        xSemaphoreTake(s_go, portMAX_DELAY);
        s_fn(s_ctx, s_r0, s_r1);
        xSemaphoreGive(s_done);
    }
}

static void rows_dual_core(nd_row_fn fn, void *ctx, uint32_t nrows)
{
    uint32_t half = nrows / 2;
    if (half < 2 || !s_go) {
        fn(ctx, 0, nrows);
        return;
    }
    s_fn  = fn;
    s_ctx = ctx;
    s_r0  = half;
    s_r1  = nrows;
    xSemaphoreGive(s_go);
    fn(ctx, 0, half);
    xSemaphoreTake(s_done, portMAX_DELAY);
}

static void worker_start(void)
{
    s_go   = xSemaphoreCreateBinary();
    s_done = xSemaphoreCreateBinary();
    /* 16 KB: the Hadamard MLP's rows run here too, ~10 KB of scratch deep. */
    xTaskCreatePinnedToCore(worker_task, "nd_worker", 16384, NULL,
                            configMAX_PRIORITIES - 2, NULL, 1);
    nd_parallel_rows = rows_dual_core;
}

/* --------------------------------------------------------------------- I2S */

static i2s_chan_handle_t s_rx;

static void mic_init(void)
{
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    i2s_std_config_t  std_cfg = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT,
                                                        I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED, .bclk = MIC_SCK_GPIO, .ws = MIC_WS_GPIO,
            .dout = I2S_GPIO_UNUSED, .din = MIC_SD_GPIO,
        },
    };
    std_cfg.slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;     /* L/R tied to GND */
    chan_cfg.dma_frame_num = CHUNK;
    ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, NULL, &s_rx));
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(s_rx, &std_cfg));
    ESP_ERROR_CHECK(gpio_pulldown_en(MIC_SD_GPIO));    /* undriven SD reads 0 */
    ESP_ERROR_CHECK(i2s_channel_enable(s_rx));
}

static int talk_pressed_level(void)          /* 0 = pressed (either button) */
{
    if (gpio_get_level(BUTTON_GPIO) == 0)
        return 0;
    if (TALK2_GPIO >= 0 && gpio_get_level(TALK2_GPIO) == 0)
        return 0;
    return 1;
}

/* True once per press, when the discard button has been down without a break
 * for DISCARD_HOLD_MS. Any release restarts the count, which also debounces. */
static bool discard_button_held(void)
{
    static int64_t down_at;
    static bool    down, fired;
    int64_t        now = esp_timer_get_time();

    if (DISCARD_GPIO < 0 || gpio_get_level(DISCARD_GPIO) != 0) {
        down = fired = false;
        return false;
    }
    if (!down) {
        down = true;
        down_at = now;
    }
    if (fired || now - down_at < (int64_t)DISCARD_HOLD_MS * 1000)
        return false;
    fired = true;
    return true;
}

static void button_init(void)
{
    gpio_config_t cfg = {
        .pin_bit_mask = (1ULL << BUTTON_GPIO) | (TALK2_GPIO >= 0 ? (1ULL << TALK2_GPIO) : 0) |
                        (DISCARD_GPIO >= 0 ? (1ULL << DISCARD_GPIO) : 0),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE, .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&cfg));
}

/* Noise floor from the last 5 s of idle audio: the 20th-percentile 20 ms
 * window. The mic runs between presses, so this is known before anyone
 * speaks - better than guessing it from a clip that may be all speech. */
static float s_floor_hist[FLOOR_HIST];
static int   s_floor_n, s_floor_i;

static float noise_floor(void)
{
    static float tmp[FLOOR_HIST];
    int          i, j, n = s_floor_n;
    if (n < 25)
        return 0.0f;                       /* < 0.5 s seen: let the clip decide */
    memcpy(tmp, s_floor_hist, n * sizeof(float));
    for (i = 1; i < n; i++)
        for (j = i; j > 0 && tmp[j - 1] > tmp[j]; j--) {
            float t = tmp[j]; tmp[j] = tmp[j - 1]; tmp[j - 1] = t;
        }
    return tmp[n / 5];
}

/* --------------------------------------------------------------- inference */

static void transcribe(float *x, uint32_t n)
{
    static const char *PN[ND_WP_COUNT] = { "mel", "stem", "encoder", "cross_kv", "decoder",
                                           "~matmul", "~mlp", "~attn", "~mhc" };
    uint32_t s0 = 0, s1 = n, T, ids[96], i;
    float    floor_rms = noise_floor(), peak = 0.0f, *enc;
    int      nt;
    char     text[512];
    int64_t  t0 = esp_timer_get_time(), t_enc, t_dec;
    nd_led_cmd cmd;

    for (i = 0; i < n; i++)
        if (fabsf(x[i]) > peak)
            peak = fabsf(x[i]);
    printf("EVT clip ms=%u peak_dbfs=%.1f floor_dbfs=%.1f\n", (unsigned)(n / 16),
           peak > 0 ? 20.0f * log10f(peak) : -120.0f,
           floor_rms > 0 ? 20.0f * log10f(floor_rms) : -120.0f);

    if (!nd_whistle_find_speech(x, n, floor_rms, GATE_DB, 300, &s0, &s1)) {
        printf("EVT no_speech (nothing %.0f dB above the noise floor)\n", GATE_DB);
        printf("TXT \nACT none\n");
        fflush(stdout);
        link_send("NONE", NULL);
        led_blink(64, 0, 0, 2, 150, 150);
        return;
    }
    x += s0;
    n  = s1 - s0;
    T  = nd_whistle_frames(&s_w, n);
    printf("EVT speech ms=%u frames=%u\n", (unsigned)(n / 16), (unsigned)T);
    fflush(stdout);

    s_led_mode = LED_PULSE;
    link_send("BUSY", NULL);
    memset(nd_wprof, 0, sizeof(nd_wprof));
    enc = (float *)heap_caps_malloc((size_t)T * s_w.d * sizeof(float), MALLOC_CAP_SPIRAM);
    if (!enc || nd_whistle_encode(&s_w, x, n, enc) != 0) {
        printf("ERR encode\n");
        heap_caps_free(enc);
        led_set(0, 0, 0);
        return;
    }
    t_enc = esp_timer_get_time();
    nt = nd_whistle_decode(&s_w, enc, T, WH_ENGLISH_ONLY ? 0 /* en */ : -1 /* detect */,
                           ids, sizeof(ids) / sizeof(ids[0]));
    t_dec = esp_timer_get_time();
    heap_caps_free(enc);
    led_set(0, 0, 0);
    if (nt < 0) {
        printf("ERR decode\n");
        return;
    }
    nd_whistle_detok(&s_w, ids, (uint32_t)nt, text, sizeof(text));

    printf("EVT lang %s\n", LANGS[s_w.lang]);
    printf("TXT %s\n", text);
#if WH_ENGLISH_ONLY
    printf("\n>>> HEARD: \"%s\"   (%.1f s of speech, %.1f s to transcribe)\n\n",
           text, n / 16000.0f, (t_dec - t0) / 1e6f);
    fflush(stdout);
    if (nt == 0 || !text[0]) {
        link_send("NONE", NULL);
    } else {
        /* proofread: keep it as a draft; a tap sends it, a hold re-records */
        snprintf(s_draft, sizeof(s_draft), "%s", text);
        s_draft_at = esp_timer_get_time();
        link_send("DRAFT", text);
        printf("EVT draft - tap to send, hold to re-record\n");
    }
    led_set(0, 0, 0);
    if (nt == 0 || !text[0])
        led_blink(64, 0, 0, 2, 150, 150);
    else
        led_set(24, 14, 0);                 /* steady amber: draft waiting */
    return;
#endif
    printf("EVT time total_ms=%.0f encode_ms=%.0f decode_ms=%.0f tokens=%d audio_ms=%u\n",
           (t_dec - t0) / 1000.0, (t_enc - t0) / 1000.0, (t_dec - t_enc) / 1000.0, nt,
           (unsigned)(n / 16));
    for (i = 0; i < ND_WP_COUNT; i++)
        printf("EVT prof %-9s %8.0f ms\n", PN[i], nd_wprof[i] / 1000.0);

    if (nt == 0 || !text[0]) {
        printf("ACT none\n");
        fflush(stdout);
        led_blink(64, 0, 0, 2, 150, 150);
    } else if (nd_led_parse(text, COLORS, N_COLORS, 3.0f, &cmd)) {
        if (cmd.period > 0.0f)
            printf("ACT led color=%s mode=flash duration=%.1f period=%.1f\n",
                   COLORS[cmd.color], cmd.seconds, cmd.period);
        else
            printf("ACT led color=%s mode=%s duration=%.1f\n", COLORS[cmd.color],
                   cmd.flash ? "flash" : "solid", cmd.seconds);
        fflush(stdout);
        led_command(&cmd);
    } else {
        printf("ACT none\n");               /* heard something, but no colour */
        fflush(stdout);
        led_blink(40, 16, 0, 1, 300, 100);   /* one amber blink */
    }
}

/* ----------------------------------------------- UART link (local addition)
 *
 * One line per message, NMEA style, so the receiver can check each line:
 *
 *   $<TYPE>,<seq>[,<text>]*<XX>\r\n
 *
 * XX = XOR of every byte between '$' and '*', as two hex digits. seq counts
 * up from 1 at boot, so the receiver can spot a lost line. Types:
 *   READY        booted, model loaded
 *   REC          button pressed, recording
 *   BUSY         released, transcribing (takes ~3x the speech length)
 *   STT,<text>   the transcript (UTF-8, '*' '$' and line breaks removed)
 *   NONE         nothing heard / too short
 * The receiver may send "$PING*XX" lines; they are answered with PONG. */
static uint32_t s_link_seq;

static void link_send(const char *type, const char *text)
{
    char    line[600];
    char    clean[512];
    uint8_t cs = 0;
    int     n, i, k = 0;

    if (text) {
        for (i = 0; text[i] && k < (int)sizeof(clean) - 1; i++) {
            char c = text[i];
            clean[k++] = (c == '*' || c == '$' || c == '\r' || c == '\n') ? ' ' : c;
        }
    }
    clean[k] = 0;
    s_link_seq++;
    n = text ? snprintf(line, sizeof(line), "$%s,%u,%s", type, (unsigned)s_link_seq, clean)
             : snprintf(line, sizeof(line), "$%s,%u", type, (unsigned)s_link_seq);
    if (n < 0 || n > (int)sizeof(line) - 6)
        n = sizeof(line) - 6;
    for (i = 1; i < n; i++)
        cs ^= (uint8_t)line[i];
    n += snprintf(line + n, sizeof(line) - n, "*%02X\r\n", cs);
    uart_write_bytes(LINK_UART, line, n);
    printf("LINK > %.*s\n", n - 2, line);
}

static void link_rx_task(void *arg)
{
    char buf[64];
    int  len = 0;
    (void)arg;
    for (;;) {
        uint8_t c;
        if (uart_read_bytes(LINK_UART, &c, 1, portMAX_DELAY) != 1)
            continue;
        if (c == '\n' || c == '\r') {
            buf[len] = 0;
            if (len >= 5 && strncmp(buf, "$PING", 5) == 0)
                link_send("PONG", NULL);
            else if (len >= 8 && strncmp(buf, "$DISCARD", 8) == 0)
                s_discard_req = true;
            len = 0;
        } else if (len < (int)sizeof(buf) - 1) {
            buf[len++] = (char)c;
        }
    }
}

static void link_init(void)
{
    uart_config_t cfg = {
        .baud_rate = LINK_BAUD, .data_bits = UART_DATA_8_BITS, .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1, .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install(LINK_UART, 256, 2048, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(LINK_UART, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(LINK_UART, LINK_TX_GPIO, LINK_RX_GPIO,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    xTaskCreatePinnedToCore(link_rx_task, "link_rx", 3072, NULL, 4, NULL, 0);
}

/* ------------------------------------------- high-pass (local addition)
 * 4th-order Butterworth as two biquads. Measured on this board: strong
 * rumble below 100 Hz, louder than the voice, which would also raise the
 * noise floor the speech gate compares against. */
typedef struct { float b0, b1, b2, a1, a2, x1, x2, y1, y2; } hp_biquad;
static hp_biquad s_hp[2];

static void hp_init(hp_biquad *f, float fc, float q)
{
    float w0 = 2.0f * (float)M_PI * fc / SAMPLE_RATE, c = cosf(w0);
    float al = sinf(w0) / (2.0f * q), a0 = 1.0f + al;
    f->b0 = (1.0f + c) / 2.0f / a0; f->b1 = -(1.0f + c) / a0; f->b2 = f->b0;
    f->a1 = -2.0f * c / a0;         f->a2 = (1.0f - al) / a0;
    f->x1 = f->x2 = f->y1 = f->y2 = 0.0f;
}

static inline float hp_run(hp_biquad *f, float x)
{
    float y = f->b0 * x + f->b1 * f->x1 + f->b2 * f->x2 - f->a1 * f->y1 - f->a2 * f->y2;
    f->x2 = f->x1; f->x1 = x; f->y2 = f->y1; f->y1 = y;
    return y;
}

/* -------------------------------------------------------------------- main */

static void whistle_task(void *arg)
{
    const uint32_t cap = SAMPLE_RATE * MAX_SECS;
    float         *clip = (float *)heap_caps_malloc(cap * sizeof(float), MALLOC_CAP_SPIRAM);
    int32_t        raw[CHUNK];
    uint32_t       n = 0;
    int            recording = 0, stable = 1, last = 1;
    int64_t        changed_at = 0, t_start = 0;
    float          win_e = 0.0f;
    uint32_t       win_n = 0;
    int64_t        t_beat = 0;          /* local: idle heartbeat (hang diagnosis) */
    int            announced = 0;       /* press became a recording (held >= TAP_MS) */
    uint32_t       reads = 0;
    (void)arg;

    if (!clip) {
        printf("ERR clip_alloc\n");
        vTaskDelete(NULL);
    }
#ifdef HAVE_SELFTEST
    {   /* Boot self-test: a known clip through the whole pipeline, so a build
         * proves itself (and prints its timings) before anyone speaks. */
        extern const uint8_t st_start[] asm("_binary_selftest_raw_start");
        extern const uint8_t st_end[] asm("_binary_selftest_raw_end");
        uint32_t k, ns = (uint32_t)(st_end - st_start) / 2;
        for (k = 0; k < ns && k < cap; k++)
            clip[k] = (float)(int16_t)(st_start[2 * k] | st_start[2 * k + 1] << 8) / 32768.0f;
        printf("EVT selftest clip (expect: flash blue for two seconds)\n");
        transcribe(clip, k);
        fflush(stdout);
    }
#endif
    printf("\nEVT ==================================================\n");
#if WH_ENGLISH_ONLY
    printf("EVT  READY - hold BOOT (or GPIO%d button), speak, release;\n", TALK2_GPIO);
    printf("EVT  check the draft on the XIAO: tap = send, hold = re-record\n");
    if (DISCARD_GPIO >= 0)
        printf("EVT  hold the GPIO%d button %d ms = discard the draft\n", DISCARD_GPIO, DISCARD_HOLD_MS);
    printf("EVT  English transcription (any words), max %d s per clip\n", MAX_SECS);
#else
    printf("EVT  READY - hold the button on GPIO%d and say a command\n", BUTTON_GPIO);
    printf("EVT  e.g. \"flash the light blue\", \"allume la lumière verte\"\n");
    printf("EVT  languages: en de fr es it nl pl (detected)\n");
#endif
    printf("EVT ==================================================\n\n");
    fflush(stdout);

    for (;;) {
        size_t got = 0, i, m;
        int    lvl;
        bool   discard_btn;

        if (i2s_channel_read(s_rx, raw, sizeof(raw), &got, portMAX_DELAY) != ESP_OK)
            continue;
        m = got / sizeof(int32_t);
        reads++;
        if (!recording && esp_timer_get_time() - t_beat > 10000000) {
            t_beat = esp_timer_get_time();
            printf("EVT idle alive t=%llds mic_reads=%u button=%d psram_free=%u internal_free=%u\n",
                   (long long)(t_beat / 1000000), (unsigned)reads, talk_pressed_level(),
                   (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                   (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
            fflush(stdout);
        }

        /* draft dropped by the discard button, by the XIAO or by timeout */
        discard_btn = discard_button_held();
        if (s_draft[0] && !recording &&
            (discard_btn || s_discard_req || esp_timer_get_time() - s_draft_at > (int64_t)DRAFT_TIMEOUT_MS * 1000)) {
            printf("EVT draft discarded (%s)\n",
                   discard_btn ? "button" : s_discard_req ? "XIAO" : "timeout");
            s_draft[0] = 0;
            link_send("CANCEL", NULL);
            led_set(0, 0, 0);
        }
        s_discard_req = false;

        /* a press that lasts TAP_MS is a recording: announce it */
        if (recording && !announced && esp_timer_get_time() - t_start >= (int64_t)TAP_MS * 1000) {
            announced = 1;
            if (s_draft[0]) {
                printf("EVT re-record: previous draft dropped\n");
                s_draft[0] = 0;
            }
            led_set(40, 40, 40);
            printf("EVT recording\n");
            link_send("REC", NULL);
            fflush(stdout);
        }

        lvl = talk_pressed_level();
        if (lvl != last) {
            last = lvl;
            changed_at = esp_timer_get_time();
        } else if (lvl != stable && esp_timer_get_time() - changed_at >= DEBOUNCE_MS * 1000) {
            stable = lvl;
            if (stable == 0) {
                /* Capture from the very first moment: if this turns out to be
                 * a hold (re-record), no words are lost; if it is a tap, the
                 * audio is simply thrown away. */
                recording = 1;
                announced = 0;
                n = 0;
                t_start = esp_timer_get_time();
            } else if (recording && !announced) {
                /* TAP: send the draft (or ignore a tap with no draft) */
                recording = 0;
                if (s_draft[0]) {
                    printf("EVT tap - sending draft: %s\n", s_draft);
                    link_send("STT", s_draft);
                    s_draft[0] = 0;
                    led_set(0, 0, 0);
                    led_blink(0, 40, 0, 1, 300, 100);     /* green: sent */
                } else {
                    printf("EVT tap (no draft to send)\n");
                }
                fflush(stdout);
                continue;
            } else if (recording) {
                uint32_t head = HEAD_DROP_MS * 16, tail = TAIL_DROP_MS * 16;
                recording = 0;
                led_set(0, 0, 0);
                printf("EVT released held_ms=%u\n",
                       (unsigned)((esp_timer_get_time() - t_start) / 1000));
                if (n > head + tail + 1600)
                    transcribe(clip + head, n - head - tail);
                else {
                    printf("EVT too_short\nTXT \nACT none\n");
                    link_send("NONE", NULL);
                    led_blink(64, 0, 0, 2, 150, 150);
                }
                fflush(stdout);
                /* Inference stalled the reads; restart the floor estimate on
                 * fresh audio rather than on whatever piled up in the DMA. */
                win_e = 0.0f;
                win_n = 0;
                continue;
            }
        }

        for (i = 0; i < m; i++) {
            /* INMP441: 24 significant bits, MSB-aligned in the 32-bit slot. */
            float v = (float)(raw[i] >> 16) / 32768.0f;
            if (WH_HIGHPASS_HZ > 0)
                v = hp_run(&s_hp[1], hp_run(&s_hp[0], v));
            if (recording) {
                if (n < cap)
                    clip[n++] = v;
            } else {
                win_e += v * v;
                if (++win_n == FLOOR_WIN) {
                    s_floor_hist[s_floor_i] = sqrtf(win_e / FLOOR_WIN);
                    s_floor_i = (s_floor_i + 1) % FLOOR_HIST;
                    if (s_floor_n < FLOOR_HIST)
                        s_floor_n++;
                    win_e = 0.0f;
                    win_n = 0;
                }
            }
        }
        if (recording == 1 && n >= cap) {
            printf("EVT clip_full secs=%d (release to transcribe)\n", MAX_SECS);
            fflush(stdout);
            recording = 2;
        }
    }
}

void app_main(void)
{
    const esp_partition_t      *part;
    esp_partition_mmap_handle_t handle;
    const void                 *blob = NULL;
    int                         rc;

    vTaskDelay(pdMS_TO_TICKS(500));
    led_init();
    led_set(0, 0, 8);                       /* dim blue: booting */
    worker_start();
    button_init();
    mic_init();
    link_init();
    printf("EVT link to XIAO: %s wiring, TX=GPIO%d RX=GPIO%d\n",
           LINK_WIRING == LINK_WIRING_PCB ? "adaptor board" : "desktop",
           LINK_TX_GPIO, LINK_RX_GPIO);

    part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40, "model");
    if (!part) {
        printf("ERR no_model_partition\n");
        return;
    }
    if (esp_partition_mmap(part, 0, part->size, ESP_PARTITION_MMAP_DATA, &blob, &handle) != ESP_OK) {
        printf("ERR mmap_failed size=%u\n", (unsigned)part->size);
        return;
    }
    rc = nd_whistle_open(&s_w, blob, part->size);
    if (rc != 0) {
        /* -1..-5: no valid .cact at 0x210000; -6: a .cact that is not v4
         * (e.g. needle2.cact is still flashed there). */
        printf("ERR whistle_open rc=%d (flash whistle_d4.cact to 0x%06x)\n", rc,
               (unsigned)part->address);
        led_blink(64, 0, 0, 5, 300, 300);
        return;
    }
    if (WH_HIGHPASS_HZ > 0) {
        hp_init(&s_hp[0], WH_HIGHPASS_HZ, 0.5412f);
        hp_init(&s_hp[1], WH_HIGHPASS_HZ, 1.3066f);
    }
    if (!WH_ENGLISH_ONLY) {   /* Colour and blink words for all seven languages; each list only
         * biases a transcript in its own language. */
        int k;
        nd_whistle_set_keywords(&s_w, NULL, 0.0f);
        s_w.kw_bonus = KW_BONUS;
        for (k = 0; k < ND_WH_LANGS; k++)
            nd_whistle_add_keywords(&s_w, k, nd_led_keywords(k));
        s_w.accept = has_command;
    }
    {
        int64_t t = esp_timer_get_time();
        size_t  n = nd_whistle_cache_head(&s_w, psram_alloc);
        printf("EVT head_in_psram bytes=%u ms=%.0f\n", (unsigned)n,
               (esp_timer_get_time() - t) / 1000.0);
    }
    printf("EVT ready model=whistle depth=%u enc_layers=%u d_model=%u vocab=%u "
           "psram_free=%u internal_free=%u\n",
           (unsigned)s_w.depth, (unsigned)s_w.enc_layers, (unsigned)s_w.d, (unsigned)s_w.vocab,
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    fflush(stdout);
    led_set(0, 0, 0);

    link_send("READY", NULL);

    /* The decoder keeps a few KB of scratch per call level; give it room. */
    xTaskCreatePinnedToCore(whistle_task, "whistle", 48 * 1024, NULL, 5, NULL, 0);
}
