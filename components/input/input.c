// SPDX-License-Identifier: GPL-3.0-or-later
// Input driver: polls the board's buttons (active low, with pull-up) or capacitive touch pads and
// runs the gesture recognition per button; or reads swipes from an APDS-9960 gesture sensor.

#include "input.h"

#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "i2cbus.h"
#include "soc/soc_caps.h"
#if SOC_TOUCH_SENSOR_SUPPORTED && SOC_TOUCH_SENSOR_VERSION == 1
#include "driver/touch_sens.h"
#define HAVE_TOUCH 1
#endif

static const char *TAG = "input";

#define POLL_MS 10

// APDS-9960 (registers and defaults of the SparkFun library; gain 1x as v1 for the clones)
#define APDS_ADDR       0x39
#define APDS_HZ         100000
#define APDS_ENABLE     0x80
#define APDS_WTIME      0x83
#define APDS_PPULSE     0x8E
#define APDS_CONFIG1    0x8D
#define APDS_CONTROL    0x8F
#define APDS_CONFIG2    0x90
#define APDS_ID         0x92
#define APDS_GPENTH     0xA0
#define APDS_GEXTH      0xA1
#define APDS_GCONF1     0xA2
#define APDS_GCONF2     0xA3
#define APDS_GPULSE     0xA6
#define APDS_GCONF3     0xAA
#define APDS_GCONF4     0xAB
#define APDS_GFLVL      0xAE
#define APDS_GSTATUS    0xAF
#define APDS_GFIFO_U    0xFC
#define APDS_MAX_SAMPLE 64
#define APDS_IDLE_MS    100 // no new data this long: the gesture is over

static struct {
    board_input_type_t type;
    int8_t pins[INPUT_BTN_COUNT];
    input_gesture_t gestures[INPUT_BTN_COUNT];
    input_handler_t handler;
    void *arg;
    volatile uint8_t max_clicks; // requested by input_set_max_clicks(), 0 = no change
    volatile uint32_t held_ms[INPUT_BTN_COUNT];
#if HAVE_TOUCH
    touch_channel_handle_t touch[INPUT_BTN_COUNT];
    input_touch_t pads[INPUT_BTN_COUNT];
#endif
    i2c_master_dev_handle_t apds;
    int8_t apds_irq;
    input_swipe_sample_t samples[APDS_MAX_SAMPLE];
    size_t n_samples;
    uint32_t last_sample_ms;
} s = {.apds_irq = BOARD_PIN_NONE};

static void emit(const input_event_t *ev)
{
    char text[32];
    ESP_LOGD(TAG, "%s", input_event_str(ev, text, sizeof(text)));
    s.handler(ev, s.arg);
}

/** Touch rings: two pads stand in for four buttons (see input.h). */
static void emit_touch(const input_event_t *ev)
{
    input_event_t e = *ev;
    if (ev->type == INPUT_EV_HOLD) {
        e.button = ev->button == INPUT_BTN_RIGHT ? INPUT_BTN_MODE : INPUT_BTN_POWER;
        e.type = ev->button == INPUT_BTN_RIGHT ? INPUT_EV_HOLD : INPUT_EV_CLICK;
        e.clicks = 1;
    } else if (ev->type != INPUT_EV_CLICK) {
        return; // repeats and the end of a hold have no meaning here
    }
    emit(&e);
}

static bool pressed(int b)
{
#if HAVE_TOUCH
    if (s.type == BOARD_INPUT_TOUCH) {
        uint32_t value = 0;
        if (!s.touch[b] ||
            touch_channel_read_data(s.touch[b], TOUCH_CHAN_DATA_TYPE_SMOOTH, &value) != ESP_OK) {
            return false;
        }
        return input_touch_update(&s.pads[b], value);
    }
#endif
    return gpio_get_level(s.pins[b]) == 0;
}

static void poll_buttons(uint32_t now)
{
    input_event_t ev[4];
    uint8_t max_clicks = s.max_clicks;
    for (int b = 0; b < INPUT_BTN_COUNT; b++) {
        if (s.pins[b] == BOARD_PIN_NONE) {
            continue;
        }
        if (max_clicks && s.gestures[b].state == G_IDLE) {
            input_gesture_set_max_clicks(&s.gestures[b], max_clicks);
        }
        int n = input_gesture_update(&s.gestures[b], pressed(b), now, ev, 4);
        s.held_ms[b] = input_gesture_held_ms(&s.gestures[b], now);
        for (int i = 0; i < n; i++) {
            if (s.type == BOARD_INPUT_TOUCH) {
                emit_touch(&ev[i]);
            } else {
                emit(&ev[i]);
            }
        }
    }
}

static esp_err_t apds_write(uint8_t reg, uint8_t value)
{
    return i2cbus_write_reg(s.apds, reg, &value, 1);
}

