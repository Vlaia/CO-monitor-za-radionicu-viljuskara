idf_component_register(SRCS "eink.c"
                    INCLUDE_DIRS "include"
                    PRIV_REQUIRES esp_driver_gpio esp_driver_spi freertos)
