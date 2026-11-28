#pragma once

#include "humidity_sensor.hpp"

namespace h1::board {

enum class I2cPort { touch, chamber };

class I2cBus final : public HumidityBus {
public:
    explicit I2cBus(I2cPort port);
    bool write(std::uint8_t address, const std::uint8_t* data, std::size_t size) override;
    bool read(std::uint8_t address, std::uint8_t* data, std::size_t size) override;

private:
    void reset();
    bool addressSlave(unsigned addressByte);
    bool waitFlag(unsigned mask);
    bool finish(bool success);
    std::uint32_t base_;
    std::uint32_t clockBit_;
};

}  // namespace h1::board