static void read_swipe_data(uint32_t now)
{
    uint8_t status = 0, level = 0;
    if (i2cbus_read_reg(s.apds, APDS_GSTATUS, &status, 1) != ESP_OK || !(status & 0x01) ||
        i2cbus_read_reg(s.apds, APDS_GFLVL, &level, 1) != ESP_OK || level == 0) {
        return;
    }
    uint8_t fifo[32 * 4];
    if (level > 32) {
        level = 32;
    }
    if (i2cbus_read_reg(s.apds, APDS_GFIFO_U, fifo, (size_t)level * 4) != ESP_OK) {
        return;
    }
    for (int i = 0; i < level && s.n_samples < APDS_MAX_SAMPLE; i++) {
        s.samples[s.n_samples++] =
            (input_swipe_sample_t){fifo[i * 4], fifo[i * 4 + 1], fifo[i * 4 + 2], fifo[i * 4 + 3]};
    }
    s.last_sample_ms = now;
}

static void poll_swipes(uint32_t now)
{
    // the interrupt line (active low) saves the I2C traffic while nothing moves
    if (s.apds_irq == BOARD_PIN_NONE || gpio_get_level(s.apds_irq) == 0) {
        read_swipe_data(now);
    }
    // a gesture ends when no new data came for a while
    if (s.n_samples && now - s.last_sample_ms > APDS_IDLE_MS) {
        input_swipe_t swipe = input_swipe_decode(s.samples, s.n_samples);
        input_button_t b = input_swipe_button(swipe);
        ESP_LOGI(TAG, "swipe %d from %u datasets", swipe, (unsigned)s.n_samples);
        s.n_samples = 0;
        if (b != INPUT_BTN_COUNT) {
            input_event_t ev = {.button = b, .type = INPUT_EV_CLICK, .clicks = 1};
            emit(&ev);
        }
    }
}

