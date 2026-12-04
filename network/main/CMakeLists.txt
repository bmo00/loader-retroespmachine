set(shared ../../main)
idf_component_register(SRCS "net_main.cpp" "netui.cpp" "wifi.cpp" "web.cpp" "files.cpp" "update.cpp" "zipedit.cpp" "releases.cpp" "github.cpp" "offers.cpp" "updates.cpp"
                            "${shared}/screen.cpp" "${shared}/config.cpp" "${shared}/logger.cpp"
                            "${shared}/sdcard.cpp" "${shared}/board.cpp" "${shared}/zxkeyboard.cpp" "${shared}/input.cpp" "${shared}/capture.cpp" "${shared}/layout.cpp" "${shared}/pad.cpp" "${shared}/video.cpp" "${shared}/binfile.cpp"
                            "${shared}/sha256.cpp" "${shared}/versions.cpp" "${shared}/flashsync.cpp" "${shared}/store.cpp"
                       INCLUDE_DIRS "." "${shared}"
                       REQUIRES driver nvs_flash sdmmc fatfs arduino fabgl app_update bootloader_support spi_flash esp_wifi esp_netif
                                esp_http_server esp_http_client esp-tls mbedtls mdns)

# The page goes compressed (gzip, about a quarter of its size): every browser accepts it
set(page_gz ${CMAKE_CURRENT_BINARY_DIR}/page.html.gz)
add_custom_command(OUTPUT ${page_gz}
                   COMMAND ${PYTHON} -c "import gzip,sys; open(sys.argv[2],'wb').write(gzip.compress(open(sys.argv[1],'rb').read(),9,mtime=0))"
                           ${CMAKE_CURRENT_SOURCE_DIR}/page.html ${page_gz}
                   DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/page.html VERBATIM)
add_custom_target(page_gz DEPENDS ${page_gz})
add_dependencies(${COMPONENT_LIB} page_gz)
target_add_binary_data(${COMPONENT_LIB} ${page_gz} BINARY)
