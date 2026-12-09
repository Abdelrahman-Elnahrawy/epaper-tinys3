idf_component_register(SRCS "main.c" "epaper.c"
                       INCLUDE_DIRS "."
                       REQUIRES driver esp_timer freertos esp_adc)
