// SPDX-License-Identifier: GPL-3.0-only
#include "as3935.hpp"
#include "linux_io.hpp"

#include <charconv>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

struct Options {
    std::filesystem::path i2c_device = "/dev/i2c-1";
    std::filesystem::path gpio_chip = "/dev/gpiochip0";
    std::uint32_t gpio_line = 24;
    std::uint8_t i2c_address = 0x03;
};

void print_usage() {
    std::cout << "Usage: lightning-detect [options]\n"
              << "Monitor an I2C AS3935 sensor and send desktop notifications.\n\n"
              << "  --i2c-device PATH    I2C character device (default /dev/i2c-1)\n"
              << "  --i2c-address ADDR   Sensor address, 0x01 to 0x03 (default 0x03)\n"
              << "  --gpio-chip PATH     GPIO character device (default /dev/gpiochip0)\n"
              << "  --gpio-line OFFSET   GPIO line offset (default 24)\n"
              << "  --help               Show this help\n"
              << "  --version            Show the program version\n";
}

std::uint32_t parse_number(std::string_view text, std::string_view option, int base = 10) {
    std::uint32_t value{};
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value, base);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        throw std::invalid_argument{"Invalid number for " + std::string(option)};
    }
    return value;
}

std::uint8_t parse_i2c_address(std::string_view text) {
    const bool hex = text.starts_with("0x") || text.starts_with("0X");
    if (hex) {
        text.remove_prefix(2);
    }
    const auto value = parse_number(text, "--i2c-address", hex ? 16 : 10);
    if (value < 1 || value > 3) {
        throw std::invalid_argument{"--i2c-address must be between 0x01 and 0x03"};
    }
    return static_cast<std::uint8_t>(value);
}

std::string_view option_value(int& index, int argc, char* argv[]) {
    const std::string_view option = argv[index];
    if (index + 1 >= argc || std::string_view(argv[index + 1]).starts_with("--") ||
        argv[index + 1][0] == '\0') {
        throw std::invalid_argument{"Missing value for " + std::string(option)};
    }
    return argv[++index];
}

void dispatch_event(lightning::As3935& sensor, const lightning::StopSignal& stop) {
    const auto event = sensor.read_event();
    if (!event) {
        return;
    }
    const auto message = lightning::event_message(*event);
    if (message.empty()) {
        std::cerr << "Ignoring unexpected AS3935 distance code " << unsigned(event->distance) << '\n';
        return;
    }
    try {
        lightning::notify(message, stop);
    } catch (const std::exception& error) {
        std::cerr << "Could not deliver notification (" << message << ") " << error.what() << '\n';
    }
}

void monitor(const Options& options) {
    std::cout << "Initializing…" << std::endl;
    const lightning::StopSignal stop;
    lightning::I2cRegisters registers{options.i2c_device, options.i2c_address};
    lightning::As3935 sensor{registers};
    try {
        std::cout << "Starting to listen…" << std::endl;
        sensor.start();
        // Calibration displays a clock on IRQ. Subscribe after that output is disabled.
        const lightning::InterruptLine interrupt{options.gpio_chip, options.gpio_line};
        std::cout << "Listening for events…" << std::endl;
        if (interrupt.asserted()) {
            dispatch_event(sensor, stop);
        }
        while (lightning::wait_for_interrupt(interrupt, stop)) {
            dispatch_event(sensor, stop);
        }
    } catch (...) {
        try {
            sensor.power_down();
        } catch (const std::exception& error) {
            std::cerr << "Could not power down the AS3935 (" << error.what() << ")\n";
        }
        throw;
    }

    std::cout << "Terminating…" << std::endl;
    sensor.power_down();
    std::cout << "Terminated." << std::endl;
}

} // namespace

int main(int argc, char* argv[]) {
    try {
        Options options;
        for (int index = 1; index < argc; ++index) {
            const std::string_view option = argv[index];
            if (option == "--help") {
                print_usage();
                return 0;
            }
            if (option == "--version") {
                std::cout << "lightning-detect " << LIGHTNING_DETECT_VERSION << '\n';
                return 0;
            }
            if (option == "--i2c-device") {
                options.i2c_device = option_value(index, argc, argv);
            } else if (option == "--i2c-address") {
                options.i2c_address = parse_i2c_address(option_value(index, argc, argv));
            } else if (option == "--gpio-chip") {
                options.gpio_chip = option_value(index, argc, argv);
            } else if (option == "--gpio-line") {
                options.gpio_line = parse_number(option_value(index, argc, argv), option);
            } else {
                throw std::invalid_argument{"Unknown option " + std::string(option)};
            }
        }
        monitor(options);
    } catch (const std::invalid_argument& error) {
        std::cerr << "lightning-detect: " << error.what() << "\nSee lightning-detect --help.\n";
        return 2;
    } catch (const std::exception& error) {
        std::cerr << "lightning-detect: " << error.what() << '\n';
        return 1;
    }
}
