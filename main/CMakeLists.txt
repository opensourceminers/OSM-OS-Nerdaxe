# The pages of the display (OSM, C++; the images of upstream's display in
# displays/images are not used) and the web UI; the firmware itself is in
# components/rust_core.
idf_component_register(
SRCS
    "./osm_model.c"
    "./displays/osm/osm_ui.cpp"
    "./displays/osm/osm_paint.cpp"
    "./displays/osm/images/osm_logo.c"
    "./displays/osm/fonts/osm_icon14.c"
    "./displays/osm/fonts/osm_icon40.c"
    "./displays/osm/fonts/osm_num40.c"
    "./displays/osm/fonts/osm_num96.c"
    "./displays/osm/fonts/osm_text11.c"
    "./displays/osm/fonts/osm_text13.c"
    "./displays/osm/fonts/osm_text16.c"
    "./displays/osm/fonts/osm_text20.c"
    "./displays/osm/fonts/osm_text28.c"

INCLUDE_DIRS
    "displays/osm"

REQUIRES
    "lvgl"
    "rust_core"
    "esp_timer"

)

# the board name for the web flashers, nothing in the code refers to it
target_link_libraries(${COMPONENT_LIB} INTERFACE "-u osm_board_model")

# painting in software: the project's -Og would make the animations slow
set_source_files_properties("displays/osm/osm_ui.cpp" "displays/osm/osm_paint.cpp"
    PROPERTIES COMPILE_OPTIONS "-O2;-fno-math-errno")


set(WEB_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/http_server/axe-os")

option(BUILD_WEB "Enable web UI build" ON)

if(BUILD_WEB)
    message(STATUS "Web UI build enabled")

    if("$ENV{GITHUB_ACTIONS}" STREQUAL "true")
        spiffs_create_partition_image(www ${WEB_SRC_DIR}/dist/axe-os FLASH_IN_PROJECT)
    else()
        find_program(NPM_EXECUTABLE npm)
        if(NOT NPM_EXECUTABLE AND NOT EXISTS ${WEB_SRC_DIR}/dist)
            message(FATAL_ERROR "npm is not found! Please install it to proceed.")
        endif()

        ExternalProject_Add(
            web_ui_dist
            PREFIX ${CMAKE_BINARY_DIR}/web_ui_dist
            SOURCE_DIR ${WEB_SRC_DIR}
            DOWNLOAD_COMMAND ""
            CONFIGURE_COMMAND ${NPM_EXECUTABLE} i
            BUILD_COMMAND ${NPM_EXECUTABLE} run build
            INSTALL_COMMAND ""
            BUILD_ALWAYS OFF
            BUILD_IN_SOURCE TRUE
        )

        add_dependencies(${COMPONENT_LIB} web_ui_dist)

        spiffs_create_partition_image(www ${WEB_SRC_DIR}/dist/axe-os FLASH_IN_PROJECT DEPENDS web_ui_dist)
    endif()
else()
    message(STATUS "Web UI build disabled – using prebuilt dist/ directory.")
    spiffs_create_partition_image(www ${WEB_SRC_DIR}/dist/axe-os FLASH_IN_PROJECT)
endif()
