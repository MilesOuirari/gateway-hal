#include "modbus.h"

#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <termios.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/time.h>
#include <stdio.h>

/* ─── Internal types ─────────────────────────────────────────────────── */

struct modbus_ctx {
    modbus_mode_t mode;
    int           fd;
    uint32_t      timeout_ms;
    uint16_t      tcp_transaction_id;
};

/* ─── CRC-16/IBM (Modbus) ────────────────────────────────────────────── */

uint16_t modbus_crc16(const uint8_t *buf, size_t len)
{
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)buf[i];
        for (int b = 0; b < 8; b++) {
            if (crc & 0x0001)
                crc = (crc >> 1) ^ 0xA001;
            else
                crc >>= 1;
        }
    }
    return crc;
}

/* ─── RTU helpers ────────────────────────────────────────────────────── */

static int rtu_set_interface(int fd, const modbus_rtu_cfg_t *cfg)
{
    struct termios tty;
    if (tcgetattr(fd, &tty) != 0) return -1;

    speed_t speed;
    switch (cfg->baud) {
        case 9600:   speed = B9600;   break;
        case 19200:  speed = B19200;  break;
        case 38400:  speed = B38400;  break;
        case 57600:  speed = B57600;  break;
        case 115200: speed = B115200; break;
        default:     return -1;
    }
    cfsetispeed(&tty, speed);
    cfsetospeed(&tty, speed);

    tty.c_cflag  = (tty.c_cflag & ~CSIZE) | CS8;
    tty.c_cflag |= CLOCAL | CREAD;
    tty.c_cflag &= ~(PARENB | PARODD | CSTOPB | CRTSCTS);

    if (cfg->parity == 'E')      tty.c_cflag |= PARENB;
    else if (cfg->parity == 'O') tty.c_cflag |= (PARENB | PARODD);
    if (cfg->stop_bits == 2)     tty.c_cflag |= CSTOPB;

    tty.c_iflag = IGNBRK;
    tty.c_oflag = 0;
    tty.c_lflag = 0;

    uint32_t vtime = cfg->timeout_ms / 100;
    tty.c_cc[VMIN]  = 0;
    tty.c_cc[VTIME] = (vtime == 0) ? 1 : (uint8_t)vtime;

    return tcsetattr(fd, TCSANOW, &tty);
}

/* ─── Factory ────────────────────────────────────────────────────────── */

