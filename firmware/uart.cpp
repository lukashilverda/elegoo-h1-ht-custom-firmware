#include "uart.hpp"

#include "board.hpp"
#include "lvgl.h"

#include <atomic>
#include <cstring>
#include <initializer_list>

namespace h1::cold::uart {
namespace {
using namespace h1::board;

constexpr std::uint32_t timer = 0x40000000; // TIMER1, free-running at the timer bus clock.
constexpr auto timerEnable = timer + 0x0c;
constexpr auto timerFlags = timer + 0x10;
constexpr auto timerCounter = timer + 0x24;
constexpr auto txCompare = timer + 0x34;
constexpr auto rxCompare = timer + 0x38;
constexpr unsigned txEvent = 1u << 1;
constexpr unsigned rxEvent = 1u << 2;
constexpr std::uint32_t exti = 0x40010400;
constexpr std::uint32_t afioConfig = 0x40010004;
constexpr std::uint32_t afioExti = 0x40010014;
constexpr std::uint32_t afioReset = 1u;
constexpr std::uint32_t gpioAReset = 1u << 2;
constexpr std::uint32_t afioAndGpioA = afioReset | gpioAReset;
constexpr unsigned timerIrq = 28;
constexpr unsigned extiIrq = 40;
constexpr unsigned rxPin = 13;
constexpr unsigned txPin = 14;
constexpr unsigned rxLine = 1u << rxPin;
constexpr unsigned extiGroup = 0x3fu << 10;
constexpr unsigned baud = 9600;
constexpr unsigned fanPulsesPerRevolution = 2;

// The ISR produces RX bytes and consumes the one queued TX line.
constexpr unsigned rxCapacity = 512;
std::uint8_t rxBytes[rxCapacity];
volatile unsigned rxHead;
volatile unsigned rxTail;
volatile bool rxOverflow;
char txLine[400];
volatile unsigned txLength;
volatile bool txInterrupted;

unsigned rxBit;
unsigned rxByte;
unsigned txIndex;
unsigned txFrame;
unsigned bitTicks;
bool txUsable;

char pendingMessage[messageCapacity + 1];
char messages[historyCapacity][messageCapacity + 1];
unsigned nextMessage;
unsigned storedMessages;
unsigned pendingLength;
bool discardMessage;
bool messagesChanged;
std::uint32_t lastReceiveAt;
std::uint32_t lastReportAt;
std::uint32_t lastFanCaptures;

void receiveByte(std::uint8_t value) {
    const auto next = (rxHead + 1) % rxCapacity;
    if (next == rxTail) {
        rxOverflow = true;
        return;
    }
    rxBytes[rxHead] = value;
    std::atomic_signal_fence(std::memory_order_release);
    rxHead = next;
}

void listenForStart() {
    reg(timerEnable) &= ~rxEvent;
    reg(exti + 0x14) = rxLine;
    reg(exti) |= rxLine;
}

void receiveStart() {
    const auto edgeTime = reg(timerCounter);
    if (!(reg(exti + 0x14) & rxLine)) return;
    reg(exti + 0x14) = rxLine;
    if (!(reg(exti) & rxLine) || pinRead(gpioA, rxPin)) return;

    reg(exti) &= ~rxLine;
    rxBit = rxByte = 0;
    reg(rxCompare) = static_cast<std::uint16_t>(edgeTime + bitTicks / 2);
    reg(timerFlags) = ~rxEvent;
    reg(timerEnable) |= rxEvent;
}

bool compareWasLate(unsigned scheduled) {
    // A long masked interrupt (for example a flash write) can invalidate a character.
    return static_cast<std::uint16_t>(reg(timerCounter) - scheduled) > bitTicks / 3;
}

void sampleReceive() {
    const auto scheduled = reg(rxCompare);
    const bool high = pinRead(gpioA, rxPin);
    if (compareWasLate(scheduled)) {
        receiveByte(0);
        listenForStart();
        return;
    }
    if (rxBit == 9 || (rxBit == 0 && high)) {
        if (rxBit == 9) receiveByte(high ? static_cast<std::uint8_t>(rxByte) : 0);
        listenForStart();
        return;
    }
    if (rxBit) rxByte |= static_cast<unsigned>(high) << (rxBit - 1);
    ++rxBit;
    reg(rxCompare) = static_cast<std::uint16_t>(scheduled + bitTicks);
}

void stopTransmit() {
    reg(timerEnable) &= ~txEvent;
    txFrame = txIndex = txLength = 0;
}

void sampleTransmit() {
    const auto scheduled = reg(txCompare);
    if (compareWasLate(scheduled)) {
        pinWrite(gpioA, txPin, true);
        txInterrupted = true;
        stopTransmit();
        return;
    }
    if (!txFrame) {
        if (txIndex == txLength) {
            stopTransmit();
            return;
        }
        std::atomic_signal_fence(std::memory_order_acquire);
        // Start bit 0, eight LSB-first data bits, stop bit 1.
        txFrame = (static_cast<unsigned char>(txLine[txIndex++]) << 1) | (1u << 9);
    }
    pinWrite(gpioA, txPin, (txFrame & 1u) != 0);
    txFrame >>= 1;
    reg(txCompare) = static_cast<std::uint16_t>(scheduled + bitTicks);
}

void timerInterrupt() {
    const auto pending = reg(timerFlags) & reg(timerEnable) & (rxEvent | txEvent);
    reg(timerFlags) = ~pending;
    if (pending & rxEvent) sampleReceive();
    if (pending & txEvent) sampleTransmit();
}

void startTransmit(unsigned length) {
    // RX and TX share the timer's interrupt-enable register.
    std::uint32_t primask;
    asm volatile("mrs %0, primask\ncpsid i" : "=r"(primask) :: "memory");
    txInterrupted = false;
    std::atomic_signal_fence(std::memory_order_release);
    txLength = length;
    reg(txCompare) = static_cast<std::uint16_t>(reg(timerCounter) + bitTicks);
    reg(timerFlags) = ~txEvent;
    reg(timerEnable) |= txEvent;
    asm volatile("msr primask, %0" :: "r"(primask) : "memory");
}

void consumeInput(std::uint32_t now) {
    if (now - lastReceiveAt >= 2000) {
        pendingLength = 0;
        discardMessage = false;
    }
    if (rxOverflow) {
        rxOverflow = false;
        rxTail = rxHead;
        pendingLength = 0;
        discardMessage = true;
        lastReceiveAt = now;
    }
    // Bound the work per loop independently of the serial input rate.
    for (unsigned count = 0; count < 128 && rxTail != rxHead; ++count) {
        std::atomic_signal_fence(std::memory_order_acquire);
        const auto value = rxBytes[rxTail];
        std::atomic_signal_fence(std::memory_order_release);
        rxTail = (rxTail + 1) % rxCapacity;
        lastReceiveAt = now;
        if (value == '\n' || value == '\r') {
            if (!discardMessage && pendingLength) {
                pendingMessage[pendingLength] = '\0';
                std::memcpy(messages[nextMessage], pendingMessage, pendingLength + 1);
                nextMessage = (nextMessage + 1) % historyCapacity;
                if (storedMessages < historyCapacity) ++storedMessages;
                messagesChanged = true;
            }
            pendingLength = 0;
            discardMessage = false;
        } else if (value == 0) {
            discardMessage = true;
        } else if (!discardMessage && pendingLength < messageCapacity) {
            if (value >= ' ' && value <= '~') pendingMessage[pendingLength++] = static_cast<char>(value);
            else if (value == '\t') pendingMessage[pendingLength++] = ' ';
        }
    }
}

void decimal(char (&buffer)[16], int tenths) {
    const auto magnitude = tenths < 0 ? -tenths : tenths;
    lv_snprintf(buffer, sizeof buffer, "%s%d.%d", tenths < 0 ? "-" : "", magnitude / 10, magnitude % 10);
}

int driveValue(VentTarget target) {
    if (target == VentTarget::open) return 1;
    return target == VentTarget::closed ? -1 : 0;
}

void releaseDebugPins() {
    // SWJ_CFG is write-only, so preserve only the other fields on a read-modify-write.
    reg(afioConfig) = (reg(afioConfig) & ~(7u << 24)) | (4u << 24);
    asm volatile("dsb" ::: "memory");
}

bool checkTx() {
    pinWrite(gpioA, txPin, true);
    pinMode(gpioA, txPin, 0x2); // PA14 / CLK, 3.3 V push-pull.
    bool matches = true;
    for (const bool high : {false, true}) {
        pinWrite(gpioA, txPin, high);
        delayMicroseconds(20);
        if (pinRead(gpioA, txPin) != high) matches = false;
    }
    return matches;
}

void enableIrq(unsigned irq) {
    constexpr std::uint32_t priority = 0x20u; // A short edge ISR can preempt SysTick/STEP.
    auto& priorities = reg(0xe000e400u + (irq & ~3u));
    const unsigned shift = (irq % 4) * 8;
    priorities = (priorities & ~(0xffu << shift)) | (priority << shift);
    reg(0xe000e280u + (irq / 32) * 4) = 1u << (irq % 32);
    reg(0xe000e100u + (irq / 32) * 4) = 1u << (irq % 32);
}
}  // namespace

void preparePins() {
    reg(rcu + 0x18) |= afioAndGpioA;
    const auto enabledClocks = reg(rcu + 0x18);
    static_cast<void>(enabledClocks);
    releaseDebugPins();
    txUsable = checkTx();
    if (!txUsable) {
        // Clear loader state before the other GPIOA drivers start.
        reg(rcu + 0x0c) |= afioAndGpioA;
        reg(rcu + 0x0c) &= ~afioAndGpioA;
        asm volatile("dsb" ::: "memory");
        releaseDebugPins();
        txUsable = checkTx();
    }
    if (!txUsable) pinMode(gpioA, txPin, 0x4);
    pinWrite(gpioA, rxPin, true);
    pinMode(gpioA, rxPin, 0x8); // PA13 / DIO, input with pull-up.
}

void initialize() {
    reg(rcu + 0x1c) |= 1u; // TIMER1 clock.
    reg(rcu + 0x10) |= 1u;
    reg(rcu + 0x10) &= ~1u;
    // The APB1 timer clock equals the core clock in the supported board profiles.
    bitTicks = (coreClockHz() + baud / 2) / baud;
    reg(timer + 0x2c) = 0xffff;
    reg(timer + 0x18) = 0;    // CH0 and CH1 output compare in timing mode.
    reg(timer + 0x20) = 0x11; // Neither channel is routed to a pin.
    reg(timer + 0x14) = 1;
    reg(timerFlags) = 0;
    reg(timerEnable) = 0;
    reg(timer) = 1;

    reg(exti) &= ~extiGroup;      // The application uses only EXTI13 in the shared IRQ.
    reg(afioExti) &= ~(0xfu << 4); // EXTI13 maps to PA13.
    reg(exti + 4) &= ~rxLine;      // No event output.
    reg(exti + 8) &= ~rxLine;      // No rising-edge interrupt.
    reg(exti + 0x0c) |= rxLine;
    reg(exti + 0x14) = rxLine;
    enableIrq(timerIrq);
    enableIrq(extiIrq);
    reg(exti) |= rxLine;
    lastReportAt = milliseconds();
}

void update(std::uint32_t now, const Sample& sample) {
    consumeInput(now);
    if (!txUsable) return;
    const auto interval = now - lastReportAt;
    if (interval < 1000 || txLength) return;
    const auto& outputs = sample.outputs;
    const auto pulses = outputs.fanCaptures - lastFanCaptures;
    lastFanCaptures = outputs.fanCaptures;
    lastReportAt = now;

    char chamber[16], heater[16], humidity[16], fanHz[16];
    const bool humidityValid = sample.humidityTenths >= 0;
    decimal(chamber, sample.chamberValid ? sample.chamberHundredths / 10 : 0);
    decimal(heater, sample.heaterValid ? sample.heaterHundredths / 10 : 0);
    decimal(humidity, humidityValid ? sample.humidityTenths : 0);
    decimal(fanHz, static_cast<int>((pulses * 10000u + interval / 2) / interval));
    const auto rpm = (pulses * (60000u / fanPulsesPerRevolution) + interval / 2) / interval;
    const int length = lv_snprintf(txLine, sizeof txLine,
        "%schamber_C:%s,heater_C:%s,rh_pct:%s,lid_open:%u,fan_rpm_est:%lu,fan_fg_Hz:%s,fan_pwm_pct:%u,heat_on:%u,"
        "exhaust_closed:%u,exhaust_drive:%d,exhaust_fault:%u,inlet_closed:%u,inlet_drive:%d,inlet_fault:%u,"
        "chamber_valid:%u,heater_valid:%u,rh_valid:%u,ms:%lu,target_C:%u,phase:%u,at_temp_s:%u,heat_ticks:%lu\r\n",
        txInterrupted ? "\r\n" : "", chamber, heater, humidity, static_cast<unsigned>(sample.lidOpen),
        static_cast<unsigned long>(rpm), fanHz, outputs.fanDuty, static_cast<unsigned>(outputs.heaterOn),
        static_cast<unsigned>(outputs.vents.exhaustClosed), driveValue(outputs.exhaustDrive), outputs.vents.faultMask & 1u,
        static_cast<unsigned>(outputs.vents.inletClosed), driveValue(outputs.inletDrive), (outputs.vents.faultMask >> 1) & 1u,
        static_cast<unsigned>(sample.chamberValid), static_cast<unsigned>(sample.heaterValid), static_cast<unsigned>(humidityValid),
        static_cast<unsigned long>(now), sample.targetC, static_cast<unsigned>(sample.phase), sample.effectiveSeconds,
        static_cast<unsigned long>(outputs.heaterOnTicks));
    if (length > 0 && static_cast<unsigned>(length) < sizeof txLine) {
        startTransmit(static_cast<unsigned>(length));
    }
}

unsigned messageCount() { return storedMessages; }

const char* message(unsigned index) {
    return messages[(nextMessage + historyCapacity - storedMessages + index) % historyCapacity];
}

bool takeMessagesChanged() {
    const bool changed = messagesChanged;
    messagesChanged = false;
    return changed;
}

}  // namespace h1::cold::uart

extern "C" void UartTimer_Handler() {
    h1::cold::uart::timerInterrupt();
}

extern "C" void UartRxEdge_Handler() {
    h1::cold::uart::receiveStart();
}
