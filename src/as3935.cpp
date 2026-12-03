// SPDX-License-Identifier: GPL-3.0-only
#include "as3935.hpp"

#include <algorithm>
#include <array>

namespace lightning {
namespace {

using namespace std::chrono_literals;

constexpr std::uint8_t afe_config = 0x00;
constexpr std::uint8_t thresholds = 0x01;
constexpr std::uint8_t interrupt_source = 0x03;
constexpr std::uint8_t storm_distance = 0x07;
constexpr std::uint8_t oscillator_display = 0x08;
constexpr std::uint8_t reset_defaults = 0x3c;
constexpr std::uint8_t calibrate_oscillators = 0x3d;
constexpr std::uint8_t direct_command = 0x96;
constexpr std::uint8_t power_down_bit = 0x01;
constexpr std::uint8_t display_trco = 0x20;
constexpr auto settle_time = 2ms;

} // namespace

As3935::As3935(RegisterIo& io) : io_{io} {}

void As3935::update_bits(std::uint8_t reg, std::uint8_t mask, std::uint8_t value) {
    const auto previous = io_.read(reg);
    io_.write(reg, static_cast<std::uint8_t>((previous & ~mask) | (value & mask)));
}

void As3935::start() {
    io_.write(reset_defaults, direct_command);
    update_bits(afe_config, power_down_bit, 0);
    io_.delay(settle_time);

    io_.write(calibrate_oscillators, direct_command);
    io_.delay(settle_time);
    update_bits(oscillator_display, display_trco, display_trco);
    io_.delay(settle_time);
    update_bits(oscillator_display, display_trco, 0);
    io_.delay(settle_time);

    update_bits(afe_config, 0x3e, 0x24); // Indoor analog front-end gain.
    update_bits(thresholds, 0x0f, 5);   // Watchdog threshold.
}

std::optional<Event> As3935::read_event() {
    // The interrupt register is valid 2 ms after IRQ rises. Reading it clears IRQ.
    io_.delay(settle_time);
    switch (io_.read(interrupt_source) & 0x0f) {
    case 0x01:
        return Event{EventKind::noise};
    case 0x04:
        return Event{EventKind::disturber};
    case 0x08:
        io_.delay(settle_time);
        return Event{EventKind::lightning, static_cast<std::uint8_t>(io_.read(storm_distance) & 0x3f)};
    default:
        return std::nullopt;
    }
}

void As3935::power_down() {
    update_bits(afe_config, power_down_bit, power_down_bit);
}

std::string event_message(Event event) {
    switch (event.kind) {
    case EventKind::noise:
        return "Noise detected.";
    case EventKind::disturber:
        return "Disturber detected.";
    case EventKind::lightning:
        if (event.distance == 0x01) {
            return "Lightning detected: overhead.";
        }
        if (event.distance == 0x3f) {
            return "Lightning detected: out of range.";
        }
        constexpr std::array distances{5, 6, 8, 10, 12, 14, 17, 20, 24, 27, 31, 34, 37, 40};
        if (std::ranges::find(distances, event.distance) != distances.end()) {
            return "Lightning detected: " + std::to_string(event.distance) + " km.";
        }
        return {};
    }
    return {};
}

} // namespace lightning
