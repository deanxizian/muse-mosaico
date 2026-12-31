# The Mosaico overlays cover startup levels, UI and the HTTPS time callback.
# Pairing, transport and rendering use the pinned SDK.
idf_component_get_property(muse_lib muse COMPONENT_LIB)
set(api "${muse}/components/muse")
set(overlay "${CMAKE_BINARY_DIR}/adapter")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_LIST_DIR}/adapter.py" "${CMAKE_CURRENT_LIST_DIR}/menu_zh.py"
    "${api}/muse_input.c" "${api}/muse_mic_ring.c" "${api}/muse_ui.c" "${api}/muse_settings_ui.c" "${api}/muse_settings.c" "${api}/boards/board_esp_mosaico.c"
    "${muse}/main/vm_api.c" "${api}/muse_chat_session.cpp" "${api}/muse_voice_call.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/side_chat.py")
execute_process(COMMAND "${PYTHON}" "${CMAKE_CURRENT_LIST_DIR}/adapter.py" "${api}" "${overlay}"
                COMMAND_ERROR_IS_FATAL ANY)
idf_component_get_property(main_lib main COMPONENT_LIB)
get_target_property(main_files ${main_lib} SOURCES)
list(FILTER main_files EXCLUDE REGEX "(^|/)vm_api[.]c$")
list(APPEND main_files "${overlay}/vm_api.c")
set_property(TARGET ${main_lib} PROPERTY SOURCES "${main_files}")

get_target_property(files ${muse_lib} SOURCES)
foreach(name muse_chat_session.cpp muse_voice_call.cpp muse_input.c muse_mic_ring.c muse_ui.c muse_settings_ui.c muse_settings.c boards/board_esp_mosaico.c)
    list(FILTER files EXCLUDE REGEX "(^|/)${name}$")
    list(APPEND files "${overlay}/${name}")
endforeach()
set_property(TARGET ${muse_lib} PROPERTY SOURCES "${files}")
# Use the SDK's RAM-only message capture in the producing and pagination units, without
# enabling the stock display tile (designed for different boards).
set_property(SOURCE "${api}/muse_app.c" "${overlay}/muse_chat_session.cpp"
    "${api}/muse_review.c" "${api}/muse_chat_text.c"
    TARGET_DIRECTORY ${muse_lib} APPEND PROPERTY COMPILE_DEFINITIONS CONFIG_MUSE_LATEST_REPLY=1)
target_sources(${muse_lib} PRIVATE "${api}/muse_review.c"
    src/session.c src/panel.c src/port.c src/envelope.c src/provision.c src/usb_proxy.c)
idf_component_get_property(usb_lib esp_iris COMPONENT_LIB)
target_link_libraries(${muse_lib} PRIVATE ${usb_lib})
target_include_directories(${muse_lib} PRIVATE "${muse}/main" "${api}/boards")
target_include_directories(${muse_lib} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
if(CONFIG_GADGET_SDK_TOKEN OR CONFIG_MUSE_MOSAICO_CAMERA OR CONFIG_GADGET_SDK_TOKEN_CONSOLE OR CONFIG_MUSE_MIRROR_IRIS OR CONFIG_MUSE_GADGET_BLE_AUDIO
   OR CONFIG_HOMEHUB_DAILY_WAKE OR CONFIG_HOMEHUB_TUNNEL OR CONFIG_HOMEHUB_OTA_ENABLED OR NOT CONFIG_MUSE_REALTIME_VOICE
   OR NOT CONFIG_MUSE_CJK_FONT_NOTO OR NOT CONFIG_MUSE_BOARD_ESP_MOSAICO)
    message(FATAL_ERROR "Unexpected profile. Use the main-unit defaults and keep credentials out of the build.")
endif()