static void input_task(void *unused)
{
    for (int tick = 0;; tick++) {
        uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
        if (s.type == BOARD_INPUT_GESTURE) {
            poll_swipes(now);
        } else {
            poll_buttons(now);
        }
#if HAVE_TOUCH
        if (s.type == BOARD_INPUT_TOUCH && tick == 100) { // idle readings, for diagnosis
            ESP_LOGI(TAG, "touch baseline left %lu, right %lu",
                     (unsigned long)s.pads[INPUT_BTN_LEFT].baseline,
                     (unsigned long)s.pads[INPUT_BTN_RIGHT].baseline);
        }
#endif
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}

void input_set_max_clicks(uint8_t max_clicks)
{
    s.max_clicks = max_clicks; // applied by the input task to every idle gesture
}

uint32_t input_held_ms(input_button_t button)
{
    return button < INPUT_BTN_COUNT ? s.held_ms[button] : 0;
}

static esp_err_t buttons_init(void)
{
    uint64_t pull = 0, plain = 0;
    for (int b = 0; b < INPUT_BTN_COUNT; b++) {
        if (s.pins[b] == BOARD_PIN_NONE) {
            continue;
        }
        // input-only pads (ESP32 GPIO34-39) have no pull-up: those boards have resistors
        if (GPIO_IS_VALID_OUTPUT_GPIO(s.pins[b])) {
            pull |= 1ULL << s.pins[b];
        } else {
            plain |= 1ULL << s.pins[b];
        }
    }
    gpio_config_t io = {
        .pin_bit_mask = pull, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    if (pull) {
        ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "gpio");
    }
    io.pin_bit_mask = plain;
    io.pull_up_en = GPIO_PULLUP_DISABLE;
    return plain ? gpio_config(&io) : ESP_OK;
}

#if HAVE_TOUCH
/** ESP32 touch channel of a GPIO (T0..T9), -1 if the pin has none. */
static int touch_channel(int gpio)
{
    static const int8_t pins[10] = {4, 0, 2, 15, 13, 12, 14, 27, 33, 32};
    for (int i = 0; i < 10; i++) {
        if (pins[i] == gpio) {
            return i;
        }
    }
    return -1;
}

static esp_err_t touch_init(void)
{
    static touch_sensor_sample_config_t sample[] = {
        TOUCH_SENSOR_V1_DEFAULT_SAMPLE_CONFIG(5.0, TOUCH_VOLT_LIM_L_0V5, TOUCH_VOLT_LIM_H_1V7)};
    touch_sensor_config_t cfg = TOUCH_SENSOR_DEFAULT_BASIC_CONFIG(1, sample);
    touch_sensor_handle_t sens;
    ESP_RETURN_ON_ERROR(touch_sensor_new_controller(&cfg, &sens), TAG, "touch controller");
    for (int b = 0; b < INPUT_BTN_COUNT; b++) {
        if (s.pins[b] == BOARD_PIN_NONE) {
            continue;
        }
        int ch = touch_channel(s.pins[b]);
        ESP_RETURN_ON_FALSE(ch >= 0, ESP_ERR_INVALID_ARG, TAG, "GPIO%d is no touch pad", s.pins[b]);
        touch_channel_config_t chan = {
            .abs_active_thresh = {0}, // presses are detected by input_touch_update()
            .charge_speed = TOUCH_CHARGE_SPEED_7,
            .init_charge_volt = TOUCH_INIT_CHARGE_VOLT_DEFAULT,
            .group = TOUCH_CHAN_TRIG_GROUP_BOTH,
        };
        ESP_RETURN_ON_ERROR(touch_sensor_new_channel(sens, ch, &chan, &s.touch[b]), TAG, "pad");
    }
    touch_sensor_filter_config_t filter = TOUCH_SENSOR_DEFAULT_FILTER_CONFIG();
    ESP_RETURN_ON_ERROR(touch_sensor_config_filter(sens, &filter), TAG, "filter");
    ESP_RETURN_ON_ERROR(touch_sensor_enable(sens), TAG, "enable");
    return touch_sensor_start_continuous_scanning(sens);
}
#endif

static esp_err_t apds_init(const board_input_t *in)
{
    ESP_RETURN_ON_ERROR(i2cbus_add_device(in->sda, in->scl, APDS_ADDR, APDS_HZ, &s.apds), TAG,
                        "APDS-9960");
    uint8_t id = 0;
    ESP_RETURN_ON_ERROR(i2cbus_read_reg(s.apds, APDS_ID, &id, 1), TAG, "id");
    // 0xAB / 0x9C / 0xA8: genuine parts; 0x3B: the clone on the NovelLife SE (v1)
    ESP_LOGI(TAG, "APDS-9960 id 0x%02x", id);
    const uint8_t init[][2] = {
        {APDS_ENABLE, 0x00},  // all off while configuring
        {APDS_WTIME, 0xFF},   // 2.78 ms wait
        {APDS_PPULSE, 0x89},  // gesture proximity pulses: 16 us, 10 pulses
        {APDS_CONFIG1, 0x60}, // no 12x wait
        {APDS_CONTROL, 0x09}, // LED 100 mA, proximity gain 4x, ALS gain 4x
        {APDS_CONFIG2, 0x31}, // LED boost 300 %
        {APDS_GPENTH, 40},    // enter gesture mode above this proximity
        {APDS_GEXTH, 30},     // leave below this
        {APDS_GCONF1, 0x40},  // interrupt after 4 datasets
        {APDS_GCONF2, 0x01},  // gain 1x (clones fail with more), LED 100 mA, wait 2.8 ms
        {APDS_GPULSE, 0xC9},  // 32 us, 10 pulses
        {APDS_GCONF3, 0x00},  // all photodiodes
        {APDS_GCONF4, 0x03},  // gesture interrupt on, gesture mode
        {APDS_ENABLE, 0x4D},  // power, proximity, wait, gesture
    };
    for (size_t i = 0; i < sizeof(init) / sizeof(init[0]); i++) {
        ESP_RETURN_ON_ERROR(apds_write(init[i][0], init[i][1]), TAG, "reg 0x%02x", init[i][0]);
    }
    s.apds_irq = in->irq;
    if (in->irq != BOARD_PIN_NONE) {
        gpio_config_t io = {.pin_bit_mask = 1ULL << in->irq,
                            .mode = GPIO_MODE_INPUT,
                            .pull_up_en = GPIO_PULLUP_ENABLE};
        ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "irq pin");
    }
    return ESP_OK;
}

esp_err_t input_start(const board_profile_t *board, const input_timing_t *timing,
                      input_handler_t handler, void *arg)
{
    ESP_RETURN_ON_FALSE(board && handler, ESP_ERR_INVALID_ARG, TAG, "args");
    const board_input_t *in = &board->input;
    s.type = in->type;
    s.pins[INPUT_BTN_LEFT] = in->left;
    s.pins[INPUT_BTN_MODE] = in->mode;
    s.pins[INPUT_BTN_RIGHT] = in->right;
    s.pins[INPUT_BTN_POWER] = in->power;
    s.handler = handler;
    s.arg = arg;
    for (int b = 0; b < INPUT_BTN_COUNT; b++) {
        input_gesture_init(&s.gestures[b], (input_button_t)b, timing);
    }
    switch (in->type) {
        case BOARD_INPUT_BUTTONS:
        case BOARD_INPUT_ONE_BUTTON:
            ESP_RETURN_ON_ERROR(buttons_init(), TAG, "buttons");
            break;
        case BOARD_INPUT_TOUCH:
#if HAVE_TOUCH
            ESP_RETURN_ON_ERROR(touch_init(), TAG, "touch");
            break;
#else
            return ESP_ERR_NOT_SUPPORTED;
#endif
        case BOARD_INPUT_GESTURE:
            ESP_RETURN_ON_ERROR(apds_init(in), TAG, "gesture sensor");
            break;
        default:
            return ESP_ERR_NOT_SUPPORTED;
    }
    BaseType_t ok = xTaskCreate(input_task, "input", 3072, NULL, 5, NULL);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
