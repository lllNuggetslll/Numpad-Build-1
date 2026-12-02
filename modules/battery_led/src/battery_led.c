/*
 * Low-battery LED for the LP numpad: LED1 (front, by the "E" key) on P0 = nRF P0.08, active high.
 *
 * - One short flash at power-on (also on wake from deep sleep, which is a reboot) so you can see it works.
 * - While the battery is at or below CONFIG_LP_BATTERY_LED_THRESHOLD %, a short blink every
 *   CONFIG_LP_BATTERY_LED_INTERVAL_MS. Never a steady light: it would drain the 110 mAh cell.
 * - Nothing while USB power is present (the battery reading is meaningless then, and it is charging).
 * - The LED is forced off before deep sleep: nRF GPIO outputs keep their level in System OFF.
 */

#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <zmk/activity.h>
#include <zmk/battery.h>
#include <zmk/event_manager.h>
#include <zmk/events/activity_state_changed.h>
#include <zmk/events/battery_state_changed.h>
#if IS_ENABLED(CONFIG_ZMK_USB)
#include <zmk/events/usb_conn_state_changed.h>
#include <zmk/usb.h>
#endif

LOG_MODULE_REGISTER(lp_battery_led, CONFIG_ZMK_LOG_LEVEL);

/* From lp_numpad.overlay: zephyr,user { battery-led-gpios = <&pro_micro 0 GPIO_ACTIVE_HIGH>; }; */
static const struct gpio_dt_spec led = GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), battery_led_gpios);

static bool sleeping;

static void led_off_handler(struct k_work *work) { gpio_pin_set_dt(&led, 0); }
static K_WORK_DELAYABLE_DEFINE(led_off_work, led_off_handler);

static void flash(int ms) {
    if (sleeping || ms <= 0) {
        return;
    }
    gpio_pin_set_dt(&led, 1);
    k_work_reschedule(&led_off_work, K_MSEC(ms));
}

static bool battery_low(void) {
#if IS_ENABLED(CONFIG_ZMK_USB)
    if (zmk_usb_is_powered()) {
        return false;
    }
#endif
    return zmk_battery_state_of_charge() <= CONFIG_LP_BATTERY_LED_THRESHOLD;
}

static void blink_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(blink_work, blink_handler);

/* Re-arms itself while the battery stays low; stops by itself once it isn't. */
static void blink_handler(struct k_work *work) {
    if (sleeping || !battery_low()) {
        return;
    }
    flash(CONFIG_LP_BATTERY_LED_ON_MS);
    k_work_schedule(&blink_work, K_MSEC(CONFIG_LP_BATTERY_LED_INTERVAL_MS));
}

/* Only reached after a real battery reading (or a USB change), so state_of_charge 0 means empty. */
static bool have_reading;

static int battery_led_listener(const zmk_event_t *eh) {
    const struct zmk_activity_state_changed *act = as_zmk_activity_state_changed(eh);
    if (act) {
        if (act->state == ZMK_ACTIVITY_SLEEP) {
            sleeping = true;
            k_work_cancel_delayable(&blink_work);
            k_work_cancel_delayable(&led_off_work);
            gpio_pin_set_dt(&led, 0);
        }
        return ZMK_EV_EVENT_BUBBLE;
    }

    if (as_zmk_battery_state_changed(eh)) {
        have_reading = true;
    }

    if (have_reading && battery_low()) {
        k_work_schedule(&blink_work, K_NO_WAIT); /* no-op if already running */
    }
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(lp_battery_led, battery_led_listener);
ZMK_SUBSCRIPTION(lp_battery_led, zmk_battery_state_changed);
ZMK_SUBSCRIPTION(lp_battery_led, zmk_activity_state_changed);
#if IS_ENABLED(CONFIG_ZMK_USB)
ZMK_SUBSCRIPTION(lp_battery_led, zmk_usb_conn_state_changed);
#endif

static int battery_led_init(void) {
    if (!device_is_ready(led.port)) {
        LOG_ERR("LED GPIO not ready");
        return -ENODEV;
    }
    int rc = gpio_pin_configure_dt(&led, GPIO_OUTPUT_INACTIVE);
    if (rc) {
        LOG_ERR("LED GPIO configure failed: %d", rc);
        return rc;
    }
    flash(CONFIG_LP_BATTERY_LED_BOOT_MS);
    return 0;
}

SYS_INIT(battery_led_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
