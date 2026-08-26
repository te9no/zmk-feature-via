cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(zmk_feature_via)

if(CONFIG_ZMK_FEATURE_VIA)
  target_sources(app PRIVATE
    src/via.c
    src/usb_hid.c
    src/vial_defs.c
  )

  if(CONFIG_ZMK_VIAL_NATIVE_CLIENT)
    target_sources(app PRIVATE src/vial_usb_serial.c)
  endif()

  target_include_directories(app PRIVATE include)

  if(NOT "${CONFIG_ZMK_VIAL_KEYBOARD_DEF_PATH}" STREQUAL "")
    if(IS_ABSOLUTE "${CONFIG_ZMK_VIAL_KEYBOARD_DEF_PATH}")
      set(vial_definition_json "${CONFIG_ZMK_VIAL_KEYBOARD_DEF_PATH}")
    else()
      set(vial_definition_json "${ZMK_CONFIG}/${CONFIG_ZMK_VIAL_KEYBOARD_DEF_PATH}")
    endif()

    if(NOT EXISTS "${vial_definition_json}")
      message(FATAL_ERROR "Vial keyboard definition not found: ${vial_definition_json}")
    endif()

    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${vial_definition_json}")
    set(vial_definition_source "${CMAKE_CURRENT_BINARY_DIR}/zmk_vial_keyboard_def.c")
    execute_process(
      COMMAND ${Python3_EXECUTABLE}
        "${CMAKE_CURRENT_LIST_DIR}/scripts/generate_vial_definition.py"
        "${vial_definition_json}"
        "${vial_definition_source}"
      RESULT_VARIABLE vial_definition_result
      OUTPUT_VARIABLE vial_definition_output
      ERROR_VARIABLE vial_definition_error
    )
    if(NOT vial_definition_result EQUAL 0)
      message(FATAL_ERROR
        "Failed to generate Vial keyboard definition:\n${vial_definition_output}${vial_definition_error}")
    endif()

    target_sources(app PRIVATE "${vial_definition_source}")
  endif()
endif()
