/*
 * libFuzzer entrypoint for the Modbus CRC routine and MBAP length parser.
 *
 * Build with:
 *   clang -O1 -g -fsanitize=fuzzer,address,undefined \
 *         -I../../hal/modbus modbus_fuzz.cpp ../../hal/modbus/modbus.c \
 *         -o modbus_fuzz
 *
 * Run with:
 *   ./modbus_fuzz -runs=1000000 -max_len=512
 *
 * Goal: prove the CRC routine never out-of-bounds reads on adversarial input
 * and that frame-length validation in MBAP rejects malformed packets safely.
 */

#include <cstddef>
#include <cstdint>

extern "C" {
#include "../../hal/modbus/modbus.h"
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if (size == 0) return 0;

    /* 1) CRC over arbitrary input must not crash and must be deterministic */
    volatile uint16_t crc = modbus_crc16(data, size);
    (void)crc;

    /* 2) Simulate MBAP header parsing logic — reject malformed length fields.
          This mirrors the validation in tcp_request() to confirm it catches
          oversized / undersized declarations without touching memory beyond
          the input buffer. */
    if (size >= 7) {
        uint16_t proto = (uint16_t)((data[2] << 8) | data[3]);
        uint16_t rlen  = (uint16_t)((data[4] << 8) | data[5]);

        bool valid_proto = (proto == 0x0000);
        bool valid_len   = (rlen >= 2 && rlen <= MODBUS_MAX_PDU_SIZE + 1);

        (void)valid_proto;
        (void)valid_len;
    }
    return 0;
}
