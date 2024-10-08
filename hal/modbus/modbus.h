#ifndef HAL_MODBUS_H
#define HAL_MODBUS_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MODBUS_FC_READ_HOLDING_REGISTERS    0x03
#define MODBUS_FC_READ_INPUT_REGISTERS      0x04
#define MODBUS_FC_WRITE_SINGLE_REGISTER     0x06
#define MODBUS_FC_WRITE_MULTIPLE_REGISTERS  0x10

#define MODBUS_MAX_PDU_SIZE   253
#define MODBUS_MAX_REGISTERS  125
#define MODBUS_TIMEOUT_MS     500

typedef enum {
    MODBUS_OK = 0,
    MODBUS_ERR_TIMEOUT,
    MODBUS_ERR_CRC,
    MODBUS_ERR_EXCEPTION,
    MODBUS_ERR_INVALID_ARG,
    MODBUS_ERR_IO,
    MODBUS_ERR_FRAME,
} modbus_status_t;

typedef enum {
    MODBUS_MODE_RTU,
    MODBUS_MODE_TCP,
} modbus_mode_t;

typedef struct modbus_ctx modbus_ctx_t;

/* RTU configuration */
typedef struct {
    const char *device;      /* e.g. "/dev/ttyS1" */
    int         baud;
    int         data_bits;   /* 8 */
    char        parity;      /* 'N', 'E', 'O' */
    int         stop_bits;
    uint32_t    timeout_ms;
} modbus_rtu_cfg_t;

/* TCP configuration */
typedef struct {
    const char *host;
    uint16_t    port;        /* default 502 */
    uint32_t    timeout_ms;
} modbus_tcp_cfg_t;

/* Lifecycle */
modbus_ctx_t   *modbus_rtu_create(const modbus_rtu_cfg_t *cfg);
modbus_ctx_t   *modbus_tcp_create(const modbus_tcp_cfg_t *cfg);
int             modbus_connect(modbus_ctx_t *ctx);
void            modbus_close(modbus_ctx_t *ctx);
void            modbus_destroy(modbus_ctx_t *ctx);

/* Register access */
modbus_status_t modbus_read_holding(modbus_ctx_t *ctx, uint8_t slave,
                                    uint16_t addr, uint16_t count,
                                    uint16_t *out);

modbus_status_t modbus_read_input(modbus_ctx_t *ctx, uint8_t slave,
                                  uint16_t addr, uint16_t count,
                                  uint16_t *out);

modbus_status_t modbus_write_register(modbus_ctx_t *ctx, uint8_t slave,
                                      uint16_t addr, uint16_t value);

modbus_status_t modbus_write_registers(modbus_ctx_t *ctx, uint8_t slave,
                                       uint16_t addr, uint16_t count,
                                       const uint16_t *values);

/* CRC utility */
uint16_t modbus_crc16(const uint8_t *buf, size_t len);

const char *modbus_strerror(modbus_status_t status);

#ifdef __cplusplus
}
#endif

#endif /* HAL_MODBUS_H */
