idf_component_register(SRCS "main.c" "toner.c" "ampv.c" "engine.c" "samsung_probe.c" "card_probe.c" "spill.c" "display.c" "panel_ui.c" "touch.c" "wake.c" "network.c" "https_check.c" "certificate.c" "tls_store.c" "ipp.c" "printer.c" "output.c" "usb_print.c" "usb_trace.c" "qpdl.c" "band.c"
    PRIV_REQUIRES fatfs sdmmc esp_driver_sdmmc pthread esp_lcd esp_psram esp_driver_gpio esp_driver_i2c esp_driver_ledc esp_timer spi_flash esp_hw_support esp_wifi esp_netif esp_event nvs_flash esp_https_server esp_http_server app_update esp_app_format esp_partition esp_system lwip mbedtls esp_rom)
target_add_binary_data(${COMPONENT_LIB} "index.html" TEXT)
set_source_files_properties(ipp.c qpdl.c band.c PROPERTIES COMPILE_OPTIONS "-O2")
string(TIMESTAMP TLS_BUILD_TIME "%s" UTC)
target_compile_definitions(${COMPONENT_LIB} PRIVATE TLS_BUILD_TIME=${TLS_BUILD_TIME}LL)
