idf_component_register(SRCS "display.c"
                    INCLUDE_DIRS "include"
                    REQUIRES co_logic
                    PRIV_REQUIRES eink freertos)
