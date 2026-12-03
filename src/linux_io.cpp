// SPDX-License-Identifier: GPL-3.0-only
#include "linux_io.hpp"

#include <array>
#include <cerrno>
#include <cstdio>
#include <csignal>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <thread>

#include <fcntl.h>
#include <linux/gpio.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <poll.h>
#include <spawn.h>
#include <sys/ioctl.h>
#include <sys/signalfd.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

namespace lightning {
namespace {

[[noreturn]] void fail(const std::string& operation) {
    throw std::system_error{errno, std::generic_category(), operation};
}

int open_device(const std::filesystem::path& device, int access) {
    const int fd = ::open(device.c_str(), access | O_CLOEXEC);
    if (fd < 0) {
        const int error = errno;
        throw std::system_error{error, std::generic_category(), "open " + device.string()};
    }
    return fd;
}

void transfer(int fd, const std::string& device, i2c_msg* messages, unsigned count) {
    i2c_rdwr_ioctl_data request{messages, count};
    const int result = ::ioctl(fd, I2C_RDWR, &request);
    if (result < 0) {
        const int error = errno;
        throw std::system_error{error, std::generic_category(), "AS3935 I2C transfer on " + device};
    }
    if (static_cast<unsigned>(result) != count) {
        throw std::runtime_error{"Incomplete AS3935 I2C transfer on " + device};
    }
}

int request_line(const std::filesystem::path& chip, std::uint32_t offset) {
    const FileDescriptor fd{open_device(chip, O_RDONLY)};
    gpio_v2_line_request request{};
    request.offsets[0] = offset;
    request.num_lines = 1;
    request.config.flags = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_EDGE_RISING |
                           GPIO_V2_LINE_FLAG_BIAS_DISABLED;
    std::snprintf(request.consumer, sizeof(request.consumer), "%s", "lightning-detect");
    if (::ioctl(fd.get(), GPIO_V2_GET_LINE_IOCTL, &request) < 0) {
        const int error = errno;
        throw std::system_error{error, std::generic_category(),
                                "request GPIO line " + std::to_string(offset) + " on " + chip.string()};
    }
    return request.fd;
}

int signal_fd() {
    sigset_t mask{};
    ::sigemptyset(&mask);
    ::sigaddset(&mask, SIGINT);
    ::sigaddset(&mask, SIGTERM);
    if (::sigprocmask(SIG_BLOCK, &mask, nullptr) < 0) {
        fail("block SIGINT and SIGTERM");
    }
    const int fd = ::signalfd(-1, &mask, SFD_CLOEXEC);
    if (fd < 0) {
        fail("create signal descriptor");
    }
    return fd;
}

bool wait_for_readable(int fd, const StopSignal& stop) {
    std::array<pollfd, 2> descriptors{{{stop.fd(), POLLIN, 0}, {fd, POLLIN, 0}}};
    int ready;
    do {
        ready = ::poll(descriptors.data(), descriptors.size(), -1);
    } while (ready < 0 && errno == EINTR);
    if (ready < 0) {
        fail("wait for input");
    }
    if (descriptors[0].revents & POLLIN) {
        return false;
    }
    if (!(descriptors[1].revents & POLLIN)) {
        throw std::runtime_error{"Input descriptor closed or failed"};
    }
    return true;
}

int wait_for_child(pid_t pid) {
    int status{};
    pid_t waited;
    do {
        waited = ::waitpid(pid, &status, 0);
    } while (waited < 0 && errno == EINTR);
    if (waited < 0) {
        fail("wait for notify-send");
    }
    return status;
}

std::string utc_timestamp() {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const auto whole = floor<seconds>(now);
    const auto ticks = duration_cast<nanoseconds>(now - whole).count();
    const auto time = system_clock::to_time_t(whole);
    std::tm utc{};
    if (::gmtime_r(&time, &utc) == nullptr) {
        fail("format UTC time");
    }

    std::ostringstream result;
    result << std::put_time(&utc, "%Y-%m-%dT%H:%M:%S") << '.'
           << std::setw(9) << std::setfill('0') << ticks << "+00:00";
    return result.str();
}

} // namespace

FileDescriptor::~FileDescriptor() {
    ::close(fd_);
}

I2cRegisters::I2cRegisters(const std::filesystem::path& device, std::uint8_t address)
    : fd_{open_device(device, O_RDWR)}, address_{address}, device_{device.string()} {
    if (::ioctl(fd_.get(), I2C_SLAVE, static_cast<unsigned long>(address_)) < 0) {
        const int error = errno;
        throw std::system_error{error, std::generic_category(), "select AS3935 address on " + device_};
    }
}

std::uint8_t I2cRegisters::read(std::uint8_t reg) {
    std::uint8_t value{};
    std::array<i2c_msg, 2> messages{{{address_, 0, 1, &reg}, {address_, I2C_M_RD, 1, &value}}};
    transfer(fd_.get(), device_, messages.data(), 2);
    return value;
}

void I2cRegisters::write(std::uint8_t reg, std::uint8_t value) {
    std::array<std::uint8_t, 2> bytes{reg, value};
    i2c_msg message{address_, 0, static_cast<__u16>(bytes.size()), bytes.data()};
    transfer(fd_.get(), device_, &message, 1);
}

void I2cRegisters::delay(std::chrono::milliseconds duration) {
    std::this_thread::sleep_for(duration);
}

InterruptLine::InterruptLine(const std::filesystem::path& chip, std::uint32_t offset)
    : fd_{request_line(chip, offset)} {}

bool InterruptLine::asserted() const {
    gpio_v2_line_values values{.bits = 0, .mask = 1};
    if (::ioctl(fd(), GPIO_V2_LINE_GET_VALUES_IOCTL, &values) < 0) {
        fail("read AS3935 IRQ line state");
    }
    return (values.bits & 1) != 0;
}

void InterruptLine::consume_edge() const {
    gpio_v2_line_event event{};
    const auto bytes = ::read(fd(), &event, sizeof(event));
    if (bytes < 0) {
        fail("read AS3935 IRQ edge");
    }
    if (bytes != static_cast<ssize_t>(sizeof(event))) {
        throw std::runtime_error{"Incomplete AS3935 IRQ edge"};
    }
}

StopSignal::StopSignal() : fd_{signal_fd()} {}

bool wait_for_interrupt(const InterruptLine& interrupt, const StopSignal& stop) {
    if (!wait_for_readable(interrupt.fd(), stop)) {
        return false;
    }
    interrupt.consume_edge();
    return true;
}

void notify(const std::string& message, const StopSignal& stop) {
    constexpr const char* executable = "/usr/bin/notify-send";
    std::array<std::string, 8> arguments{
        "notify-send", "--app-name=Weather", "--icon=weather-storm", "--urgency=critical",
        "--expire-time=60000000", "--hint=boolean:suppress-sound:false", "Weather",
        "[" + utc_timestamp() + "] " + message};
    std::array<char*, arguments.size() + 1> argv{};
    for (std::size_t index = 0; index < arguments.size(); ++index) {
        argv[index] = arguments[index].data();
    }

    pid_t pid{};
    const int result = ::posix_spawn(&pid, executable, nullptr, nullptr, argv.data(), environ);
    if (result != 0) {
        throw std::system_error{result, std::generic_category(), "start notify-send"};
    }
    bool finished;
    try {
        // A stalled desktop notification must not delay powering down the sensor.
        const int descriptor = static_cast<int>(::syscall(SYS_pidfd_open, pid, 0U));
        if (descriptor < 0) {
            fail("open notify-send process descriptor");
        }
        const FileDescriptor child{descriptor};
        finished = wait_for_readable(child.get(), stop);
    } catch (...) {
        ::kill(pid, SIGKILL);
        wait_for_child(pid);
        throw;
    }
    if (!finished) {
        ::kill(pid, SIGKILL);
    }
    const int status = wait_for_child(pid);
    if (finished && (!WIFEXITED(status) || WEXITSTATUS(status) != 0)) {
        throw std::runtime_error{"notify-send failed"};
    }
}

} // namespace lightning
