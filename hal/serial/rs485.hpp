#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace hal::serial {

enum class Parity : char { None = 'N', Even = 'E', Odd = 'O' };

struct Rs485Config {
    std::string device;          /* "/dev/ttyS1" or "/dev/ttymxc3" */
    int         baud = 9600;
    int         data_bits = 8;
    Parity      parity = Parity::None;
    int         stop_bits = 1;

    /* Hardware direction control via RS-485 native driver
       (TIOCSRS485). When false, no automatic direction toggling
       is performed and the line driver must handle it itself
       (auto-direction transceivers). */
    bool        use_rts_direction = true;
    uint32_t    rts_delay_before_us = 0;
    uint32_t    rts_delay_after_us  = 0;

    /* Inter-character timeout for read; aligns with Modbus RTU 3.5 char gap */
    uint32_t    inter_char_timeout_us = 0;
};

/**
 * Thin RS-485 wrapper around the Linux TTY layer. Uses TIOCSRS485 ioctl
 * to enable native half-duplex direction control where supported by the
 * UART driver (most i.MX, Sitara, BCM2837 UARTs do).
 *
 * For UARTs without hardware direction control, the caller can configure
 * use_rts_direction=false and manage DE/RE via GPIO from outside.
 */
class Rs485 {
public:
    explicit Rs485(const Rs485Config& cfg);
    ~Rs485();

    Rs485(const Rs485&)            = delete;
    Rs485& operator=(const Rs485&) = delete;

    bool open();
    void close();
    bool is_open() const { return fd_ >= 0; }

    ssize_t write(const uint8_t* buf, size_t len);
    ssize_t read(uint8_t* buf, size_t len, uint32_t timeout_ms);

    /* Drop any buffered bytes in the kernel */
    void flush_input();
    void flush_output();

    int  fd() const { return fd_; }

private:
    Rs485Config cfg_;
    int         fd_ = -1;

    bool apply_termios();
    bool apply_rs485_mode();
};

} // namespace hal::serial
