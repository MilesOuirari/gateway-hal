#define CATCH_CONFIG_MAIN
#include <catch2/catch.hpp>

extern "C" {
#include "../hal/modbus/modbus.h"
}

TEST_CASE("CRC16 known vectors", "[modbus][crc]") {
    /* Standard Modbus CRC test vectors */
    uint8_t frame1[] = { 0x01, 0x04, 0x02, 0xFF, 0xFF };
    REQUIRE(modbus_crc16(frame1, sizeof(frame1)) == 0x80B8);

    uint8_t frame2[] = { 0x01, 0x03, 0x00, 0x00, 0x00, 0x01 };
    REQUIRE(modbus_crc16(frame2, sizeof(frame2)) == 0x840A);
}

TEST_CASE("CRC16 empty input", "[modbus][crc]") {
    uint8_t buf[] = { 0x00 };
    uint16_t crc = modbus_crc16(buf, 0);
    REQUIRE(crc == 0xFFFF);
}

TEST_CASE("CRC16 single byte", "[modbus][crc]") {
    uint8_t buf[] = { 0x01 };
    REQUIRE(modbus_crc16(buf, 1) == 0x807E);
}

TEST_CASE("modbus_strerror", "[modbus]") {
    REQUIRE(std::string(modbus_strerror(MODBUS_OK)) == "OK");
    REQUIRE(std::string(modbus_strerror(MODBUS_ERR_TIMEOUT)) == "Timeout");
    REQUIRE(std::string(modbus_strerror(MODBUS_ERR_CRC)) == "CRC mismatch");
}
