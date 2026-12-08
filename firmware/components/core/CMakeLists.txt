# Portable core: built as an ESP-IDF component for the device and as a plain
# static library for the PC simulator and the tests. Keep it free of platform code.
set(PR_CORE_SRCS
    src/adsb_json.cpp
    src/aircraft_info.cpp
    src/basemap.cpp
    src/canvas.cpp
    src/data_list.cpp
    src/file_receiver.cpp
    src/font_data.cpp
    src/format.cpp
    src/geo.cpp
    src/icons.cpp
    src/gzip.cpp
    src/inflate.cpp
    src/keys.cpp
    src/map_file.cpp
    src/protocol.cpp
    src/relief.cpp
    src/route_alerts.cpp
    src/settings.cpp
    src/sprites.cpp
    src/strings.cpp
    src/traffic.cpp
    src/ui.cpp
    src/ui_screens.cpp
)

if(ESP_PLATFORM)
    idf_component_register(SRCS ${PR_CORE_SRCS} INCLUDE_DIRS include)
else()
    add_library(pr_core STATIC ${PR_CORE_SRCS})
    target_include_directories(pr_core PUBLIC include)
    target_compile_features(pr_core PUBLIC cxx_std_17)
    target_compile_options(pr_core PRIVATE -Wall -Wextra)
endif()
