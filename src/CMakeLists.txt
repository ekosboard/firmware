# For more information about build system see
# https://docs.espressif.com/projects/esp-idf/en/latest/api-guides/build-system.html
# The following five lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(ekos VERSION 1.0.0)


# LVGL memory pool in PSRAM (CONFIG_EKOS_LVGL_POOL_PSRAM, see main/Kconfig.projbuild). The managed lvgl component is
# not patched: lv_mem_core_builtin.c declares its pool as "static LV_ATTRIBUTE_LARGE_RAM_ARRAY MEM_UNIT work_mem_int[]",
# and that macro is empty unless it is defined at compile time. ".ext_ram.bss*" is collected by the linker script of
# ESP-IDF when CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY is on. This has to come after project(): the lvgl
# component is not known yet while the CMakeLists of the other components run.
if(CONFIG_EKOS_LVGL_POOL_PSRAM)
    idf_component_get_property(ekos_lvgl_lib lvgl__lvgl COMPONENT_LIB)
    target_compile_definitions(${ekos_lvgl_lib} PRIVATE
        "LV_ATTRIBUTE_LARGE_RAM_ARRAY=__attribute__((section(\".ext_ram.bss.lvgl_pool\")))")
endif()
