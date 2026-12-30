# CubeMX owns Core, Drivers and Middlewares. Application modules stay outside Core.
set(robot "${CMAKE_CURRENT_LIST_DIR}")
set(sdk "${robot}/ThirdParty")
target_compile_definitions(${PROJECT_NAME} PRIVATE LV_CONF_INCLUDE_SIMPLE)
target_include_directories(${PROJECT_NAME} PRIVATE
    "${sdk}/lvgl" "${sdk}/vl53l1/core" "${sdk}/vl53l1/platform")
foreach(folder App Motor Protocol UartRx Sensors Display Network Load)
    target_include_directories(${PROJECT_NAME} PRIVATE "${robot}/${folder}")
endforeach()
target_sources(${PROJECT_NAME} PRIVATE
    "${robot}/App/controls.c" "${robot}/App/gimbal_home.c"
    "${robot}/App/motion.c" "${robot}/App/robot_tasks.c"
    "${robot}/Motor/motor_bus.c" "${robot}/Motor/zdt_motor.c"
    "${robot}/Protocol/protocol.c" "${robot}/Protocol/protocol_parser.c"
    "${robot}/UartRx/uart_rx.c" "${robot}/UartRx/ring_buffer.c" "${robot}/UartRx/log.c"
    "${robot}/Sensors/tof.c" "${robot}/Load/aux_lamp.c"
    "${robot}/Network/camera.c" "${robot}/Network/uplink.c"
    "${robot}/Network/l610.c" "${robot}/Network/l610_at.c" "${robot}/Network/l610_port.c"
    "${robot}/Display/ui.c" "${robot}/Display/touch.c" "${robot}/Display/panel.c"
    "${robot}/Display/panel_font.c" "${robot}/Display/preview.c")
file(GLOB_RECURSE support CONFIGURE_DEPENDS "${sdk}/lvgl/src/*.c" "${sdk}/vl53l1/*.c")
target_sources(${PROJECT_NAME} PRIVATE ${support})
target_link_options(${PROJECT_NAME} PRIVATE "-T${robot}/uart_dma.ld")
set_property(TARGET ${PROJECT_NAME} APPEND PROPERTY LINK_DEPENDS
    "${robot}/uart_dma.ld" "${robot}/STM32H743xx_FLASH.ld")
