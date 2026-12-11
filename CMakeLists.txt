# Include before core keymap/HID listeners so dances resolve before lookup/reporting.
if(NOT CONFIG_ZMK_SPLIT OR CONFIG_ZMK_SPLIT_ROLE_CENTRAL)
  target_sources(app PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src/thumb_gestures.c
    ${CMAKE_CURRENT_LIST_DIR}/src/behavior_thumb_gestures.c
    ${CMAKE_CURRENT_LIST_DIR}/src/behavior_base_select.c
    ${CMAKE_CURRENT_LIST_DIR}/src/mouse_speed.c)
endif()

if(CONFIG_ELORA_BATTERY_RELAY)
  target_sources(app PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src/battery_relay.c)
endif()

if(CONFIG_ELORA_BATTERY_DISPLAY)
  set(halcyon_art ${ZEPHYR_ZMK_COMPONENT_HALCYON_MODULE_DIR}/boards/shields/mod_display_epaper/widgets)
  target_include_directories(app PRIVATE ${halcyon_art})
  target_sources(app PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src/battery_display.c
    ${halcyon_art}/art.c
    ${halcyon_art}/bolt.c
    ${halcyon_art}/util.c)
endif()
