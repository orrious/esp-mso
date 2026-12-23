# Use Phosphor's source file in adjacent checkouts. Standalone archives carry a fallback.
set(profile_file "${CMAKE_CURRENT_LIST_DIR}/../../mso-19/profiles.json")
if(ESP_MSO_PUBLIC_BUILD OR ESP_SIGROK_PUBLIC_BUILD OR NOT EXISTS "${profile_file}")
  set(profile_file "profiles.json")
endif()
if(CONFIG_MSO_WAVESHARE)
  set(board_sources network.cpp waveshare.cpp panel.cpp waveshare_battery.cpp)
else()
  set(board_sources oled.cpp fixture.cpp battery.cpp)
endif()
idf_component_register(SRCS "main.cpp" "storage.cpp" "correction.cpp" "transport.cpp" "scope.cpp" ${board_sources}
  INCLUDE_DIRS "." EMBED_TXTFILES "index.html" "generator.js" "${profile_file}" "library.js"
  REQUIRES mbedtls json fatfs sdmmc esp_driver_sdspi esp_adc esp_lcd esp_driver_ledc esp_driver_gpio bootloader_support usb esp_driver_i2c esp_wifi esp_http_server nvs_flash esp_timer)
