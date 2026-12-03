// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

namespace lightning {

class RegisterIo {
public:
    virtual ~RegisterIo() = default;
    virtual std::uint8_t read(std::uint8_t reg) = 0;
    virtual void write(std::uint8_t reg, std::uint8_t value) = 0;
    virtual void delay(std::chrono::milliseconds duration) = 0;
};

enum class EventKind { noise, disturber, lightning };

struct Event {
    EventKind kind;
    std::uint8_t distance = 0;
};

class As3935 {
public:
    explicit As3935(RegisterIo& io);
    void start();
    std::optional<Event> read_event();
    void power_down();

private:
    void update_bits(std::uint8_t reg, std::uint8_t mask, std::uint8_t value);

    RegisterIo& io_;
};

std::string event_message(Event event);

} // namespace lightning
