
#include "serialport.h"

#include <cerrno>
#include <chrono>
#include <system_error>

#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>

namespace {
    using Clock = std::chrono::steady_clock;

    constexpr std::chrono::milliseconds IO_TIMEOUT{1000};

    // Waits until the port is ready for the given event or the deadline has expired
    bool waitFor(const int fd, const short event, const Clock::time_point deadline) {
        while(true) {
            const auto left = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
            if(left.count() <= 0) {
                return false;
            }

            pollfd pfd{.fd = fd, .events = event, .revents = 0};
            const int rv = poll(&pfd, 1, static_cast<int>(left.count()));

            if(rv > 0) {
                return (pfd.revents & event) != 0;
            }
            if(rv < 0 && errno != EINTR) {
                return false;
            }
        }
    }

    bool isTemporaryError() {
        return errno == EINTR || errno == EAGAIN;
    }
}

SerialPort::SerialPort(const std::filesystem::path& port) {
    fd_ = open(port.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if(fd_ < 0) {
        throw std::system_error(errno, std::generic_category(), "Failed to open serial port");
    }

    // The destructor does not run if the constructor throws
    const auto fail = [this](const char *what) {
        const int error = errno;
        close(fd_);
        throw std::system_error(error, std::generic_category(), what);
    };

    termios tty{};
    if(tcgetattr(fd_, &tty) != 0) {
        fail("Failed to get serial port attributes");
    }

    constexpr speed_t baud = B115200;

    cfsetospeed(&tty, baud);
    cfsetispeed(&tty, baud);
    cfmakeraw(&tty);

    tty.c_cflag &= ~HUPCL;
    tty.c_cflag |= CLOCAL | CREAD;

    tty.c_cc[VMIN]  = 0;
    tty.c_cc[VTIME] = 0;

    if(tcsetattr(fd_, TCSANOW, &tty) != 0) {
        fail("Failed to set serial port attributes");
    }
}

SerialPort::~SerialPort() {
    if(fd_ >= 0) {
        close(fd_);
    }
}

bool SerialPort::sendLine(std::string data) const {
    data.push_back('\n');
    return send(data);
}

bool SerialPort::send(std::string_view data) const {
    const auto deadline = Clock::now() + IO_TIMEOUT;

    while(!data.empty()) {
        if(!waitFor(fd_, POLLOUT, deadline)) {
            return false;
        }

        const auto written = write(fd_, data.data(), data.size());
        if(written >= 0) {
            data.remove_prefix(static_cast<std::size_t>(written));
        } else if(!isTemporaryError()) {
            return false;
        }
    }
    return true;
}

std::string SerialPort::readLine() const {
    const auto deadline = Clock::now() + IO_TIMEOUT;

    std::string line;
    while(waitFor(fd_, POLLIN, deadline)) {
        char ch{};
        const auto count = read(fd_, &ch, 1);

        if(count < 0 && isTemporaryError()) {
            continue;
        }
        if(count <= 0 || ch == '\n') {
            break;
        }
        if(ch != '\r') {
            line.push_back(ch);
        }
    }
    return line;
}

void SerialPort::flush() const noexcept {
    tcflush(fd_, TCIFLUSH);
}
