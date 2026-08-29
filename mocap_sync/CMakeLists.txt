cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(mocap_sync)

target_sources(app PRIVATE 
    src/main.c
    src/clock.c
    src/timer.c
    src/gpio.c
    src/mode.c
    src/spi.c
    src/spim.c
    src/ppi.c
    src/LSM6DSV16X.c
    src/ble.c
    src/battery.c
    src/buzzer.c
)
