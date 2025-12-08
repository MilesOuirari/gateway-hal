#include "rs485.hpp"

#include <fcntl.h>
#include <unistd.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <linux/serial.h>
#include <poll.h>
#include <cerrno>
#include <cstring>

namespace hal::serial {

Rs485::Rs485(const Rs485Config& cfg) : cfg_(cfg) {}
Rs485::~Rs485() { close(); }

bool Rs485::open()
{
    if (fd_ >= 0) return true;

    fd_ = ::open(cfg_.device.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd_ < 0) return false;

    if (!apply_termios()) { close(); return false; }
    if (cfg_.use_rts_direction && !apply_rs485_mode()) {
        /* Not fatal — many UARTs work without TIOCSRS485 */
    }

    flush_input();
    return true;
}

void Rs485::close()
{
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

bool Rs485::apply_termios()
{
    struct termios tty{};
    if (tcgetattr(fd_, &tty) != 0) return false;

    speed_t speed;
    switch (cfg_.baud) {
        case 9600:   speed = B9600;   break;
        case 19200:  speed = B19200;  break;
        case 38400:  speed = B38400;  break;
        case 57600:  speed = B57600;  break;
        case 115200: speed = B115200; break;
        case 230400: speed = B230400; break;
        default:     return false;
    }
    cfsetispeed(&tty, speed);
    cfsetospeed(&tty, speed);

    tty.c_cflag = (tty.c_cflag & ~CSIZE) | CS8;
    tty.c_cflag |= CLOCAL | CREAD;
    tty.c_cflag &= ~(PARENB | PARODD | CSTOPB | CRTSCTS);

    if (cfg_.parity == Parity::Even)
        tty.c_cflag |= PARENB;
    else if (cfg_.parity == Parity::Odd)
        tty.c_cflag |= (PARENB | PARODD);

    if (cfg_.stop_bits == 2)
        tty.c_cflag |= CSTOPB;

    tty.c_iflag = IGNBRK;
    tty.c_oflag = 0;
    tty.c_lflag = 0;

    tty.c_cc[VMIN]  = 0;
    tty.c_cc[VTIME] = 1; /* 100 ms per byte ceiling */

    return tcsetattr(fd_, TCSANOW, &tty) == 0;
}

bool Rs485::apply_rs485_mode()
{
    struct serial_rs485 rs485{};
    rs485.flags = SER_RS485_ENABLED | SER_RS485_RTS_ON_SEND;
    rs485.delay_rts_before_send = cfg_.rts_delay_before_us / 1000;
    rs485.delay_rts_after_send  = cfg_.rts_delay_after_us / 1000;
    return ioctl(fd_, TIOCSRS485, &rs485) == 0;
}

ssize_t Rs485::write(const uint8_t* buf, size_t len)
{
    if (fd_ < 0) return -1;

    size_t sent = 0;
    while (sent < len) {
        ssize_t n = ::write(fd_, buf + sent, len - sent);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        sent += (size_t)n;
    }
    tcdrain(fd_); /* ensure bytes leave the wire before returning */
    return (ssize_t)sent;
}

ssize_t Rs485::read(uint8_t* buf, size_t len, uint32_t timeout_ms)
{
    if (fd_ < 0) return -1;

    size_t total = 0;
    while (total < len) {
        pollfd pfd{ fd_, POLLIN, 0 };
        int n = poll(&pfd, 1, (int)timeout_ms);
        if (n <= 0) break;

        ssize_t r = ::read(fd_, buf + total, len - total);
        if (r < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (r == 0) break;
        total += (size_t)r;

        /* On first byte, switch to inter-char timeout (Modbus RTU 3.5 char) */
        if (cfg_.inter_char_timeout_us > 0)
            timeout_ms = cfg_.inter_char_timeout_us / 1000;
    }
    return (ssize_t)total;
}

void Rs485::flush_input()  { if (fd_ >= 0) tcflush(fd_, TCIFLUSH); }
void Rs485::flush_output() { if (fd_ >= 0) tcflush(fd_, TCOFLUSH); }

} // namespace hal::serial
