// SPDX-License-Identifier: GPL-3.0-only
#include "as3935.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using lightning::As3935;
using lightning::EventKind;

enum class Operation { read, write, delay };

struct Step {
    Operation operation;
    int address_or_delay;
    std::uint8_t value = 0;
};

void expect(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}

class ScriptedIo final : public lightning::RegisterIo {
public:
    ScriptedIo(std::initializer_list<Step> steps) : steps_(steps) {}

    std::uint8_t read(std::uint8_t address) override {
        return next(Operation::read, address).value;
    }

    void write(std::uint8_t address, std::uint8_t value) override {
        const Step& step = next(Operation::write, address);
        expect(value == step.value, "unexpected write value at register " + std::to_string(address));
    }

    void delay(std::chrono::milliseconds duration) override {
        expect(duration == std::chrono::milliseconds(2), "expected a two-millisecond delay");
        next(Operation::delay, 2);
    }

    void expect_complete() const {
        expect(position_ == steps_.size(), "sensor did not finish the expected I/O sequence");
    }

private:
    const Step& next(Operation operation, int address_or_delay) {
        expect(position_ < steps_.size(), "sensor performed extra I/O");
        const Step& step = steps_[position_++];
        expect(step.operation == operation && step.address_or_delay == address_or_delay,
               "unexpected sensor operation at step " + std::to_string(position_));
        return step;
    }

    std::vector<Step> steps_;
    std::size_t position_ = 0;
};

void startup_sequence() {
    ScriptedIo io{
        {Operation::write, 0x3c, 0x96},
        {Operation::read, 0x00, 0xc3},
        {Operation::write, 0x00, 0xc2},
        {Operation::delay, 2},
        {Operation::write, 0x3d, 0x96},
        {Operation::delay, 2},
        {Operation::read, 0x08, 0x0b},
        {Operation::write, 0x08, 0x2b},
        {Operation::delay, 2},
        {Operation::read, 0x08, 0x2b},
        {Operation::write, 0x08, 0x0b},
        {Operation::delay, 2},
        {Operation::read, 0x00, 0xc2},
        {Operation::write, 0x00, 0xe4},
        {Operation::read, 0x01, 0xa2},
        {Operation::write, 0x01, 0xa5},
    };
    As3935 sensor(io);
    sensor.start();
    io.expect_complete();
}

void shutdown_sequence() {
    ScriptedIo io{
        {Operation::read, 0x00, 0x24},
        {Operation::write, 0x00, 0x25},
    };
    As3935 sensor(io);
    sensor.power_down();
    io.expect_complete();
}

void non_lightning_interrupts() {
    for (std::uint8_t code = 0; code < 16; ++code) {
        if (code == 8) {
            continue;
        }

        ScriptedIo io{
            {Operation::delay, 2},
            {Operation::read, 0x03, static_cast<std::uint8_t>(0xa0 | code)},
        };
        As3935 sensor(io);
        const auto event = sensor.read_event();

        switch (code) {
        case 1:
            expect(event && event->kind == EventKind::noise, "expected a noise event");
            expect(lightning::event_message(*event) == "Noise detected.", "unexpected noise message");
            break;
        case 4:
            expect(event && event->kind == EventKind::disturber, "expected a disturber event");
            expect(lightning::event_message(*event) == "Disturber detected.", "unexpected disturber message");
            break;
        default:
            expect(!event, "expected a distance update or unknown IRQ to be ignored");
        }
        io.expect_complete();
    }
}

void lightning_distance_codes() {
    constexpr std::array<std::uint8_t, 14> kilometers{5, 6, 8, 10, 12, 14, 17, 20, 24, 27, 31, 34, 37, 40};

    for (std::uint8_t code = 0; code < 64; ++code) {
        ScriptedIo io{
            {Operation::delay, 2},
            {Operation::read, 0x03, 0xc8},
            {Operation::delay, 2},
            {Operation::read, 0x07, static_cast<std::uint8_t>(0xc0 | code)},
        };
        As3935 sensor(io);
        const auto event = sensor.read_event();
        expect(event && event->kind == EventKind::lightning, "expected a lightning event");
        expect(event->distance == code, "incorrect six-bit distance decode");

        std::string expected_message;
        if (code == 1) {
            expected_message = "Lightning detected: overhead.";
        } else if (code == 0x3f) {
            expected_message = "Lightning detected: out of range.";
        } else if (std::ranges::find(kilometers, code) != kilometers.end()) {
            expected_message = "Lightning detected: " + std::to_string(code) + " km.";
        }

        expect(lightning::event_message(*event) == expected_message,
               "unexpected lightning message for distance code " + std::to_string(code));
        io.expect_complete();
    }
}

} // namespace

int main() {
    try {
        startup_sequence();
        shutdown_sequence();
        non_lightning_interrupts();
        lightning_distance_codes();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
