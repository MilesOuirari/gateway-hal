cmake_minimum_required(VERSION 3.16)
project(embedded-hal-framework VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD   11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_compile_options(-Wall -Wextra -Wpedantic -Werror)

# ── HAL: Modbus (C library) ───────────────────────────────────────────
add_library(hal_modbus STATIC
    hal/modbus/modbus.c
)
target_include_directories(hal_modbus PUBLIC hal/modbus)

# ── HAL: MQTT (C++ library, requires libmosquitto) ────────────────────
find_package(PkgConfig)
pkg_check_modules(MOSQUITTO libmosquitto)

if(MOSQUITTO_FOUND)
    add_library(hal_mqtt STATIC
        hal/mqtt/mqtt_client.cpp
    )
    target_include_directories(hal_mqtt PUBLIC hal/mqtt)
    target_link_libraries(hal_mqtt PUBLIC ${MOSQUITTO_LIBRARIES})
    target_compile_options(hal_mqtt PRIVATE ${MOSQUITTO_CFLAGS_OTHER})
endif()

# ── HAL: CAN (C++ library, Linux SocketCAN) ──────────────────────────
add_library(hal_can STATIC
    hal/can/can_socket.cpp
)
target_include_directories(hal_can PUBLIC hal/can)

# ── Mapping Engine ────────────────────────────────────────────────────
find_package(nlohmann_json QUIET)
if(nlohmann_json_FOUND)
    add_library(mapping_engine STATIC
        mapping-engine/mapping_engine.cpp
    )
    target_include_directories(mapping_engine PUBLIC mapping-engine)
    target_link_libraries(mapping_engine PRIVATE nlohmann_json::nlohmann_json)

    # ── Example: power-meter ─────────────────────────────────────────
    if(MOSQUITTO_FOUND)
        add_executable(power-meter
            examples/power-meter/main.cpp
        )
        target_link_libraries(power-meter
            PRIVATE hal_modbus hal_mqtt mapping_engine
        )
    endif()
endif()

# ── Tests ─────────────────────────────────────────────────────────────
option(BUILD_TESTS "Build unit tests" ON)
if(BUILD_TESTS)
    find_package(Catch2 QUIET)
    if(Catch2_FOUND)
        enable_testing()

        add_executable(test_modbus_crc tests/test_modbus_crc.cpp)
        target_link_libraries(test_modbus_crc PRIVATE hal_modbus Catch2::Catch2)
        add_test(NAME modbus_crc COMMAND test_modbus_crc)

        if(nlohmann_json_FOUND)
            add_executable(test_mapping tests/test_mapping_engine.cpp)
            target_link_libraries(test_mapping PRIVATE mapping_engine Catch2::Catch2)
            add_test(NAME mapping_engine COMMAND test_mapping)
        endif()
    endif()
endif()
