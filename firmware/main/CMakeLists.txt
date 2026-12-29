set(HAL "${STICKY}/dashboard/main")
idf_component_register(
  SRCS "main.cpp" "network.cpp" "sync.cpp" "reader.cpp" "display.cpp"
    "${DEPS}/miniz/miniz.c" "${DEPS}/miniz/miniz_tinfl.c" "${DEPS}/miniz/miniz_zip.c"
    "${DEPS}/tinyxml2/tinyxml2.cpp" "${DEPS}/qr/c/qrcodegen.c"
    "${HAL}/board/board.cpp" "${HAL}/devices/sticky_display.cpp"
    "${HAL}/devices/sticky_sht40.cpp" "${HAL}/devices/sticky_power.cpp"
    "${HAL}/devices/sticky_sdcard.cpp" "${HAL}/ui/canvas.cpp" "${HAL}/ui/font.cpp"
  INCLUDE_DIRS "." "${DEPS}/qr/c" "../generated" "${HAL}" "${HAL}/board" "${HAL}/devices" "${HAL}/ui"
    "${DEPS}/miniz" "${DEPS}/tinyxml2"
  REQUIRES esp_app_format bootloader_support esp_wifi esp_netif esp_event esp_http_client esp_http_server json mbedtls lwip esp_psram esp_driver_gpio esp_driver_i2c esp_driver_spi esp_hw_support esp_timer fatfs gt911 sdmmc seeed_epaper nvs_flash
  EMBED_TXTFILES "setup.html" EMBED_FILES "../generated/sample.epub")
target_compile_definitions(${COMPONENT_LIB} PRIVATE MINIZ_NO_DEFLATE_APIS MINIZ_NO_TIME MINIZ_NO_ZLIB_APIS)
