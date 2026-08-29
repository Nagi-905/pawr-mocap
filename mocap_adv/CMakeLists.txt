cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(mocap_adv)

target_sources(app PRIVATE
    src/main.c
    src/ble.c
    src/gpio.c
    src/mode.c
    src/state.c
    src/battery.c
    src/buzzer.c
    src/sd.c
    src/event_queue.c
    src/sd_writer.c
)
