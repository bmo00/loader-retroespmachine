idf_component_register(SRCS "main.cpp" "catalog.cpp" "versions.cpp" "config.cpp" "logger.cpp" "menu.cpp" "store.cpp" "flashsync.cpp" "video.cpp" "fingerprint.cpp" "sha256.cpp" "demo.cpp" "sdcard.cpp" "board.cpp" "zxkeyboard.cpp" "input.cpp" "capture.cpp" "layout.cpp" "pad.cpp" "hid.cpp" "bt.cpp" "btshare.cpp" "netmem.cpp" "binfile.cpp" "swap.cpp" "screen.cpp" "ui.cpp"
                       "net/net_main.cpp" "net/netui.cpp" "net/wifi.cpp" "net/web.cpp" "net/files.cpp" "net/update.cpp" "net/zipedit.cpp" "net/releases.cpp" "net/github.cpp" "net/offers.cpp" "net/updates.cpp" INCLUDE_DIRS "." "net"
                       LDFRAGMENTS "linker.lf"
                       REQUIRES esp_wifi esp_netif esp_http_server esp_http_client esp-tls mbedtls mdns driver nvs_flash sdmmc fatfs arduino fabgl app_update bootloader_support spi_flash fatfs bt btstack bluepad32)

# The page goes compressed (gzip, about a quarter of its size): every browser accepts it
set(page_gz ${CMAKE_CURRENT_BINARY_DIR}/page.html.gz)
add_custom_command(OUTPUT ${page_gz}
                   COMMAND ${PYTHON} -c "import gzip,sys; open(sys.argv[2],'wb').write(gzip.compress(open(sys.argv[1],'rb').read(),9,mtime=0))"
                           ${CMAKE_CURRENT_SOURCE_DIR}/net/page.html ${page_gz}
                   DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/net/page.html VERBATIM)
add_custom_target(page_gz DEPENDS ${page_gz})
add_dependencies(${COMPONENT_LIB} page_gz)
target_add_binary_data(${COMPONENT_LIB} ${page_gz} BINARY)
