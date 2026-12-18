#pragma once

#include <cstdint>

namespace h1 {

// Fan speed from tachometer captures counted over a fixed window. The fan gives two pulses a
// revolution. The first call only starts a window; a reading is ready when one completes.
class RpmMeter {
public:
    explicit constexpr RpmMeter(std::uint32_t windowMs) : windowMs_(windowMs) {}

    void reset() { at_ = 0; }

    // Returns true and sets rpm when a window has completed.
    bool update(std::uint32_t now, std::uint32_t captures, int& rpm) {
        if (!at_) {
            at_ = now;
            captures_ = captures;
            return false;
        }
        const auto interval = now - at_;
        if (interval < windowMs_) return false;
        const auto pulses = captures - captures_;
        rpm = static_cast<int>((pulses * (60000u / pulsesPerRevolution) + interval / 2) / interval);
        at_ = now;
        captures_ = captures;
        return true;
    }

private:
    static constexpr std::uint32_t pulsesPerRevolution = 2;
    std::uint32_t windowMs_;
    std::uint32_t at_ = 0;
    std::uint32_t captures_ = 0;
};

}  // namespace h1
