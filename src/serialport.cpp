
#include "serialport.h"

#include <chrono>
#include <filesystem>
#include <string_view>

#include <fcntl.h>
#include <termios.h>
#include <unistd.h>

SerialPort::SerialPort(const std::filesystem::path& port) {
    fd_ = ::open(port.c_str(), O_RDWR | O_NOCTTY | O_SYNC);
}

SerialPort::~SerialPort() {
    if(fd_ >= 0) {
        ::close(fd_);
    }
}

[[nodiscard]]
bool SerialPort::is_open() const noexcept {
    return fd_ >= 0;
}

[[nodiscard]]
bool SerialPort::configure(const speed_t baud) const {
    termios tty{};
    if (::tcgetattr(fd_, &tty) != 0) {
        return false;
    }

    ::cfsetospeed(&tty, baud);
    ::cfsetispeed(&tty, baud);
    ::cfmakeraw(&tty);

    tty.c_cflag &= ~HUPCL;
    tty.c_cflag |= CLOCAL | CREAD;

    tty.c_cc[VMIN]  = 0;
    tty.c_cc[VTIME] = 5;

    return ::tcsetattr(fd_, TCSANOW, &tty) == 0;
}

[[nodiscard]]
bool SerialPort::send(std::string_view data) const {
    return ::write(fd_, data.data(), data.size()) == static_cast<ssize_t>(data.size());
}

[[nodiscard]]
std::string SerialPort::readLine() const {
    std::string line;
    char ch{};
    while (::read(fd_, &ch, 1) == 1) {
        if (ch == '\n') {
            break;
        }
        if (ch != '\r') {
            line.push_back(ch);
        }
    }
    return line;
}