modbus_ctx_t *modbus_rtu_create(const modbus_rtu_cfg_t *cfg)
{
    if (!cfg || !cfg->device) return NULL;

    modbus_ctx_t *ctx = calloc(1, sizeof(*ctx));
    if (!ctx) return NULL;

    ctx->mode       = MODBUS_MODE_RTU;
    ctx->fd         = -1;
    ctx->timeout_ms = cfg->timeout_ms ? cfg->timeout_ms : MODBUS_TIMEOUT_MS;

    ctx->fd = open(cfg->device, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (ctx->fd < 0) { free(ctx); return NULL; }

    if (rtu_set_interface(ctx->fd, cfg) != 0) {
        close(ctx->fd);
        free(ctx);
        return NULL;
    }
    /* Drain any stale bytes */
    tcflush(ctx->fd, TCIOFLUSH);
    return ctx;
}

modbus_ctx_t *modbus_tcp_create(const modbus_tcp_cfg_t *cfg)
{
    if (!cfg || !cfg->host) return NULL;

    modbus_ctx_t *ctx = calloc(1, sizeof(*ctx));
    if (!ctx) return NULL;

    ctx->mode       = MODBUS_MODE_TCP;
    ctx->fd         = -1;
    ctx->timeout_ms = cfg->timeout_ms ? cfg->timeout_ms : MODBUS_TIMEOUT_MS;

    ctx->fd = socket(AF_INET, SOCK_STREAM, 0);
    if (ctx->fd < 0) { free(ctx); return NULL; }

    struct sockaddr_in addr = {
        .sin_family      = AF_INET,
        .sin_port        = htons(cfg->port ? cfg->port : 502),
    };
    if (inet_pton(AF_INET, cfg->host, &addr.sin_addr) <= 0) {
        close(ctx->fd);
        free(ctx);
        return NULL;
    }

    struct timeval tv = {
        .tv_sec  = ctx->timeout_ms / 1000,
        .tv_usec = (ctx->timeout_ms % 1000) * 1000,
    };
    setsockopt(ctx->fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(ctx->fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    if (connect(ctx->fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        close(ctx->fd);
        free(ctx);
        return NULL;
    }
    return ctx;
}

int modbus_connect(modbus_ctx_t *ctx)
{
    (void)ctx;
    return 0; /* Connection established in create for TCP; RTU is always ready */
}

void modbus_close(modbus_ctx_t *ctx)
{
    if (ctx && ctx->fd >= 0) {
        close(ctx->fd);
        ctx->fd = -1;
    }
}

void modbus_destroy(modbus_ctx_t *ctx)
{
    if (!ctx) return;
    modbus_close(ctx);
    free(ctx);
}

/* ─── I/O primitives ────────────────────────────────────────────────── */

static ssize_t do_write(int fd, const uint8_t *buf, size_t len)
{
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = write(fd, buf + sent, len - sent);
        if (n < 0) return -1;
        sent += (size_t)n;
    }
    return (ssize_t)sent;
}

static ssize_t do_read(int fd, uint8_t *buf, size_t len, uint32_t timeout_ms)
{
    fd_set rfds;
    struct timeval tv = { .tv_sec = timeout_ms / 1000,
                          .tv_usec = (timeout_ms % 1000) * 1000 };
    FD_ZERO(&rfds);
    FD_SET(fd, &rfds);

    int ret = select(fd + 1, &rfds, NULL, NULL, &tv);
    if (ret <= 0) return -1; /* timeout or error */

    return read(fd, buf, len);
}

/* ─── RTU framing ────────────────────────────────────────────────────── */

static modbus_status_t rtu_request(modbus_ctx_t *ctx, uint8_t slave,
                                   const uint8_t *pdu, size_t pdu_len,
                                   uint8_t *resp, size_t *resp_len)
{
    uint8_t frame[MODBUS_MAX_PDU_SIZE + 4];
    frame[0] = slave;
    memcpy(frame + 1, pdu, pdu_len);
    uint16_t crc = modbus_crc16(frame, 1 + pdu_len);
    frame[1 + pdu_len]     = (uint8_t)(crc & 0xFF);
    frame[1 + pdu_len + 1] = (uint8_t)(crc >> 8);
    size_t frame_len = 1 + pdu_len + 2;

    tcflush(ctx->fd, TCIFLUSH);
    if (do_write(ctx->fd, frame, frame_len) < 0)
        return MODBUS_ERR_IO;

    /* Read response: slave(1) + FC(1) + data(n) + CRC(2) — read byte-by-byte
       until we have a valid frame or timeout */
    uint8_t rbuf[MODBUS_MAX_PDU_SIZE + 4];
    ssize_t total = 0;
    /* Read at minimum 5 bytes (slave + fc + 1 data byte + 2 CRC) */
    for (int i = 0; i < 256; i++) {
        ssize_t n = do_read(ctx->fd, rbuf + total, 1, ctx->timeout_ms);
        if (n <= 0) return MODBUS_ERR_TIMEOUT;
        total++;
        if (total >= 5) {
            /* For read responses: byte[2] = byte count */
            if (rbuf[1] == pdu[0]) { /* normal function code */
                size_t expected = 1 + 1 + 1 + rbuf[2] + 2; /* slave+fc+bc+data+crc */
                if ((size_t)total == expected) break;
            } else if (rbuf[1] & 0x80) { /* exception */
                if (total == 5) break;
            }
        }
    }

    uint16_t recv_crc = (uint16_t)(rbuf[total - 2]) | ((uint16_t)(rbuf[total - 1]) << 8);
    uint16_t calc_crc = modbus_crc16(rbuf, (size_t)(total - 2));
    if (recv_crc != calc_crc) return MODBUS_ERR_CRC;

    if (rbuf[1] & 0x80) return MODBUS_ERR_EXCEPTION;

    *resp_len = (size_t)(total - 1 - 2); /* strip slave byte and CRC */
    memcpy(resp, rbuf + 1, *resp_len);
    return MODBUS_OK;
}

/* ─── TCP framing ────────────────────────────────────────────────────── */

static modbus_status_t tcp_request(modbus_ctx_t *ctx, uint8_t slave,
                                   const uint8_t *pdu, size_t pdu_len,
                                   uint8_t *resp, size_t *resp_len)
{
    uint8_t mbap[7 + MODBUS_MAX_PDU_SIZE];
    uint16_t tid = ++ctx->tcp_transaction_id;
    mbap[0] = (uint8_t)(tid >> 8);
    mbap[1] = (uint8_t)(tid & 0xFF);
    mbap[2] = 0x00; /* protocol id */
    mbap[3] = 0x00;
    uint16_t len = (uint16_t)(1 + pdu_len);
    mbap[4] = (uint8_t)(len >> 8);
    mbap[5] = (uint8_t)(len & 0xFF);
    mbap[6] = slave;
    memcpy(mbap + 7, pdu, pdu_len);

    if (do_write(ctx->fd, mbap, 7 + pdu_len) < 0) return MODBUS_ERR_IO;

    uint8_t header[7];
    ssize_t n = do_read(ctx->fd, header, 7, ctx->timeout_ms);
    if (n < 7) return MODBUS_ERR_TIMEOUT;

    /* MBAP header: validate protocol id (must be 0x0000) and transaction id
       matches the request to defend against malformed or replayed frames. */
    uint16_t resp_tid   = (uint16_t)((header[0] << 8) | header[1]);
    uint16_t resp_proto = (uint16_t)((header[2] << 8) | header[3]);
    if (resp_proto != 0x0000) return MODBUS_ERR_FRAME;
    if (resp_tid != tid)      return MODBUS_ERR_FRAME;

    uint16_t rlen = (uint16_t)((header[4] << 8) | header[5]);
    /* Bound the length field strictly: 2 bytes (unit_id + 1) up to PDU + unit_id.
       This prevents an attacker-controlled length from causing oversized reads. */
    if (rlen < 2 || rlen > MODBUS_MAX_PDU_SIZE + 1) return MODBUS_ERR_FRAME;

    n = do_read(ctx->fd, resp, rlen - 1, ctx->timeout_ms);
    if (n < (ssize_t)(rlen - 1)) return MODBUS_ERR_TIMEOUT;

    if (resp[0] & 0x80) return MODBUS_ERR_EXCEPTION;

    *resp_len = (size_t)(rlen - 1);
    return MODBUS_OK;
}

static modbus_status_t do_request(modbus_ctx_t *ctx, uint8_t slave,
                                  const uint8_t *pdu, size_t pdu_len,
                                  uint8_t *resp, size_t *resp_len)
{
    if (ctx->mode == MODBUS_MODE_RTU)
        return rtu_request(ctx, slave, pdu, pdu_len, resp, resp_len);
    return tcp_request(ctx, slave, pdu, pdu_len, resp, resp_len);
}

/* ─── Public API ─────────────────────────────────────────────────────── */

modbus_status_t modbus_read_holding(modbus_ctx_t *ctx, uint8_t slave,
                                    uint16_t addr, uint16_t count,
                                    uint16_t *out)
{
    if (!ctx || !out || count == 0 || count > MODBUS_MAX_REGISTERS)
        return MODBUS_ERR_INVALID_ARG;

    uint8_t pdu[5] = {
        MODBUS_FC_READ_HOLDING_REGISTERS,
        (uint8_t)(addr >> 8), (uint8_t)(addr & 0xFF),
        (uint8_t)(count >> 8), (uint8_t)(count & 0xFF),
    };
    uint8_t resp[MODBUS_MAX_PDU_SIZE];
    size_t  resp_len;

    modbus_status_t st = do_request(ctx, slave, pdu, sizeof(pdu), resp, &resp_len);
    if (st != MODBUS_OK) return st;

    if (resp_len < (size_t)(2 + count * 2)) return MODBUS_ERR_FRAME;
    for (uint16_t i = 0; i < count; i++)
        out[i] = (uint16_t)((resp[2 + i * 2] << 8) | resp[3 + i * 2]);

    return MODBUS_OK;
}

modbus_status_t modbus_read_input(modbus_ctx_t *ctx, uint8_t slave,
                                  uint16_t addr, uint16_t count,
                                  uint16_t *out)
{
    if (!ctx || !out || count == 0 || count > MODBUS_MAX_REGISTERS)
        return MODBUS_ERR_INVALID_ARG;

    uint8_t pdu[5] = {
        MODBUS_FC_READ_INPUT_REGISTERS,
        (uint8_t)(addr >> 8), (uint8_t)(addr & 0xFF),
        (uint8_t)(count >> 8), (uint8_t)(count & 0xFF),
    };
    uint8_t resp[MODBUS_MAX_PDU_SIZE];
    size_t  resp_len;

    modbus_status_t st = do_request(ctx, slave, pdu, sizeof(pdu), resp, &resp_len);
    if (st != MODBUS_OK) return st;

    if (resp_len < (size_t)(2 + count * 2)) return MODBUS_ERR_FRAME;
    for (uint16_t i = 0; i < count; i++)
        out[i] = (uint16_t)((resp[2 + i * 2] << 8) | resp[3 + i * 2]);

    return MODBUS_OK;
}

modbus_status_t modbus_write_register(modbus_ctx_t *ctx, uint8_t slave,
                                      uint16_t addr, uint16_t value)
{
    if (!ctx) return MODBUS_ERR_INVALID_ARG;

    uint8_t pdu[5] = {
        MODBUS_FC_WRITE_SINGLE_REGISTER,
        (uint8_t)(addr >> 8), (uint8_t)(addr & 0xFF),
        (uint8_t)(value >> 8), (uint8_t)(value & 0xFF),
    };
    uint8_t resp[MODBUS_MAX_PDU_SIZE];
    size_t  resp_len;
    return do_request(ctx, slave, pdu, sizeof(pdu), resp, &resp_len);
}

modbus_status_t modbus_write_registers(modbus_ctx_t *ctx, uint8_t slave,
                                       uint16_t addr, uint16_t count,
                                       const uint16_t *values)
{
    if (!ctx || !values || count == 0 || count > MODBUS_MAX_REGISTERS)
        return MODBUS_ERR_INVALID_ARG;

    uint8_t pdu[2 + 2 + 2 + 1 + MODBUS_MAX_REGISTERS * 2];
    size_t  pos = 0;
    pdu[pos++] = MODBUS_FC_WRITE_MULTIPLE_REGISTERS;
    pdu[pos++] = (uint8_t)(addr >> 8);
    pdu[pos++] = (uint8_t)(addr & 0xFF);
    pdu[pos++] = (uint8_t)(count >> 8);
    pdu[pos++] = (uint8_t)(count & 0xFF);
    pdu[pos++] = (uint8_t)(count * 2);
    for (uint16_t i = 0; i < count; i++) {
        pdu[pos++] = (uint8_t)(values[i] >> 8);
        pdu[pos++] = (uint8_t)(values[i] & 0xFF);
    }

    uint8_t resp[MODBUS_MAX_PDU_SIZE];
    size_t  resp_len;
    return do_request(ctx, slave, pdu, pos, resp, &resp_len);
}

const char *modbus_strerror(modbus_status_t status)
{
    switch (status) {
        case MODBUS_OK:             return "OK";
        case MODBUS_ERR_TIMEOUT:    return "Timeout";
        case MODBUS_ERR_CRC:        return "CRC mismatch";
        case MODBUS_ERR_EXCEPTION:  return "Modbus exception";
        case MODBUS_ERR_INVALID_ARG:return "Invalid argument";
        case MODBUS_ERR_IO:         return "I/O error";
        case MODBUS_ERR_FRAME:      return "Frame error";
        default:                    return "Unknown";
    }
}
