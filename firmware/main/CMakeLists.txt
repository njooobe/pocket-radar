idf_component_register(
    SRCS "main.cpp" "sources.cpp" "console.cpp" "ble.cpp" "journal.cpp" "card.cpp" "card_files.cpp" "power.cpp" "update.cpp" "sound.cpp"
    INCLUDE_DIRS "."
    PRIV_REQUIRES core board storage net bt esp_app_format esp_driver_usb_serial_jtag esp_timer nvs_flash vfs esp_pm app_update)

# "idf.py basemap-flash" writes the world map (built by tools/basemap) to its partition.
set(PR_BASEMAP "${CMAKE_CURRENT_LIST_DIR}/../../out/basemap.prmap")
if(EXISTS "${PR_BASEMAP}")
    partition_table_get_partition_info(basemap_offset "--partition-name basemap" "offset")
    idf_component_get_property(main_args esptool_py FLASH_ARGS)
    idf_component_get_property(sub_args esptool_py FLASH_SUB_ARGS)
    esptool_py_flash_target(basemap-flash "${main_args}" "${sub_args}" ALWAYS_PLAINTEXT)
    esptool_py_flash_target_image(basemap-flash basemap "${basemap_offset}" "${PR_BASEMAP}")
else()
    message(STATUS "No out/basemap.prmap: run tools/basemap/build_basemap.py to build the map")
endif()
