#include "i2c.hpp"
#include "board.hpp"

namespace h1::board {
namespace {
// GD32F30x User Manual, I2C register map and master transfer sequences.
constexpr unsigned ctl1 = 0x04, dataReg = 0x10, stat0 = 0x14, stat1 = 0x18;
constexpr unsigned clkc = 0x1c, riseTime = 0x20;
constexpr unsigned enable = 1, start = 1 << 8, stop = 1 << 9;
constexpr unsigned ack = 1 << 10, ackPosition = 1 << 11;
constexpr unsigned startSent = 1, addressSent = 2, byteComplete = 4;
constexpr unsigned rxReady = 1 << 6, txEmpty = 1 << 7, busBusy = 2;
constexpr unsigned errors = 0x0f00; // Bus error, arbitration lost, NACK, overrun.

bool waitIdle(std::uint32_t base) {
    for (unsigned i = 0; i < 500; ++i) {
        if (!(reg(base + stat1) & busBusy) && !(reg(base) & stop)) return true;
        delayMicroseconds(2);
    }
    return false;
}

// Keep short ACK/STOP sequences together while allowing interrupts during all polling.
struct AtomicSequence {
    std::uint32_t mask;
    AtomicSequence() { asm volatile("mrs %0, primask\ncpsid i" : "=r"(mask) :: "memory"); }
    ~AtomicSequence() { asm volatile("msr primask, %0" :: "r"(mask) : "memory"); }
};
}

I2cBus::I2cBus(I2cPort port)
    : base_(port == I2cPort::touch ? 0x40005400u : 0x40005800u),
      clockBit_(1u << (port == I2cPort::touch ? 21 : 22)) {
    reg(rcu + 0x18) |= (1u << 3) | 1u; // GPIOB and AFIO.
    if (port == I2cPort::touch) reg(0x40010004) &= ~(1u << 1); // I2C0 on PB6/PB7.
    const auto scl = port == I2cPort::touch ? 6u : 10u;
    pinMode(gpioB, scl, 0xf); // Alternate-function open drain.
    pinMode(gpioB, scl + 1, 0xf);
    reg(rcu + 0x1c) |= clockBit_;
    reset();
}

void I2cBus::reset() {
    reg(rcu + 0x10) |= clockBit_;
    reg(rcu + 0x10) &= ~clockBit_;
    const auto prescaler = (reg(rcu + 4) >> 8) & 7u;
    const auto pclk = coreClockHz() >> (prescaler < 4 ? 0 : prescaler - 3);
    const auto mhz = pclk / 1000000u;
    reg(base_ + ctl1) = mhz;
    reg(base_ + clkc) = pclk / 200000u; // Standard mode, 100 kHz.
    reg(base_ + riseTime) = mhz + 1;
    reg(base_) = enable;
}

bool I2cBus::waitFlag(unsigned mask) {
    for (unsigned i = 0; i < 500; ++i) {
        const auto status = reg(base_ + stat0);
        if (status & errors) return false;
        if (status & mask) return true;
        delayMicroseconds(2);
    }
    return false;
}

bool I2cBus::addressSlave(unsigned addressByte) {
    if (!waitIdle(base_)) return false;
    reg(base_) |= start;
    if (!waitFlag(startSent)) return false;
    reg(base_ + dataReg) = addressByte;
    return waitFlag(addressSent);
}

bool I2cBus::finish(bool success) {
    if (!success && (reg(base_ + stat1) & 1u)) reg(base_) |= stop;
    if (!waitIdle(base_) || !success) {
        reset();
        return false;
    }
    reg(base_) = enable;
    return true;
}

bool I2cBus::write(std::uint8_t address, const std::uint8_t* data, std::size_t size) {
    if (!addressSlave(unsigned(address) << 1)) return finish(false);
    [[maybe_unused]] const auto status = reg(base_ + stat1); // Reading STAT1 after STAT0 clears ADDSEND.
    for (std::size_t i = 0; i < size; ++i) {
        if (!waitFlag(txEmpty)) return finish(false);
        reg(base_ + dataReg) = data[i];
    }
    if (size && !waitFlag(byteComplete)) return finish(false);
    reg(base_) |= stop;
    return finish(true);
}

bool I2cBus::read(std::uint8_t address, std::uint8_t* data, std::size_t size) {
    if (!size) return false;
    reg(base_) = enable | ack | (size == 2 ? ackPosition : 0u);
    if (!addressSlave((unsigned(address) << 1) | 1u)) return finish(false);
    {
        AtomicSequence atomic;
        if (size == 1) reg(base_) &= ~ack;
        [[maybe_unused]] const auto status = reg(base_ + stat1);
        if (size == 1) reg(base_) |= stop;
        if (size == 2) reg(base_) &= ~ack;
    }
    auto receive = [&] { *data++ = static_cast<std::uint8_t>(reg(base_ + dataReg)); };
    while (size > 3) {
        if (!waitFlag(rxReady)) return finish(false);
        receive();
        --size;
    }
    if (size == 3) {
        if (!waitFlag(byteComplete)) return finish(false);
        reg(base_) &= ~ack;
        receive();
        --size;
    }
    if (size == 2) {
        if (!waitFlag(byteComplete)) return finish(false);
        AtomicSequence atomic;
        reg(base_) |= stop;
        receive();
        receive();
    } else {
        if (!waitFlag(rxReady)) return finish(false);
        receive();
    }
    return finish(true);
}

}  // namespace h1::board
