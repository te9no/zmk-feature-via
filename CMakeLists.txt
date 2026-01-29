cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(zmk_feature_via)

if(CONFIG_ZMK_FEATURE_VIA)
  target_sources(app PRIVATE
    src/via.c
    src/usb_hid.c
    src/vial_defs.c
  )

  target_include_directories(app PRIVATE include)
endif()
