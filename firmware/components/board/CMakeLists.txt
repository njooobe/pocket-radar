idf_component_register(
    SRCS "display.cpp" "buttons.cpp" "backlight.cpp" "battery.cpp" "power.cpp" "sdcard.cpp" "speaker.cpp"
    INCLUDE_DIRS "include"
    REQUIRES core
    PRIV_REQUIRES esp_driver_spi esp_driver_gpio esp_driver_ledc esp_adc esp_timer esp_hw_support
                  esp_driver_sdspi sdmmc fatfs vfs esp_pm esp_driver_i2s)
