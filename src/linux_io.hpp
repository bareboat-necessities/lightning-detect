// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "as3935.hpp"

#include <filesystem>
#include <string>

namespace lightning {

class FileDescriptor {
public:
    explicit FileDescriptor(int fd) noexcept : fd_{fd} {}
    ~FileDescriptor();

    FileDescriptor(const FileDescriptor&) = delete;
    FileDescriptor& operator=(const FileDescriptor&) = delete;

    int get() const noexcept { return fd_; }

private:
    int fd_;
};

class I2cRegisters final : public RegisterIo {
public:
    I2cRegisters(const std::filesystem::path& device, std::uint8_t address);
    std::uint8_t read(std::uint8_t reg) override;
    void write(std::uint8_t reg, std::uint8_t value) override;
    void delay(std::chrono::milliseconds duration) override;

private:
    FileDescriptor fd_;
    std::uint8_t address_;
    std::string device_;
};

class InterruptLine {
public:
    InterruptLine(const std::filesystem::path& chip, std::uint32_t offset);
    int fd() const noexcept { return fd_.get(); }
    bool asserted() const;
    void consume_edge() const;

private:
    FileDescriptor fd_;
};

class StopSignal {
public:
    StopSignal();
    int fd() const noexcept { return fd_.get(); }

private:
    FileDescriptor fd_;
};

bool wait_for_interrupt(const InterruptLine& interrupt, const StopSignal& stop);
void notify(const std::string& message, const StopSignal& stop);

} // namespace lightning
