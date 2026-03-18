cmake_minimum_required(VERSION 3.16)
project(gateway-hal VERSION 0.4.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD   11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ── Options ───────────────────────────────────────────────────────────
option(BUILD_TESTS         "Build unit tests"             ON)
option(BUILD_EXAMPLES      "Build example applications"   ON)
option(BUILD_DAEMON        "Build gateway-hal daemon"     ON)
option(BUILD_FUZZ          "Build libFuzzer targets"      OFF)
option(ENABLE_SANITIZERS   "Enable AddressSanitizer + UndefinedBehaviorSanitizer" OFF)
option(ENABLE_HARDENING    "Enable production hardening flags" OFF)
option(ENABLE_COVERAGE     "Enable gcov/lcov coverage instrumentation" OFF)
option(ENABLE_SYSTEMD      "Build with libsystemd integration (sd_notify, watchdog)" OFF)

# ── Compile flags ────────────────────────────────────────────────────
add_compile_options(-Wall -Wextra -Wpedantic)

if(ENABLE_HARDENING)
    add_compile_options(
        -fstack-protector-strong
        -D_FORTIFY_SOURCE=2
        -Wformat -Wformat-security -Werror=format-security
        -fPIE
    )
    add_link_options(-pie -Wl,-z,relro -Wl,-z,now -Wl,-z,noexecstack)
endif()

if(ENABLE_SANITIZERS)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -g -O1)
    add_link_options(-fsanitize=address,undefined)
endif()

if(ENABLE_COVERAGE)
    add_compile_options(--coverage -O0 -g)
    add_link_options(--coverage)
endif()

# ── HAL: Modbus (C library) ──────────────────────────────────────────
add_library(hal_modbus STATIC
    hal/modbus/modbus.c
)
target_include_directories(hal_modbus PUBLIC hal/modbus)

# ── HAL: Logging (C++ library, header-mostly) ─────────────────────────
add_library(hal_log STATIC
    hal/log/logger.cpp
)
target_include_directories(hal_log PUBLIC hal/log)

# ── HAL: Metrics (C++ library) ────────────────────────────────────────
add_library(hal_metrics STATIC
    hal/metrics/metrics.cpp
)
target_include_directories(hal_metrics PUBLIC hal/metrics)
target_link_libraries(hal_metrics PUBLIC pthread)

# ── HAL: Serial / RS-485 (C++ library, Linux) ─────────────────────────
add_library(hal_serial STATIC
    hal/serial/rs485.cpp
)
target_include_directories(hal_serial PUBLIC hal/serial)

# ── HAL: MQTT (requires libmosquitto) ─────────────────────────────────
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

# ── HAL: CAN ──────────────────────────────────────────────────────────
add_library(hal_can STATIC
    hal/can/can_socket.cpp
)
target_include_directories(hal_can PUBLIC hal/can)
target_link_libraries(hal_can PUBLIC pthread)

# ── Mapping Engine ────────────────────────────────────────────────────
find_package(nlohmann_json QUIET)
if(nlohmann_json_FOUND)
    add_library(mapping_engine STATIC
        mapping-engine/mapping_engine.cpp
    )
    target_include_directories(mapping_engine PUBLIC mapping-engine)
    target_link_libraries(mapping_engine PUBLIC nlohmann_json::nlohmann_json hal_log pthread)
endif()

# ── Daemon ────────────────────────────────────────────────────────────
if(BUILD_DAEMON AND MOSQUITTO_FOUND AND nlohmann_json_FOUND)
    add_executable(gateway-hal
        daemon/gateway_daemon.cpp
    )
    target_link_libraries(gateway-hal PRIVATE
        hal_modbus hal_mqtt hal_log hal_metrics mapping_engine
    )
    if(ENABLE_SYSTEMD)
        pkg_check_modules(SYSTEMD REQUIRED libsystemd)
        target_compile_definitions(gateway-hal PRIVATE HAVE_SYSTEMD)
        target_link_libraries(gateway-hal PRIVATE ${SYSTEMD_LIBRARIES})
    endif()
    install(TARGETS gateway-hal RUNTIME DESTINATION bin)
    install(FILES daemon/systemd/gateway-hal.service
            DESTINATION lib/systemd/system)
endif()

# ── Examples ──────────────────────────────────────────────────────────
if(BUILD_EXAMPLES AND MOSQUITTO_FOUND AND nlohmann_json_FOUND)
    add_executable(power-meter examples/power-meter/main.cpp)
    target_link_libraries(power-meter
        PRIVATE hal_modbus hal_mqtt mapping_engine hal_log
    )
endif()

# ── Tests ─────────────────────────────────────────────────────────────
if(BUILD_TESTS)
    find_package(Catch2 QUIET)
    if(Catch2_FOUND)
        enable_testing()

        add_executable(test_modbus_crc tests/test_modbus_crc.cpp)
        target_link_libraries(test_modbus_crc PRIVATE hal_modbus Catch2::Catch2)
        add_test(NAME modbus_crc COMMAND test_modbus_crc)

        add_executable(test_logger tests/test_logger.cpp)
        target_link_libraries(test_logger PRIVATE hal_log Catch2::Catch2)
        add_test(NAME logger COMMAND test_logger)

        add_executable(test_metrics tests/test_metrics.cpp)
        target_link_libraries(test_metrics PRIVATE hal_metrics Catch2::Catch2)
        add_test(NAME metrics COMMAND test_metrics)

        if(nlohmann_json_FOUND)
            add_executable(test_mapping tests/test_mapping_engine.cpp)
            target_link_libraries(test_mapping PRIVATE mapping_engine Catch2::Catch2)
            add_test(NAME mapping_engine COMMAND test_mapping)
        endif()
    endif()
endif()

# ── Fuzz target (clang + libFuzzer only) ──────────────────────────────
if(BUILD_FUZZ)
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        message(FATAL_ERROR "BUILD_FUZZ requires clang")
    endif()
    add_executable(modbus_fuzz tests/fuzz/modbus_fuzz.cpp)
    target_link_libraries(modbus_fuzz PRIVATE hal_modbus)
    target_compile_options(modbus_fuzz PRIVATE
        -fsanitize=fuzzer,address,undefined -g -O1)
    target_link_options(modbus_fuzz PRIVATE
        -fsanitize=fuzzer,address,undefined)
endif()
