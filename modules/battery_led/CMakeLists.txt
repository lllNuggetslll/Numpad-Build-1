# Added to ZMK's own "app" target (like other ZMK modules) so it sees ZMK's private headers.
target_sources_ifdef(CONFIG_LP_BATTERY_LED app PRIVATE src/battery_led.c)
