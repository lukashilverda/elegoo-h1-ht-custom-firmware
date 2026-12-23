#include "storage.hpp"

namespace h1::cold {

namespace {
using namespace journalFlash;
constexpr std::uint32_t oldSignature = 0x48435431;
constexpr std::uint32_t extendedSignature = 0x48435432;
constexpr std::uint32_t prePowerOnConfigSignature = 0x48435433;
constexpr std::uint32_t previousConfigSignature = 0x48435434;
constexpr std::uint32_t configSignature = 0x48435435;
constexpr std::uint32_t checkpointSignature = 0x48434333;
constexpr std::uint32_t erased = 0xffffffffu;
// Flagged totals encode measured seconds for ordinary, unextended profiles.
constexpr std::uint32_t exposureFlag = 1u << 31;
constexpr std::uint32_t powerOnBlockedFlag = 1u << 30;
static_assert(maxTimedSeconds < powerOnBlockedFlag);
// Volume occupies bits 16..22 (0..100). Earlier records always cleared bit 23.
constexpr unsigned continuousRotation = 1u << 23;
// Earlier configuration records leave the reminder enabled.
constexpr unsigned skipFilamentReminder = 1u << 16;
// Zero in the spare bits preserves the settings of earlier firmware.
constexpr unsigned rotationSpeedShift = 17;
constexpr unsigned rotationRunsShift = 19;
// Extra bits in the program-options word were zero in Beta 0.19.
constexpr unsigned precisionHeatFlag = 1u << 22;
constexpr unsigned customHoldHighBit = 1u << 23;
constexpr unsigned fastRotationFlag = 1u << 24;
constexpr unsigned extraSpeedShift = 25;
// The theme takes bits 28-29; older firmware leaves them zero, the default look.
constexpr unsigned themeShift = 28;
constexpr unsigned checkpointWords = 4;
constexpr unsigned fullWords = 80;
constexpr unsigned payloadAt = 5;
constexpr unsigned prePowerOnConfigWords = 2 + savedProfileCount * 5 + FaultHistory::capacity;
constexpr unsigned configWords = prePowerOnConfigWords + 2;
using Payload = std::array<std::uint32_t, configWords>;
static_assert(payloadAt + configWords <= fullWords && fullWords % checkpointWords == 0);

std::uint32_t updateCrc(std::uint32_t crc, std::uint32_t word) {
    crc ^= word;
    for (unsigned i = 0; i < 32; ++i) {
        crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
    }
    return crc;
}

std::uint32_t stateCrc(std::uint32_t sequence, unsigned seconds, unsigned total) {
    return updateCrc(updateCrc(updateCrc(erased, sequence), seconds), total);
}

std::uint32_t fullCrc(std::uint32_t sequence, unsigned seconds, unsigned total, const Payload& data, unsigned words) {
    auto crc = stateCrc(sequence, seconds, total);
    for (unsigned i = 0; i < words; ++i) crc = updateCrc(crc, data[i]);
    return ~crc;
}

Payload pack(const Settings& s, const FaultHistory& faults) {
    Payload data{};
    // Bit 11 held the experimental temperature unlock in older firmware.
    data[0] = s.profile | (s.fahrenheit ? 1u << 8 : 0u) | (s.rotation != Rotation::off ? 1u << 9 : 0u) |
              (s.lidDetection ? 1u << 10 : 0u) |
              (s.rotation == Rotation::continuous ? continuousRotation : 0u) |
              (s.soundMask << 12) | (s.volume << 16) | (s.displayTimeout << 24);
    data[1] = s.customTemperature | ((s.customMinutes / customTimeStepMinutes) << 8) |
              (s.customHumidity << 16) | (s.uartEnabled ? 1u << 24 : 0u) |
              ((s.customHumidityHoldMinutes / customTimeStepMinutes) << 25);
    unsigned at = 2;
    for (const auto& item : s.filaments) {
        for (unsigned i = 0; i < profileNameLength; i += 4) {
            std::uint32_t word = 0;
            for (unsigned j = 0; j < 4; ++j) word |= std::uint32_t(std::uint8_t(item.name[i + j])) << (j * 8);
            data[at++] = word;
        }
        data[at++] = item.temperature | ((item.minutes / customTimeStepMinutes) << 8) | (item.humidity << 16) |
                     ((item.humidityHoldMinutes / customTimeStepMinutes) << 24);
    }
    for (auto entry : faults.entries) data[at++] = entry;
    // Keep the legacy speed at 100% for older firmware when using the extended range.
    const auto speed = s.rotationSpeed < maxRotationSpeed ? (maxRotationSpeed - s.rotationSpeed) / rotationSpeedStep : 0;
    const auto extra = s.rotationSpeed > maxRotationSpeed ? (s.rotationSpeed - maxRotationSpeed) / rotationSpeedStep : 0;
    const auto runs = s.rotationRuns == defaultRotationRuns ? 0u : s.rotationRuns;
    data[at++] = s.powerOnProfile | (s.lastProgram.profile << 8) |
                 (s.filamentReminder ? 0u : skipFilamentReminder) |
                 (speed << rotationSpeedShift) | (runs << rotationRunsShift) |
                 (s.precisionHeat ? precisionHeatFlag : 0u) |
                 (s.fastRotation ? fastRotationFlag : 0u) | (extra << extraSpeedShift) | (s.theme << themeShift) |
                 (s.customHumidityHoldMinutes / customTimeStepMinutes >= 128 ? customHoldHighBit : 0u);
    data[at] = s.lastProgram.temperature | ((s.lastProgram.minutes / customTimeStepMinutes) << 8) |
               (s.lastProgram.humidity << 16) | ((s.lastProgram.humidityHoldMinutes / customTimeStepMinutes) << 24);
    return data;
}

Settings unpack(const Payload& data, FaultHistory& faults, bool powerOnSettings, bool humidityHoldSettings) {
    Settings s;
    s.profile = data[0] & 0xff;
    s.fahrenheit = data[0] & (1u << 8);
    s.rotation = data[0] & (1u << 9) ? Rotation::interval : Rotation::off;
    if (data[0] & continuousRotation) s.rotation = Rotation::continuous;
    s.lidDetection = data[0] & (1u << 10);
    s.highTemperature = data[0] & (1u << 11); // Used only to interpret older cycle records.
    s.soundMask = (data[0] >> 12) & 0xf;
    s.volume = (data[0] >> 16) & 0x7f;
    s.displayTimeout = data[0] >> 24;
    s.customTemperature = data[1] & 0xff;
    s.customMinutes = ((data[1] >> 8) & 0xff) * customTimeStepMinutes;
    s.customHumidity = (data[1] >> 16) & 0xff;
    s.uartEnabled = data[1] & (1u << 24);
    // Older records use the same fields for time at temperature, so start with early stop off.
    if (humidityHoldSettings) s.customHumidityHoldMinutes = (data[1] >> 25) * customTimeStepMinutes;
    unsigned at = 2;
    for (auto& item : s.filaments) {
        for (unsigned i = 0; i < profileNameLength; i += 4) {
            const auto word = data[at++];
            for (unsigned j = 0; j < 4; ++j) item.name[i + j] = static_cast<char>((word >> (j * 8)) & 0xff);
        }
        const auto program = data[at++];
        item.temperature = program & 0xff;
        item.minutes = ((program >> 8) & 0xff) * customTimeStepMinutes;
        item.humidity = (program >> 16) & 0xff;
        if (humidityHoldSettings) item.humidityHoldMinutes = (program >> 24) * customTimeStepMinutes;
    }
    for (auto& entry : faults.entries) entry = data[at++];
    if (powerOnSettings) {
        const auto profiles = data[at++];
        const auto program = data[at];
        s.powerOnProfile = profiles & 0xff;
        if (humidityHoldSettings) {
            s.precisionHeat = (profiles & precisionHeatFlag) != 0;
            s.fastRotation = (profiles & fastRotationFlag) != 0;
            const auto theme = (profiles >> themeShift) & 3u;
            s.theme = theme < themeCount ? theme : 0u;
            if (profiles & customHoldHighBit) s.customHumidityHoldMinutes += 128 * customTimeStepMinutes;
        }
        s.filamentReminder = !(profiles & skipFilamentReminder);
        s.rotationSpeed = maxRotationSpeed - ((profiles >> rotationSpeedShift) & 3u) * rotationSpeedStep;
        if (s.fastRotation) s.rotationSpeed += ((profiles >> extraSpeedShift) & 7u) * rotationSpeedStep;
        const auto runs = (profiles >> rotationRunsShift) & 7u;
        if (runs) s.rotationRuns = runs;
        s.lastProgram = {program & 0xff, ((program >> 8) & 0xff) * customTimeStepMinutes,
                         (program >> 16) & 0xff, humidityHoldSettings ? (program >> 24) * customTimeStepMinutes : 0,
                         (profiles >> 8) & 0xff};
    }
    return s;
}

void readTotal(SavedCycle& cycle, std::uint32_t stored) {
    cycle.powerOnBlocked = (stored & powerOnBlockedFlag) != 0;
    stored &= ~powerOnBlockedFlag;
    cycle.effectiveSeconds = (stored & exposureFlag) ? stored & ~exposureFlag : 0;
    cycle.totalSeconds = (stored & exposureFlag) ? cycle.settings.durationSeconds() : stored;
}

bool validTimes(const SavedCycle& cycle) {
    if (!cycle.seconds) return !cycle.totalSeconds && !cycle.effectiveSeconds;
    const auto base = cycle.settings.durationSeconds();
    return cycle.seconds <= cycle.totalSeconds && cycle.effectiveSeconds <= cycle.totalSeconds - cycle.seconds &&
           cycle.totalSeconds >= base &&
           cycle.totalSeconds <= maxTimedSeconds &&
           (!cycle.settings.humidityTarget() || cycle.totalSeconds == base);
}

bool readLegacy(unsigned word, std::uint32_t header, std::uint32_t sequence, SavedCycle& cycle) {
    const auto payload = read(word + 2);
    auto crc = updateCrc(updateCrc(erased, sequence), payload);
    if (header == extendedSignature) crc = updateCrc(crc, header);
    if (~crc != read(word + 3) || (payload & 0xf) > customProfile) return false;

    auto& s = cycle.settings;
    s.profile = payload & 0xf;
    s.fahrenheit = payload & 0x10;
    s.rotation = payload & 0x20 ? Rotation::interval : Rotation::off;
    s.lidDetection = payload & 0x40;
    // The previous switch muted startup/session sounds while faults still sounded.
    s.soundMask = payload & 0x80 ? allSounds : soundError;
    const auto custom = (payload >> 24) | (header == extendedSignature ? 0x100u : 0u);
    if (custom) {
        constexpr unsigned legacyTimeSlots = 24; // Fixed by the original on-flash format.
        const auto index = custom - 1;
        s.customTemperature = customTemperatureMin + (index / legacyTimeSlots) * customTemperatureStep;
        s.customMinutes = (index % legacyTimeSlots + 1) * customTimeStepMinutes;
    }
    if (s.customTemperature > maxDryingTemperature) return false;
    cycle.seconds = (payload >> 8) & 0xffffu;
    if (cycle.seconds && s.custom() && s.customTemperature > regularTemperatureLimit) cycle.seconds = 0;
    cycle.totalSeconds = cycle.seconds ? s.durationSeconds() : 0;
    return s.valid() && validTimes(cycle);
}

bool blank(unsigned begin, unsigned end) {
    for (unsigned i = begin; i < end; ++i) {
        if (read(i) != erased) return false;
    }
    return true;
}

unsigned findSpace(unsigned word, unsigned end, unsigned count) {
    while (word + count <= end) {
        if (blank(word, word + count)) return word;
        word += checkpointWords;
    }
    return end;
}
}

unsigned FaultHistory::size() const {
    unsigned n = 0;
    while (n < capacity && entries[n]) ++n;
    return n;
}

void FaultHistory::add(Notice notice, int temperature) {
    for (unsigned i = capacity - 1; i > 0; --i) entries[i] = entries[i - 1];
    entries[0] = (std::uint32_t(std::uint16_t(temperature)) << 8) | static_cast<unsigned>(notice);
}

Notice FaultHistory::code(unsigned index) const {
    return static_cast<Notice>(entries[index] & 0xff);
}

int FaultHistory::heaterTenths(unsigned index) const {
    const auto raw = static_cast<int>((entries[index] >> 8) & 0xffff);
    return raw > 32767 ? raw - 65536 : raw;
}

SavedCycle Journal::load() {
    *this = {};
    SavedCycle result{};
    for (unsigned page = 0; page < 2; ++page) {
        const auto end = (page + 1) * pageWords;
        bool config = false;
        std::uint32_t configSequence = 0;
        unsigned configWord = 0;
        unsigned used = page * pageWords;
        for (unsigned word = used; word < end; word += checkpointWords) {
            if (!blank(word, word + checkpointWords)) used = word + checkpointWords;
            const auto header = read(word);
            if (header == checkpointSignature && config) {
                if (page != page_ || configSequence != sequence_ || configWord != fullAt_) continue;
                auto checkpoint = result;
                checkpoint.seconds = read(word + 1);
                const auto stored = read(word + 2);
                readTotal(checkpoint, stored);
                if (validTimes(checkpoint) &&
                    read(word + 3) == ~stateCrc(configSequence, checkpoint.seconds, stored)) {
                    result = checkpoint;
                }
                continue;
            }
            const bool currentConfig = header == configSignature;
            const bool powerOnSettings = currentConfig || header == previousConfigSignature;
            const bool fullConfig = powerOnSettings || header == prePowerOnConfigSignature;
            if (header != oldSignature && header != extendedSignature && !fullConfig) continue;
            const auto sequence = read(word + 1);
            const auto difference = sequence - sequence_;
            SavedCycle cycle{};
            FaultHistory events{};
            if (fullConfig) {
                if (word + fullWords > end) continue;
                Payload data{};
                const auto words = powerOnSettings ? configWords : prePowerOnConfigWords;
                for (unsigned i = 0; i < words; ++i) data[i] = read(word + payloadAt + i);
                cycle.seconds = read(word + 2);
                const auto stored = read(word + 3);
                if (read(word + 4) != fullCrc(sequence, cycle.seconds, stored, data, words)) continue;
                cycle.settings = unpack(data, events, powerOnSettings, currentConfig);
                if (!cycle.settings.valid()) continue;
                readTotal(cycle, stored);
                if (!validTimes(cycle)) continue;
                config = true;
                configSequence = sequence;
                configWord = word;
                used = word + fullWords;
            } else if (!readLegacy(word, header, sequence, cycle)) {
                continue;
            }

            if (!found_ || (difference > 0 && difference < 0x80000000u)) {
                page_ = page;
                fullAt_ = word;
                sequence_ = sequence;
                found_ = true;
                haveConfiguration_ = currentConfig;
                result = cycle;
                faults_ = events;
            }
            if (fullConfig) word += fullWords - checkpointWords;
        }
        if (page == page_) next_ = used;
    }
    // Exposure at an experimental setpoint cannot qualify a cycle resumed at 85 °C.
    if (result.settings.targetCelsius() > regularTemperatureLimit ||
        result.settings.lastProgram.temperature > regularTemperatureLimit) {
        result.effectiveSeconds = 0;
    }
    result.settings.setHighTemperature(false);
    return result;
}

bool Journal::save(SavedCycle cycle, const FaultHistory& faults) {
    if (!cycle.settings.valid()) return false;
    if (cycle.seconds && !cycle.totalSeconds) cycle.totalSeconds = cycle.settings.durationSeconds();
    if (!validTimes(cycle)) return false;
    const auto data = pack(cycle.settings, faults);
    bool same = haveConfiguration_;
    for (unsigned i = 0; same && i < data.size(); ++i) same = read(fullAt_ + payloadAt + i) == data[i];

    const auto end = (page_ + 1) * pageWords;
    auto count = same ? checkpointWords : fullWords;
    auto word = findSpace(next_, end, count);
    if (word == end) {
        const auto other = 1u - page_;
        word = other * pageWords;
        if (!standbyErased_ && !blank(word, word + pageWords) && !erase(other)) return false;
        standbyErased_ = false;
        count = fullWords;
        same = false;
    }

    auto stored = cycle.effectiveSeconds && cycle.totalSeconds == cycle.settings.durationSeconds()
        ? exposureFlag | cycle.effectiveSeconds : cycle.totalSeconds;
    if (cycle.powerOnBlocked) stored |= powerOnBlockedFlag;
    bool committed;
    if (same) {
        committed = program(word + 1, cycle.seconds) && program(word + 2, stored) &&
                    program(word + 3, ~stateCrc(sequence_, cycle.seconds, stored)) &&
                    program(word, checkpointSignature);
    } else {
        const auto sequence = sequence_ + 1;
        for (unsigned i = 0; i < data.size(); ++i) {
            if (!program(word + payloadAt + i, data[i])) return false;
        }
        committed = program(word + 1, sequence) && program(word + 2, cycle.seconds) &&
                    program(word + 3, stored) &&
                    program(word + 4, fullCrc(sequence, cycle.seconds, stored, data, configWords)) &&
                    program(word, configSignature);
        if (committed) {
            fullAt_ = word;
            sequence_ = sequence;
            haveConfiguration_ = true;
            faults_ = faults;
        }
    }
    if (!committed) return false;
    page_ = word / pageWords;
    next_ = word + count;
    found_ = true;
    return true;
}

bool Journal::canSaveWithoutErase() const {
    if (findSpace(next_, (page_ + 1) * pageWords, fullWords) < (page_ + 1) * pageWords) return true;
    const auto standby = (1u - page_) * pageWords;
    return standbyErased_ || blank(standby, standby + pageWords);
}

bool Journal::needsPreparation() const {
    return found_ && !standbyErased_ && (page_ + 1) * pageWords - next_ < fullWords + 8 * checkpointWords;
}

bool Journal::prepareNextPage() {
    if (!found_) return true;
    const auto other = 1u - page_;
    const auto start = other * pageWords;
    standbyErased_ = blank(start, start + pageWords) || erase(other);
    return standbyErased_;
}

}  // namespace h1::cold
