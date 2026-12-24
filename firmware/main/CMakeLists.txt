idf_component_register(SRC_DIRS "."
                       PRIV_INCLUDE_DIRS "."
                       REQUIRES esp_matter esp_matter_console chip bt nvs_flash console esp_driver_gpio esp_driver_rmt esp_timer)
set_property(TARGET ${COMPONENT_LIB} PROPERTY CXX_STANDARD 17)
target_compile_options(${COMPONENT_LIB} PRIVATE "-DCHIP_HAVE_CONFIG_H")
