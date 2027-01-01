"""Run the update binary with modeled GD32 peripherals on a Cortex-M4."""

import argparse
import struct
import subprocess
import zlib
from pathlib import Path

from unicorn import (
    UC_ARCH_ARM, UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UC_MODE_MCLASS, UC_MODE_THUMB, Uc
)
from unicorn.arm_const import (
    UC_CPU_ARM_CORTEX_M4, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1,
    UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP,
)

FLASH = 0x08008000
JOURNAL = 0x08047000
RETURN = 0x0807FFF0
PA, PB, PC = 0x40010800, 0x40010C00, 0x40011000
ADC = 0x40012400
RCU = 0x40021000
PMU = 0x40007000
WATCHDOG = 0x40003000
FMC_KEY, FMC_STATUS, FMC_CTL, FMC_ADDR = (0x40022004, 0x4002200C, 0x40022010, 0x40022014)
LCD_CMD, LCD_DATA = 0x60000000, 0x60020000
FAN_FLAGS, FAN_COMPARE = 0x40012C10, 0x40012C34
STEP_TIMER = 0x40000C00
BUZZ_TIMER = 0x40001000
BUZZ_PIN = 1 << 10
BOOT_NOTES = [960, 960]
NORMAL_PWM, WARMUP_PWM = 4320, 3840
LID_OPEN = 1 << 2
MOTOR_DISABLED, MOTOR_DIRECTION, MOTOR_STEP = 1 << 1, 1 << 2, 1 << 3
VENT_READY, VENT_MASK = 1 << 11, 0x3C0
VENT_CLOSE, VENT_OPEN = (1 << 6) | (1 << 9), (1 << 7) | (1 << 8)
I2C_PINS = (3 << 6) | (3 << 10)


class Board:
    def __init__(self, image, nm, pll=True, crystal=True, high_drive=True):
        self.image = image.read_bytes()
        lines = subprocess.check_output([nm, "-Cn", str(image.with_suffix(".elf"))], text=True)
        self.symbols = {}
        for line in lines.splitlines():
            fields = line.split(maxsplit=2)
            if len(fields) == 3:
                self.symbols[fields[2]] = int(fields[0], 16)
        assert self.symbols["_settings_start"] == JOURNAL
        self.cpu = Uc(UC_ARCH_ARM, UC_MODE_MCLASS | UC_MODE_THUMB)
        self.cpu.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M4)
        for base, size in (
            (FLASH, 0x78000), (0x20000000, 0x10000), (0x40000000, 0x40000),
            (0xE0001000, 0x1000), (0xE000E000, 0x1000), (0xA0000000, 0x1000),
            (LCD_CMD, 0x1000), (LCD_DATA, 0x1000),
        ):
            self.cpu.mem_map(base, size)
        self.cpu.mem_write(FLASH, self.image)
        self.cpu.mem_write(JOURNAL, b"\xff" * 4096)
        self.cpu.reg_write(UC_ARM_REG_SP, 0x2000FFF8)
        self.write(RCU, 3)
        self.write(FMC_CTL, 1 << 7)
        self.pll = pll
        self.crystal = crystal
        self.high_drive = high_drive
        self.key_received = False
        self.heater_clears = 0
        self.heating = False
        self.heat_enabled_by_test = False
        self.watchdog_started = False
        self.flushes = 0
        self.expected_label = None
        self.saw_screen_label = False
        self.booting = False
        self.lcd_commands = []
        self.lcd_pixels = []
        self.ticks = self.symbols["(anonymous namespace)::ticks"]
        self.delay = self.symbols["h1::board::delay(unsigned long)"]
        self.delay_us = self.symbols["h1::board::delayMicroseconds(unsigned long)"]
        self.flush = next(addr for name, addr in self.symbols.items()
                          if name.startswith("h1::cold::(anonymous namespace)::flush("))
        self.set_label = self.symbols["lv_label_set_text"]
        self.has_real_inputs = False
        self.started_heating_at = None
        self.lid_cutoff_verified = False
        self.expect_fault = False
        self.cut_heating_after = 570
        self.buzzer_notes = []
        self.warning_at = None
        self.home_at = None
        self.touch_home_used = False
        self.touch_warning_used = False
        self.i2c_slaves = []
        for begin, end in ((PA, PC + 0x14), (FMC_KEY, FMC_ADDR), (WATCHDOG, WATCHDOG),
                           (FLASH, 0x0807ffff)):
            self.cpu.hook_add(UC_HOOK_MEM_WRITE, self.mmio_write, begin=begin, end=end)
        for address in (self.delay, self.delay_us, self.flush, self.set_label, self.symbols["Default_Handler"]):
            self.cpu.hook_add(UC_HOOK_CODE, self.execute_hook, begin=address, end=address)
        for begin, end in ((FMC_STATUS, FMC_STATUS), (ADC, ADC + 8), (RCU, RCU + 0x24), (PMU + 4, PMU + 4),
                           (PB + 8, PB + 8)):
            self.cpu.hook_add(UC_HOOK_MEM_READ, self.mmio_read, begin=begin, end=end)

    def read(self, address):
        return struct.unpack("<I", self.cpu.mem_read(address, 4))[0]

    def write(self, address, value):
        self.cpu.mem_write(address, struct.pack("<I", value))

    def mmio_write(self, _cpu, _access, address, size, value, _user):
        if address == PB + 0x10 and value & 2:
            assert self.heat_enabled_by_test, "Unexpected PB1 high"
            self.heating = True
            if self.has_real_inputs and self.started_heating_at is None:
                self.started_heating_at = self.read(self.ticks)
        if address == PB + 0x14 and value & 2:
            self.heater_clears += 1
            self.heating = False
        if address == WATCHDOG and value == 0xcccc:
            self.watchdog_started = True
        if address in (PA + 0x10, PA + 0x14):
            output = self.read(PA + 0x0c)
            self.write(PA + 0x0c, output | value if address == PA + 0x10 else output & ~value)
        if address in (PB + 0x10, PB + 0x14):
            old = self.read(PB + 0x0c)
            output = old | value if address == PB + 0x10 else old & ~value
            self.write(PB + 0x0c, output)
            for slave in self.i2c_slaves:
                if (old ^ output) & (slave.scl_pin | slave.sda_pin):
                    slave.drive(output)
        if address in (PC + 0x10, PC + 0x14):
            output = self.read(PC + 0x0c)
            level = output | value if address == PC + 0x10 else output & ~value
            assert level & 0xC0 != 0xC0 and level & 0x300 != 0x300
            self.write(PC + 0x0c, level)
        if address == FMC_KEY:
            if self.key_received and value == 0xCDEF89AB:
                self.write(FMC_CTL, self.read(FMC_CTL) & ~(1 << 7))
            self.key_received = value == 0x45670123
        elif address == FMC_STATUS:
            assert value == 0x34
        elif address == FMC_CTL and value & (1 << 6):
            page = self.read(FMC_ADDR)
            assert value == 0x42 and page in (JOURNAL, JOURNAL + 2048)
            self.cpu.mem_write(page, b"\xff" * 2048)
        elif FLASH <= address < 0x08080000:
            assert JOURNAL <= address < JOURNAL + 4096 and size == 4
            assert self.read(FMC_CTL) == 1 and self.read(address) == 0xffffffff

    def execute_hook(self, cpu, address, _size, _user):
        if address == self.delay:
            now = self.read(self.ticks) + cpu.reg_read(UC_ARM_REG_R0)
            self.write(self.ticks, now)
            if self.has_real_inputs and self.watchdog_started:
                if self.started_heating_at is not None and now - self.started_heating_at >= self.cut_heating_after:
                    if self.expect_fault:
                        if self.saw_screen_label and len(self.buzzer_notes) >= (12 if self.expected_label == b'P02' else 6):
                            assert not self.heating
                            cpu.emu_stop()
                            return
                    else:
                        self.heat_enabled_by_test = False
                        self.write(PA + 8, LID_OPEN)
                        if not self.heating:
                            self.lid_cutoff_verified = True
                            cpu.emu_stop()
                            return
                if self.read(FAN_COMPARE):
                    self.write(FAN_FLAGS, 4)
                cpu.reg_write(UC_ARM_REG_R0, now)
                cpu.reg_write(UC_ARM_REG_PC, self.symbols["firmwareTick"] | 1)
            else:
                cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))
        elif address == self.delay_us:
            cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))
        elif address == self.set_label:
            pointer = cpu.reg_read(UC_ARM_REG_R1)
            if not pointer:
                return
            if self.expected_label and cpu.mem_read(pointer, len(self.expected_label)) == self.expected_label:
                self.saw_screen_label = True
            if self.has_real_inputs:
                if cpu.mem_read(pointer, 9) == b"Set temp\0":
                    self.home_at = self.read(self.ticks)
                if cpu.mem_read(pointer, 17) == b"Before you start\0":
                    self.warning_at = self.read(self.ticks)
        elif address == self.flush:
            self.flushes += 1
            if self.saw_screen_label and not self.has_real_inputs:
                cpu.emu_stop()
        elif self.booting:
            raise AssertionError("Entered default exception handler during boot")

    def mmio_read(self, _cpu, _access, address, _size, _value, _user):
        if address == PB + 8:
            levels = self.read(PB + 0x0c) & I2C_PINS
            for slave in self.i2c_slaves:
                if slave.clock_stuck:
                    levels &= ~slave.scl_pin
                if slave.pull_data_low:
                    levels &= ~slave.sda_pin
            self.write(address, (self.read(address) & ~I2C_PINS) | levels)
            return
        if address == FMC_STATUS:
            self.write(FMC_STATUS, 0)
            return
        if address == RCU:
            control = self.read(RCU)
            pll_stable = (1 << 25) if self.pll and control & (1 << 24) else 0
            crystal_stable = (1 << 17) if self.crystal and control & (1 << 16) else 0
            self.write(RCU, (control & ~((1 << 25) | (1 << 17))) | pll_stable | crystal_stable | 2)
            return
        if address == RCU + 4:
            config = self.read(RCU + 4)
            self.write(RCU + 4, (config & ~0x0c) | ((config & 3) << 2))
            return
        if address == RCU + 0x24:
            self.write(address, self.read(address) | 2)
            return
        if address == PMU + 4:
            self.write(address, self.read(PMU) & (3 << 16) if self.high_drive else 0)
            return
        if address not in (ADC, ADC + 8):
            return
        adc_control = self.read(ADC + 8)
        if adc_control & (3 << 2):
            self.write(ADC + 8, adc_control & ~(3 << 2))
        if adc_control & (1 << 22):
            self.write(ADC + 8, adc_control & ~(1 << 22))
            self.write(ADC, 1 << 1)
            self.write(ADC + 0x4C, 3908)

    def call(self, name, *arguments, timeout=1_000_000):
        for register, argument in zip((UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3), arguments):
            self.cpu.reg_write(register, argument)
        # Reserve an 8-byte aligned frame below SP for stacked arguments, as a caller would.
        stack = self.cpu.reg_read(UC_ARM_REG_SP)
        frame = (4 * len(arguments[4:]) + 7) & ~7
        self.cpu.reg_write(UC_ARM_REG_SP, stack - frame)
        for i, argument in enumerate(arguments[4:]):
            self.write(stack - frame + 4 * i, argument)
        self.cpu.reg_write(UC_ARM_REG_LR, RETURN | 1)
        self.cpu.emu_start(self.symbols[name] | 1, RETURN, timeout=timeout)
        assert self.cpu.reg_read(UC_ARM_REG_PC) == RETURN, name
        self.cpu.reg_write(UC_ARM_REG_SP, stack)
        return self.cpu.reg_read(UC_ARM_REG_R0)

    def hw(self, name, *arguments):
        return self.call("h1::cold::hardware::" + name, *arguments)

    def publish(self, now, vent=0, fan=False, motor=False, lid=True, restart=False, heat=0, warmup=False, vent_mask=3,
                diagnostic_heat=False, motor_speed=100, motor_reverse=False, motor_without_fan=False):
        # AAPCS packs these output fields into three register words.
        command = vent | (fan << 8) | (motor << 16) | (lid << 24)
        self.hw("publish(h1::cold::Outputs, unsigned long, bool, unsigned long, bool)",
                command, (vent_mask << 8) | (diagnostic_heat << 16) | (motor_speed << 24), int(motor_reverse) | (motor_without_fan << 8),
                now, restart, heat, warmup)

    def tick(self, now, fan_pulse=False):
        self.write(self.ticks, now)
        if fan_pulse:
            self.write(FAN_FLAGS, 4)
        self.hw("tick(unsigned long)", now)
        return self.read(PC + 0x0C)

    def step(self, at_ms=0, late_us=0):
        now = (self.read(STEP_TIMER + 0x34) + late_us) & 0xffff
        self.write(self.ticks, at_ms)
        self.write(STEP_TIMER + 0x24, now)
        self.write(STEP_TIMER + 0x10, 2)
        self.call("Timer4_Handler")
        return bool(self.read(PC + 0x0C) & MOTOR_STEP), (self.read(STEP_TIMER + 0x34) - now) & 0xffff

    def boot(self):
        stack, reset = struct.unpack_from("<II", self.image)
        self.cpu.reg_write(UC_ARM_REG_SP, stack)
        self.booting = True
        self.cpu.emu_start(reset, RETURN, timeout=15_000_000)

    def load_saved_cycle(self, payload, header=0x48435431):
        sequence = 1
        data = struct.pack("<II", sequence, payload)
        if header == 0x48435432:
            data += struct.pack("<I", header)
        checksum = zlib.crc32(data)
        self.cpu.mem_write(JOURNAL, struct.pack("<IIII", header, sequence, payload, checksum))

    def load_config(self, seconds, power_on=None, reminder=True, display_timeout=0, volume=100):
        sequence = 1
        total = 8 * 60 * 60 if seconds else 0
        program = 55 | (16 << 8)
        settings = [1 | (1 << 9) | (1 << 10) | (volume << 16) | (display_timeout << 24), program]
        settings += [0, 0, 0, 0, program] * 8 + [0] * 30
        header = 0x48435433
        if power_on is not None:
            header = 0x48435435
            settings += [power_on | (0xff << 8) | (0 if reminder else 1 << 16), 0]
        payload = struct.pack(f"<{len(settings)}I", *settings)
        checksum = zlib.crc32(struct.pack("<III", sequence, seconds, total) + payload)
        self.cpu.mem_write(JOURNAL, struct.pack("<IIIII", header, sequence, seconds, total, checksum) + payload)

    def capture_buzzer_notes(self):
        def capture_tone(cpu, _address, _size, _user):
            self.buzzer_notes.append(cpu.reg_read(UC_ARM_REG_R0))

        tone = self.symbols["h1::hal::buzzer::setTone(unsigned int)"]
        self.cpu.hook_add(UC_HOOK_CODE, capture_tone, begin=tone, end=tone)

    def start_control_scenario(self, fault=None, reminder=True):
        thermistor_samples = []

        def capture_thermistor_read(_cpu, _address, _size, _user):
            thermistor_samples.append(self.read(self.ticks))

        self.capture_buzzer_notes()
        if not reminder:
            self.load_config(0, power_on=0xff, reminder=False)
        if fault == "over_temperature":
            self.load_config(0, volume=0)  # All sound categories disabled, volume zero.
            self.expected_label = b"P02"
        elif fault == "sensor":
            self.load_saved_cycle(0x60)  # Idle, lid detection and rotation on, notifications off.
            self.expected_label = b"H01"
        if fault:
            self.expect_fault = True
            self.cut_heating_after = 135
        self.has_real_inputs = True
        self.heat_enabled_by_test = True
        self.write(PC + 8, VENT_READY | 1)
        self.write(PA + 8, 2)

        def sensor_callback(cpu, _address, _size, _user):
            fault_active = fault and self.started_heating_at is not None and (
                self.read(self.ticks) - self.started_heating_at >= self.cut_heating_after
            )
            if fault_active:
                self.heat_enabled_by_test = False
            if fault_active and fault == "sensor":
                cpu.reg_write(UC_ARM_REG_R0, 2)
            else:
                target = cpu.reg_read(UC_ARM_REG_R2)
                temp = 23.0
                if fault == "over_temperature":
                    temp = 101.0 if fault_active else 23.0
                self.cpu.mem_write(target, struct.pack("<Iff", 0, temp, 30.0))
                cpu.reg_write(UC_ARM_REG_R0, 1)
            cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

        def touch_callback(cpu, _address, _size, _user):
            now = self.read(self.ticks)
            is_home = self.home_at is not None and self.warning_at is None and now - self.home_at >= 80
            is_warning = self.warning_at is not None and now - self.warning_at >= 80
            hit = False
            if is_home and not self.touch_home_used:
                hit = now - self.home_at < 135
                self.touch_home_used = not hit
                self.cpu.mem_write(cpu.reg_read(UC_ARM_REG_R1), struct.pack("<II", 340, 270))
            elif is_warning and not self.touch_warning_used:
                hit = now - self.warning_at < 135
                self.touch_warning_used = not hit
                self.cpu.mem_write(cpu.reg_read(UC_ARM_REG_R1), struct.pack("<II", 350, 247))
            cpu.reg_write(UC_ARM_REG_R0, int(hit))
            cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

        poll = self.symbols["h1::HumiditySensor::poll(unsigned long, h1::ChamberReading&)"]
        touch = self.symbols["h1::board::Touchscreen::read(h1::board::TouchPoint&)"]
        thermistor_read = self.symbols["h1::hal::thermistor::read()"]
        self.cpu.hook_add(UC_HOOK_CODE, sensor_callback, begin=poll, end=poll)
        self.cpu.hook_add(UC_HOOK_CODE, touch_callback, begin=touch, end=touch)
        self.cpu.hook_add(UC_HOOK_CODE, capture_thermistor_read, begin=thermistor_read, end=thermistor_read)
        self.boot()
        assert self.watchdog_started and self.started_heating_at is not None, (
            "Start not heated", self.home_at, self.warning_at, self.read(self.ticks)
        )
        assert not self.heating
        intervals = [current - previous for previous, current in zip(thermistor_samples, thermistor_samples[1:])]
        assert len(intervals) >= 3 and all(200 <= interval <= 210 for interval in intervals), intervals
        if fault:
            repeats = 4 if fault == "over_temperature" else 2
            assert self.saw_screen_label and self.buzzer_notes == [880, 1320, 1760] * repeats, self.buzzer_notes
        else:
            if reminder:
                assert self.warning_at is not None and self.buzzer_notes == BOOT_NOTES + [988, 1319, 1568]
            else:
                assert self.warning_at is None and self.touch_home_used
            assert self.lid_cutoff_verified


def test_fault_backlight(board):
    # One-minute timeout, sound muted. Observe physical PD13 writes, not UI state.
    board.load_config(0, power_on=0xff, reminder=False, display_timeout=1)
    board.has_real_inputs = board.heat_enabled_by_test = True
    board.cut_heating_after = 1 << 30
    board.write(PC + 8, VENT_READY | 1)
    board.write(PA + 8, 2)
    board.expected_label = b"H01"
    lights = []
    start_at = fault_at = log_at = acknowledged = None

    def backlight(_cpu, _access, address, _size, value, _user):
        if value & (1 << 13):
            if len(lights) == 3:
                # The fault should wake the screen before LVGL builds the dialog.
                assert not board.saw_screen_label
            if len(lights) == 4:
                assert acknowledged is not None and board.read(board.ticks) - acknowledged >= 59995
            lights.append(address == 0x40011410)

    def sample(cpu, _address, _size, _user):
        nonlocal fault_at, log_at, acknowledged
        now = board.read(board.ticks)
        if board.started_heating_at is not None and len(lights) == 2:
            # Keep the fan feedback and thermistor samples fresh while advancing to sleep.
            board.write(board.ticks, now + 200)
        if board.saw_screen_label and fault_at is None:
            assert lights == [False, True, False, True], lights
            assert not board.heating
            fault_at = now
            board.expected_label = b"Heater at error"
            board.saw_screen_label = False
            board.write(board.ticks, now + 120000)
        if board.saw_screen_label and log_at is None:
            log_at = now
            board.write(board.ticks, now + 120000)
        if fault_at is not None and board.home_at > fault_at and acknowledged is None:
            acknowledged = now
            board.write(board.ticks, now + 59900)
        if acknowledged is not None and now - acknowledged >= 60010:
            cpu.emu_stop()
            return
        failed = len(lights) == 3
        cpu.mem_write(cpu.reg_read(UC_ARM_REG_R2), struct.pack("<Iff", 0, 23.0, 30.0))
        cpu.reg_write(UC_ARM_REG_R0, 2 if failed else 1)
        cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

    def touch(cpu, _address, _size, _user):
        nonlocal start_at
        now = board.read(board.ticks)
        if board.home_at is not None and start_at is None:
            start_at = board.home_at + 100
        hit = start_at is not None and 0 <= now - start_at < 55
        point = (340, 270)
        if fault_at is not None and 120100 <= now - fault_at < 120155:
            hit, point = True, (110, 247)  # Open Error log.
        if log_at is not None and 120100 <= now - log_at < 120155:
            hit, point = True, (61, 34)  # Back to H01.
        if log_at is not None and 120300 <= now - log_at < 120355:
            hit, point = True, (350, 247)  # Acknowledge H01.
        cpu.mem_write(cpu.reg_read(UC_ARM_REG_R1), struct.pack("<II", *point))
        cpu.reg_write(UC_ARM_REG_R0, int(hit))
        cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

    board.cpu.hook_add(UC_HOOK_MEM_WRITE, backlight, begin=0x40011410, end=0x40011414)
    for callback, name in ((sample, "h1::HumiditySensor::poll(unsigned long, h1::ChamberReading&)"),
                           (touch, "h1::board::Touchscreen::read(h1::board::TouchPoint&)")):
        board.cpu.hook_add(UC_HOOK_CODE, callback, begin=board.symbols[name], end=board.symbols[name])
    board.boot()
    assert log_at is not None and acknowledged is not None, (lights, fault_at, log_at, acknowledged)
    assert lights == [False, True, False, True, False], lights


def test_filament_profile_flow(board):
    board.has_real_inputs = True
    board.write(PC + 8, VENT_READY | 1)
    board.write(PA + 8, 2)
    first_touch = None
    taps = [
        (180, 183),  # Home → Set temp
        (240, 198),  # 65 °C on the quick-temperature slider
        (61, 34),    # Back after temperature autosave
        (390, 185),  # Home → Set time
        (225, 182),  # Open the duration picker.
        (424, 213),  # 96 h shortcut.
        (68, 120),   # Fine tune to 95 h 30 min.
        (200, 281),  # Done, return to drying options.
        (350, 87),  # Humidity drying with the default 20% RH goal
        (434, 296),  # Longest hold time below the selected maximum
        (61, 34),    # Back
        (177, 270),  # Home → Filament
        (350, 88),   # My profiles
        (318, 291),  # Save current as preset
        (65, 170),   # 'q' on the profile-name keyboard
        (407, 35),   # Save and select the preset in My profiles
        (198, 161),  # Edit the saved preset
        (430, 182),  # Raise the target to 85 °C
        (402, 35),   # Name preset
        (407, 35),   # Save with the existing name
    ]

    def touch_callback(cpu, _address, _size, _user):
        nonlocal first_touch
        now = board.read(board.ticks)
        if first_touch is None and board.home_at is not None:
            first_touch = board.home_at + 100
        hit = False
        if first_touch is not None and now >= first_touch:
            elapsed = now - first_touch
            step = elapsed // 195
            if step >= len(taps):
                cpu.emu_stop()
                return
            hit = elapsed % 195 < 55
            if hit:
                cpu.mem_write(cpu.reg_read(UC_ARM_REG_R1), struct.pack("<II", *taps[step]))
        cpu.reg_write(UC_ARM_REG_R0, int(hit))
        cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

    address = board.symbols["h1::board::Touchscreen::read(h1::board::TouchPoint&)"]
    board.cpu.hook_add(UC_HOOK_CODE, touch_callback, begin=address, end=address)
    board.boot()

    # Configuration records have a five-word header followed by settings and profile slots.
    saved = []
    for offset in range(0, 4096 - 80 * 4 + 1, 16):
        record = JOURNAL + offset
        if board.read(record) != 0x48435435:
            continue
        selection = board.read(record + 5 * 4) & 0xff
        if selection == 13:
            slot = record + 7 * 4
            name = board.cpu.mem_read(slot, 16).split(b"\x00")[0]
            program = board.read(slot + 16)
            saved.append((bytes(name), program & 0xff, (program >> 8) & 0xff, (program >> 16) & 0xff, program >> 24))
    assert saved == [(b"q", 65, 191, 20, 190), (b"q", 85, 191, 20, 190)], saved
    assert first_touch is not None
    assert not board.heating


def test_automatic_start_and_lid(board):
    board.load_config(700, power_on=0xfe)
    board.write(RCU + 0x24, (1 << 27) | (1 << 26))
    board.write(PC + 8, VENT_READY | 1)
    board.write(PA + 8, LID_OPEN | 2)
    board.has_real_inputs = True
    board.cut_heating_after = 1 << 30
    waiting_since = None
    countdown = []
    lid_seen = False
    resumed = False

    def record_label(cpu, _address, _size, _user):
        nonlocal waiting_since, lid_seen
        pointer = cpu.reg_read(UC_ARM_REG_R1)
        if pointer:
            label = bytes(cpu.mem_read(pointer, 84)).split(b"\0", 1)[0]
            if label == b"Automatic startup":
                waiting_since = board.read(board.ticks)
            elif label.startswith(b'Starting program "PETG"') or label.startswith(b'Waiting to start "PETG"'):
                countdown.append(label)
            elif label == b"Lid open":
                lid_seen = True

    def sample(cpu, _address, _size, _user):
        ready = waiting_since is not None and board.read(board.ticks) - waiting_since >= 10350
        if ready:
            cpu.mem_write(cpu.reg_read(UC_ARM_REG_R2), struct.pack("<Iff", 0, 23.0, 30.0))
        cpu.reg_write(UC_ARM_REG_R0, 1 if ready else 0)
        cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

    def check_outputs(cpu, _address, _size, _user):
        nonlocal resumed
        if waiting_since is None:
            return
        now = board.read(board.ticks)
        if now - waiting_since < 10350:
            assert not board.heating and not board.read(FAN_COMPARE)
        if now - waiting_since >= 10150 and board.started_heating_at is None:
            board.write(PA + 8, 2)
            board.heat_enabled_by_test = now - waiting_since >= 10350
        if board.started_heating_at is None:
            return
        elapsed = now - board.started_heating_at
        if 180 <= elapsed < 460:
            board.write(PA + 8, LID_OPEN | 2)
            board.heat_enabled_by_test = False
            if elapsed >= 190:
                assert not board.heating and not board.read(FAN_COMPARE)
        elif elapsed >= 460:
            board.write(PA + 8, 2)
            if elapsed < 540:
                assert not board.heating and not board.read(FAN_COMPARE)
            else:
                board.heat_enabled_by_test = True
                if board.heating:
                    resumed = True
                    cpu.emu_stop()

    poll = board.symbols["h1::HumiditySensor::poll(unsigned long, h1::ChamberReading&)"]
    for callback, address in ((record_label, board.set_label), (sample, poll), (check_outputs, board.delay)):
        board.cpu.hook_add(UC_HOOK_CODE, callback, begin=address, end=address)
    board.boot()
    assert countdown[0] == b'Starting program "PETG" in 10 seconds.', countdown
    assert b'Starting program "PETG" in 1 second.' in countdown
    assert countdown[-1].startswith(b'Waiting to start "PETG"')
    assert lid_seen and resumed and board.warning_at is None
    # The newest full record resumes the checkpointed program rather than using the full preset duration.
    assert board.read(JOURNAL + 80 * 4 + 8) == 700


def test_startup_requires_power_on(board, status, previous_format=False):
    board.load_config(700, power_on=None if previous_format else 0xfe)
    board.write(RCU + 0x24, status)
    board.expected_label = b"Resume saved cycle?\0"
    board.boot()
    assert board.saw_screen_label and not board.heating and not board.read(FAN_COMPARE)


def test_cancel_automatic_start(board):
    board.load_config(0, power_on=3)  # ABS
    before = bytes(board.cpu.mem_read(JOURNAL, 4096))
    board.write(RCU + 0x24, 1 << 27)
    board.write(PC + 8, VENT_READY | 1)
    board.write(PA + 8, 2)
    board.has_real_inputs = True
    countdown_at = None

    def record_label(cpu, _address, _size, _user):
        nonlocal countdown_at
        pointer = cpu.reg_read(UC_ARM_REG_R1)
        if pointer and bytes(cpu.mem_read(pointer, 48)).split(b"\0", 1)[0] == b'Starting program "ABS" in 10 seconds.':
            countdown_at = board.read(board.ticks)

    def sample(cpu, _address, _size, _user):
        cpu.mem_write(cpu.reg_read(UC_ARM_REG_R2), struct.pack("<Iff", 0, 23.0, 30.0))
        cpu.reg_write(UC_ARM_REG_R0, 1)
        cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

    def touch(cpu, _address, _size, _user):
        now = board.read(board.ticks)
        down = countdown_at is not None and 100 <= now - countdown_at < 160
        if down:
            cpu.mem_write(cpu.reg_read(UC_ARM_REG_R1), struct.pack("<II", 348, 230))
        if countdown_at is not None:
            assert not board.heating and not board.read(FAN_COMPARE)
            if now - countdown_at >= 10200:
                cpu.emu_stop()
                return
        cpu.reg_write(UC_ARM_REG_R0, int(down))
        cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

    for callback, symbol in (
        (record_label, "lv_label_set_text"),
        (sample, "h1::HumiditySensor::poll(unsigned long, h1::ChamberReading&)"),
        (touch, "h1::board::Touchscreen::read(h1::board::TouchPoint&)"),
    ):
        address = board.symbols[symbol]
        board.cpu.hook_add(UC_HOOK_CODE, callback, begin=address, end=address)
    board.boot()
    assert countdown_at is not None and board.home_at is not None
    assert board.home_at - countdown_at < 300
    assert board.read(board.ticks) - countdown_at >= 10200
    assert bytes(board.cpu.mem_read(JOURNAL, 4096)) == before


def test_outputs(board):
    board.call("h1::hal::heater::initialize()")
    board.call("h1::board::initialize()")
    assert board.call("h1::board::coreClockHz()") == 120_000_000
    assert board.read(0xE000E014) == 119999
    assert board.read(RCU + 4) & 0x0837070F == 0x0837040A
    board.hw("initialize()")
    board.write(PC + 8, VENT_READY)
    assert board.heater_clears == 1 and not board.read(FAN_COMPARE)
    assert board.read(PC + 0x0C) & MOTOR_DISABLED
    assert board.read(STEP_TIMER + 0x28) == 119

    board.publish(10, fan=True, motor=True, heat=300)
    for now in (11, 12):
        assert board.tick(now, fan_pulse=True) & MOTOR_DISABLED
        assert not board.heating
    board.heat_enabled_by_test = True
    assert not board.tick(13, fan_pulse=True) & MOTOR_DISABLED
    assert board.read(FAN_COMPARE) == NORMAL_PWM and board.heating

    board.hw("inhibitHeat()")
    board.hw("stopMotorForFlash()")
    assert board.tick(13, fan_pulse=True) & MOTOR_DISABLED
    assert not board.heating and not board.read(STEP_TIMER)
    assert board.call("h1::cold::journalFlash::erase(unsigned int)", 1)
    assert board.tick(14, fan_pulse=True) & MOTOR_DISABLED
    board.publish(14, fan=True, motor=True)
    assert not board.tick(14) & MOTOR_DISABLED and board.read(STEP_TIMER)

    board.heat_enabled_by_test = False
    board.write(PA + 8, LID_OPEN)
    assert board.tick(14) & MOTOR_DISABLED
    assert not board.read(FAN_COMPARE) and not board.heating
    assert not board.read(PC + 0x0C) & MOTOR_STEP

    # Close the lid before the application reads it. The transient stays latched.
    board.write(PA + 8, 0)
    board.publish(15, fan=True, motor=True, heat=300)
    assert board.tick(16, fan_pulse=True) & MOTOR_DISABLED
    assert not board.heating and not board.read(FAN_COMPARE)
    assert board.hw("takeLidOpen()") == 1 and board.hw("takeLidOpen()") == 0

    # With detection disabled, the fan and rotator stay available with the lid open.
    board.write(PA + 8, LID_OPEN)
    board.publish(17, fan=True, motor=True, lid=False, heat=300)
    for now in (18, 19, 20):
        board.tick(now, fan_pulse=True)
    assert not board.tick(21) & MOTOR_DISABLED
    assert board.read(FAN_COMPARE) == NORMAL_PWM and not board.heating
    assert board.tick(317) & MOTOR_DISABLED and not board.read(FAN_COMPARE)

    board.publish(500, vent=1)
    board.tick(500)
    board.publish(800, vent=1)
    assert board.tick(800) & VENT_MASK == VENT_CLOSE
    board.publish(1100)
    assert board.tick(1100) & VENT_MASK == 0

    board.write(PA + 8, 0)
    assert board.hw("takeLidOpen()") == 1
    board.publish(1300, vent=2, restart=True)
    board.tick(1300)
    board.publish(1600, vent=2)
    assert board.tick(1600) & VENT_MASK == VENT_OPEN
    board.write(PC + 8, 0)
    assert board.tick(1601) & VENT_MASK == 0
    assert board.hw("ventFaults()") == 3

    board.write(PC + 8, VENT_READY)
    board.write(PA + 8, 1 << 1)
    for offset in (0, 300, 800, 1100, 2000, 2300, 3200, 3500, 4400, 4700, 5600, 5900, 6800, 7100, 8000, 8300):
        now = 2000 + offset
        board.publish(now, vent=2, restart=(offset == 0))
        board.tick(now)
    assert board.hw("ventFaults()") == 1 and not board.read(PC + 0x0C) & VENT_MASK

    board.publish(10400, fan=True, motor=True, restart=True, heat=300)
    board.heat_enabled_by_test = True
    for now in (10401, 10402, 10403):
        board.tick(now, fan_pulse=True)
    assert board.heating
    board.publish(10410, fan=True, motor=True, heat=40)
    board.tick(10449, fan_pulse=True)
    assert board.heating
    board.heat_enabled_by_test = False
    board.tick(10450, fan_pulse=True)
    assert not board.heating and board.read(FAN_COMPARE) == NORMAL_PWM

    board.heat_enabled_by_test = True
    board.publish(10600, fan=True, motor=True, heat=300)
    assert board.heating
    board.heat_enabled_by_test = False
    board.tick(10800)
    assert not board.heating and board.read(FAN_COMPARE) == NORMAL_PWM
    board.call("firmwareFault")
    assert not board.heating and not board.read(FAN_COMPARE)
    assert board.tick(10801) & MOTOR_DISABLED
    assert not board.read(PC + 0x0C) & ((1 << 10) | VENT_MASK)


def test_step_timing(board):
    board.call("h1::board::initialize()")
    board.call("h1::hal::stepper::initialize()")
    rotate = "h1::hal::stepper::setRotating(bool, unsigned int)"
    board.call(rotate, True, 100)
    assert board.read(STEP_TIMER + 0x2c) == 0xffff
    assert board.read(STEP_TIMER + 0x34) == 8000
    assert board.step(at_ms=8) == (True, 40)
    assert board.step(at_ms=8) == (False, 7711)

    assert board.step(at_ms=650, late_us=80) == (True, 40)
    assert board.step(at_ms=650) == (False, 1880)
    assert board.step(at_ms=652, late_us=2100) == (True, 40)
    assert board.step(at_ms=652) == (False, 2000)

    # Keep a 2 ms period across the 16-bit counter wrap.
    wrapped = False
    for now in range(654, 734, 2):
        rise = board.read(STEP_TIMER + 0x34)
        assert board.step(at_ms=now) == (True, 40)
        assert board.step(at_ms=now) == (False, 1960)
        next_rise = board.read(STEP_TIMER + 0x34)
        assert next_rise == (rise + 2000) & 0xffff
        wrapped = wrapped or next_rise < rise
    assert wrapped
    board.call(rotate, False, 100)
    assert board.read(PC + 0x0C) & (MOTOR_DISABLED | MOTOR_STEP) == MOTOR_DISABLED
    for speed, period in ((50, 4000), (75, 2666), (125, 1600), (150, 1333), (175, 1142), (200, 1000), (225, 1000)):
        board.write(board.ticks, 1200)
        board.call(rotate, True, speed)
        assert board.read(STEP_TIMER + 0x34) == 8000
        if speed > 100:
            assert board.step(at_ms=1850) == (True, 40)
            assert board.step(at_ms=1850) == (False, 1960)
        assert board.step(at_ms=2800) == (True, 40)
        assert board.step(at_ms=2800) == (False, period - 40)
        # A long run wrapping back to its start tick must stay at the target rate.
        assert board.step(at_ms=1200) == (True, 40)
        assert board.step(at_ms=1200) == (False, period - 40)
        board.call(rotate, False, 100)


def test_reverse_rotation(board):
    board.call("h1::board::initialize()")
    board.hw("initialize()")
    board.write(PC + 8, VENT_READY)
    assert not board.read(PC + 0x0C) & MOTOR_DIRECTION
    for now in (20, 21, 22):
        board.publish(now, fan=True, motor=True, lid=False, motor_reverse=True)
        board.tick(now, fan_pulse=True)
    pins = board.tick(23, fan_pulse=True)
    assert pins & MOTOR_DIRECTION and not pins & MOTOR_DISABLED and board.read(STEP_TIMER)
    assert board.read(STEP_TIMER + 0x34) == 8000 and not pins & MOTOR_STEP

    # A direction change stops the pulse train and restarts it from the initial rate.
    assert board.step(at_ms=24) == (True, 40)
    assert board.step(at_ms=24)[0] is False and board.read(STEP_TIMER + 0x34) != 8000
    board.publish(24, fan=True, motor=True, lid=False)
    pins = board.tick(24, fan_pulse=True)
    assert not pins & MOTOR_DIRECTION and not pins & MOTOR_DISABLED and not pins & MOTOR_STEP
    assert board.read(STEP_TIMER + 0x34) == 8000 and board.read(STEP_TIMER + 0x24) == 0

    # DIR follows the request while stopped, and default outputs return it to forward.
    board.publish(25, fan=True, motor=False, lid=False, motor_reverse=True)
    pins = board.tick(25, fan_pulse=True)
    assert pins & MOTOR_DISABLED and not board.read(STEP_TIMER)
    board.publish(26)
    assert not board.tick(26) & MOTOR_DIRECTION


def test_manual_spool_without_fan(board):
    board.call("h1::board::initialize()")
    board.hw("initialize()")
    board.write(PC + 8, VENT_READY)
    # Without the manual flag the spool waits for fan feedback.
    board.publish(20, motor=True, lid=False)
    assert board.tick(20) & MOTOR_DISABLED and not board.read(STEP_TIMER)
    # Manual control turns it with the fan off, in either direction.
    board.publish(21, motor=True, lid=False, motor_without_fan=True, motor_reverse=True)
    pins = board.tick(21)
    assert not pins & MOTOR_DISABLED and pins & MOTOR_DIRECTION and board.read(STEP_TIMER)
    assert not board.read(FAN_COMPARE)
    # The output lease still stops it when the foreground stops publishing.
    assert not board.tick(300) & MOTOR_DISABLED
    assert board.tick(321) & MOTOR_DISABLED and not board.read(STEP_TIMER)


def test_fan_qualification(board):
    board.call("h1::board::initialize()")
    board.hw("initialize()")
    board.write(PC + 8, VENT_READY)
    for now in (20, 320, 620):
        board.publish(now, fan=True, motor=True, heat=250)
        assert board.tick(now, fan_pulse=True) & MOTOR_DISABLED
        assert not board.hw("takeFanPulse()") and not board.heating
    board.heat_enabled_by_test = True
    board.tick(630, fan_pulse=True)
    assert not board.hw("takeFanPulse()") and not board.heating
    board.tick(640, fan_pulse=True)
    assert board.hw("takeFanPulse()") and board.heating

    board.publish(650, fan=True, motor=True, restart=True, heat=250)
    assert board.read(FAN_COMPARE) == NORMAL_PWM and not board.heating
    for now in (660, 670):
        assert board.tick(now, fan_pulse=True) & MOTOR_DISABLED
        assert not board.hw("takeFanPulse()") and not board.heating
    board.tick(680, fan_pulse=True)
    assert board.hw("takeFanPulse()") and board.heating


def test_manual_fan(board):
    def touch_callback(cpu, _address, _size, _user):
        hit = False
        if board.home_at is not None:
            elapsed = board.read(board.ticks) - board.home_at
            board.write(PA + 8, 2 | (LID_OPEN if 900 <= elapsed < 1020 else 0))
            if 210 <= elapsed < 370:
                cpu.mem_write(cpu.reg_read(UC_ARM_REG_R1), struct.pack("<II", 245, 285 - (elapsed - 210)))
                hit = True
            for start, x, y in ((80, 40, 165), (410, 280, 282), (540, 240, 155),
                                (670, 44, 155), (800, 240, 155)):
                if start <= elapsed < start + 55:
                    cpu.mem_write(cpu.reg_read(UC_ARM_REG_R1), struct.pack("<II", x, y))
                    hit = True
                    break
            if 630 <= elapsed < 660 or 890 <= elapsed < 900:
                assert 2300 <= board.read(FAN_COMPARE) <= 2500
            elif 760 <= elapsed < 790 or elapsed >= 950:
                assert not board.read(FAN_COMPARE)
            assert not board.heating and board.read(PC + 0x0C) & MOTOR_DISABLED
            if elapsed >= 1100:
                cpu.emu_stop()
                return
        cpu.reg_write(UC_ARM_REG_R0, int(hit))
        cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

    board.has_real_inputs = True
    board.write(PC + 8, VENT_READY | 1)
    board.write(PA + 8, 2)
    touch = board.symbols["h1::board::Touchscreen::read(h1::board::TouchPoint&)"]
    board.cpu.hook_add(UC_HOOK_CODE, touch_callback, begin=touch, end=touch)
    board.boot()
    assert board.home_at is not None and board.read(board.ticks) - board.home_at >= 1100


def test_warmup_fan(board):
    board.call("h1::board::initialize()")
    board.hw("initialize()")
    board.write(PC + 8, VENT_READY)
    board.heat_enabled_by_test = True
    for now in range(0, 1751, 50):
        if now % 100 == 0:
            board.publish(now, fan=True, heat=300, warmup=True)
        board.tick(now, fan_pulse=True)
        if 1250 <= now < 1750:
            assert board.read(FAN_COMPARE) == WARMUP_PWM and not board.heating
    assert board.read(FAN_COMPARE) == WARMUP_PWM and board.heating
    for now in range(1800, 2251, 50):
        board.publish(now, fan=True, heat=300, warmup=True)
        board.tick(now, fan_pulse=(now % 150 == 0))
    assert board.read(FAN_COMPARE) == NORMAL_PWM and not board.heating
    for now in range(2300, 2501, 50):
        board.publish(now, fan=True, heat=300, warmup=True)
        board.tick(now, fan_pulse=True)
    assert board.read(FAN_COMPARE) == NORMAL_PWM and board.heating


def test_diagnostic_vent_channels(board):
    board.call("h1::board::initialize()")
    board.hw("initialize()")
    board.write(PC + 8, VENT_READY)
    board.write(PA + 8, LID_OPEN)
    for mask, open_pin in ((1, 7), (2, 8)):
        base = mask * 2000
        board.publish(base, vent=2, restart=True, vent_mask=mask, lid=False)
        board.tick(base)
        board.publish(base + 300, vent=2, vent_mask=mask, lid=False)
        assert board.tick(base + 300) & VENT_MASK == 1 << open_pin
        board.publish(base + 800, vent=2, vent_mask=mask, lid=False)
        assert board.tick(base + 800) & VENT_MASK == 0
        board.publish(base + 1100, vent=2, vent_mask=mask, lid=False)
        board.tick(base + 1100)
        assert board.hw("ventsReached()") == mask


def test_open_lid_heater_diagnostic(board):
    board.call("h1::board::initialize()")
    board.hw("initialize()")
    board.write(PC + 8, VENT_READY)
    board.write(PA + 8, LID_OPEN)
    board.heat_enabled_by_test = True
    board.publish(10, fan=True, lid=False, diagnostic_heat=True, heat=50)
    board.tick(11, fan_pulse=True)
    board.tick(12, fan_pulse=True)
    assert not board.heating
    board.tick(13, fan_pulse=True)
    assert board.heating and board.hw("takeLidOpen()") == 1 and board.heating
    board.tick(59, fan_pulse=True)
    assert board.heating
    board.tick(60, fan_pulse=True)
    assert not board.heating
    board.publish(61, fan=True, lid=False, diagnostic_heat=True, heat=150)
    assert board.heating
    board.publish(62, fan=True, lid=False, heat=150)
    assert not board.heating
    board.publish(63, fan=True, lid=True, diagnostic_heat=True, heat=150)
    assert not board.heating and not board.read(FAN_COMPARE)


def test_buzzer(board):
    board.call("h1::board::initialize()")
    board.call("h1::hal::buzzer::initialize()")
    assert board.read(BUZZ_TIMER + 0x28) == 119
    assert not board.read(PA + 0x0c) & BUZZ_PIN
    board.call("h1::hal::buzzer::setTone(unsigned int)", 988)
    assert board.read(BUZZ_TIMER + 0x2c) == 505
    assert board.read(BUZZ_TIMER) & 1 and board.read(PA + 0x0c) & BUZZ_PIN
    board.write(BUZZ_TIMER + 0x10, 1)
    board.call("Timer5_Handler")
    assert not board.read(PA + 0x0c) & BUZZ_PIN
    board.write(BUZZ_TIMER + 0x10, 1)
    board.call("Timer5_Handler")
    assert board.read(PA + 0x0c) & BUZZ_PIN
    board.call("h1::hal::buzzer::setVolume(unsigned int)", 50)
    board.call("h1::hal::buzzer::setTone(unsigned int)", 988)
    assert board.read(BUZZ_TIMER + 0x2c) == 302
    board.write(BUZZ_TIMER + 0x10, 1)
    board.call("Timer5_Handler")
    assert board.read(BUZZ_TIMER + 0x2c) == 708
    board.call("h1::hal::buzzer::setEnabled(bool)", False)
    assert not board.read(BUZZ_TIMER) & 1 and not board.read(PA + 0x0c) & BUZZ_PIN


def test_display(board):
    def lcd_write(_cpu, _access, address, _size, value, _user):
        (board.lcd_commands if address == LCD_CMD else board.lcd_pixels).append(value)

    for address in (LCD_CMD, LCD_DATA):
        board.cpu.hook_add(UC_HOOK_MEM_WRITE, lcd_write, begin=address, end=address)
    pixels = tuple(range(20))
    board.cpu.mem_write(0x20000080, struct.pack("<20H", *pixels))
    board.call("h1::board::writePixels(unsigned int, unsigned int, unsigned int, unsigned int, void const*)",
               5, 7, 10, 2, 0x20000080)
    assert board.lcd_commands == [0x2a, 0x2b, 0x2c]
    assert board.lcd_pixels == [0, 5, 0, 14, 0, 7, 0, 8] + list(pixels)


def test_display_initialization(board, read_words, probe_commands, expected_start):
    responses = iter(read_words)
    commands = []

    def lcd_read(cpu, _access, address, _size, _value, _user):
        cpu.mem_write(address, struct.pack("<H", next(responses)))

    def lcd_write(_cpu, _access, _address, _size, value, _user):
        commands.append(value)

    board.cpu.hook_add(UC_HOOK_MEM_READ, lcd_read, begin=LCD_DATA, end=LCD_DATA)
    board.cpu.hook_add(UC_HOOK_MEM_WRITE, lcd_write, begin=LCD_CMD, end=LCD_CMD)
    board.call("h1::board::initialize()")
    board.call("h1::board::initializeDisplay()")
    assert next(responses, None) is None
    expected = probe_commands + expected_start
    assert commands[:len(expected)] == expected
    assert commands[-3:] == [0x2a, 0x2b, 0x2c]
    if expected_start[0] == 0xb0:
        assert [command for command in commands if command in (0xc8, 0xc9, 0xca)] == [0xc8, 0xc9, 0xca]


def test_flash(board):
    def program(word, value):
        return board.call("h1::cold::journalFlash::program(unsigned int, unsigned long)", word, value)

    def erase(page):
        return board.call("h1::cold::journalFlash::erase(unsigned int)", page)

    assert program(0, 0x1234ABCD) and board.read(JOURNAL) == 0x1234ABCD
    assert not program(0, 0x12345678) and not program(1024, 0)
    assert program(512, 0x23456789) and board.read(JOURNAL + 2048) == 0x23456789
    assert erase(0) and board.read(JOURNAL) == 0xFFFFFFFF
    assert board.read(JOURNAL + 2048) == 0x23456789 and not erase(2)
    assert board.read(FMC_CTL) == 1 << 7


def test_uart_pins(board, stuck=False, recover=False):
    reset_address = RCU + 0x0c
    tx = 1 << 14
    resets = []

    def observe_reset(_cpu, _access, _address, _size, value, _user):
        if value & 5:
            resets.append(value & 5)

    def read_pads(_cpu, _access, address, _size, _value, _user):
        if not stuck or (recover and resets):
            board.write(address, board.read(PA + 0x0c) & tx)

    reset_hook = board.cpu.hook_add(UC_HOOK_MEM_WRITE, observe_reset, begin=reset_address, end=reset_address)
    pad_hook = board.cpu.hook_add(UC_HOOK_MEM_READ, read_pads, begin=PA + 8, end=PA + 8)
    board.call("h1::cold::uart::preparePins()")
    board.cpu.hook_del(pad_hook)
    board.cpu.hook_del(reset_hook)
    assert resets == ([5] if stuck else [])
    assert (board.read(PA + 4) >> 24) & 0xf == (4 if stuck and not recover else 2)


def test_uart(board):
    prefix = "h1::cold::uart::"
    update = prefix + "update(unsigned long, h1::cold::uart::Sample const&)"
    rx, tx = 1 << 13, 1 << 14
    timer, exti = 0x40000000, 0x40010400
    enabled, flags, counter = timer + 0x0c, timer + 0x10, timer + 0x24
    tx_compare, rx_compare = timer + 0x34, timer + 0x38
    tx_event, rx_event = 2, 4
    # These direct calls bypass boot(), which normally copies initialized data into SRAM.
    data_start = board.symbols["_data_start"]
    data_size = board.symbols["_data_end"] - data_start
    data = board.cpu.mem_read(board.symbols["_data_load"], data_size)
    board.cpu.mem_write(data_start, bytes(data))
    board.call("h1::board::initialize()", timeout=5_000_000)
    clock = board.call("h1::board::coreClockHz()")
    assert clock in (8_000_000, 48_000_000, 120_000_000)
    baud = 9600
    bit_ticks = (clock + baud // 2) // baud
    # Model a 16 MHz serial adapter with 8x oversampling and an integer baud divisor.
    usb_clock = 16_000_000
    adapter_divisor = (usb_clock + 4 * baud) // (8 * baud)
    adapter_bit_ticks = (clock * adapter_divisor * 8 + usb_clock // 2) // usb_clock
    test_uart_pins(board)
    board.hw("initialize()")
    board.write(exti, (1 << 8) | (1 << 12))
    board.call(prefix + "initialize()")
    started_at = board.read(board.ticks)
    assert (board.read(0x40010004) >> 24) & 7 == 4
    assert (board.read(PA + 4) >> 20) & 0xff == 0x28
    assert board.read(FLASH + (16 + 28) * 4) == board.symbols["UartTimer_Handler"] | 1
    assert board.read(FLASH + (16 + 40) * 4) == board.symbols["UartRxEdge_Handler"] | 1
    assert board.read(0xE000E100) & (1 << 28) and board.read(0xE000E104) & (1 << 8)
    assert board.read(timer) == 1 and board.read(enabled) == 0
    assert board.read(timer + 0x2c) == 0xffff
    assert board.read(exti) == (1 << 8) | rx and board.read(exti + 0x0c) & rx
    assert not (board.read(exti + 8) & rx or board.read(0x40010014) & 0xf0)

    elapsed = 0xff00  # Exercise wraparound at the start of the first frame.
    rx_high = True
    board.write(counter, elapsed)
    board.write(PA + 8, board.read(PA + 8) | rx)

    def at_time(when):
        nonlocal elapsed
        elapsed = when
        board.write(counter, when & 0xffff)

    def deadline(compare):
        return elapsed + ((board.read(compare) - elapsed) & 0xffff)

    def compare_interrupt(events):
        board.write(flags, events)
        board.call("UartTimer_Handler")
        # The real timer uses write-zero-to-clear flags.
        board.write(flags, 0)
        board.write(exti + 0x14, 0)

    def bits(value):
        return [0, *((value >> bit) & 1 for bit in range(8)), 1]

    def wire(data):
        return [bit for value in data for bit in bits(value)]

    def exchange(incoming=()):
        nonlocal rx_high
        first_edge = elapsed + bit_ticks
        index = 0
        outgoing = []
        last_tx = None
        while index < len(incoming) or board.read(enabled) & (tx_event | rx_event):
            channels = board.read(enabled)
            edge_at = first_edge + index * adapter_bit_ticks if index < len(incoming) else float("inf")
            tx_at = deadline(tx_compare) if channels & tx_event else float("inf")
            rx_at = deadline(rx_compare) if channels & rx_event else float("inf")
            when = min(edge_at, tx_at, rx_at)
            assert when >= elapsed and len(outgoing) < 4000
            at_time(when)
            if when == edge_at:
                high = incoming[index]
                index += 1
                board.write(PA + 8, (board.read(PA + 8) & ~rx) | (rx if high else 0))
                if not high and rx_high and board.read(exti) & rx:
                    board.write(exti + 0x14, rx)
                    board.call("UartRxEdge_Handler")
                    board.write(exti + 0x14, 0)
                rx_high = high
            pending = (tx_event if when == tx_at else 0) | (rx_event if when == rx_at else 0)
            if pending:
                compare_interrupt(pending)
                if pending & tx_event and board.read(enabled) & tx_event:
                    if last_tx is not None:
                        assert elapsed - last_tx == bit_ticks
                    last_tx = elapsed
                    outgoing.append(bool(board.read(PA + 0x0c) & tx))
        return outgoing

    def message(index):
        pointer = board.call(prefix + "message(unsigned int)", index)
        return bytes(board.cpu.mem_read(pointer, 97)).split(b"\0", 1)[0]

    board.write(PA + 8, 1 << 1)
    board.write(PC + 8, VENT_READY)
    board.publish(10, vent=2, fan=True, restart=True, warmup=False)
    for now in range(10, 1000, 10):
        board.tick(now, fan_pulse=True)
        board.write(FAN_FLAGS, 0)
    sample_address = 0x20000100
    board.cpu.mem_write(sample_address, struct.pack("<iiiBBB x", -125, 4510, -1, 1, 1, 1))
    telemetry_address = sample_address + 16
    board.hw("telemetry()", telemetry_address)
    captures, _, exhaust_closed, inlet_closed = struct.unpack("<IIBB", board.cpu.mem_read(telemetry_address, 10))
    assert (captures, exhaust_closed, inlet_closed) == (99, 1, 0)
    board.cpu.mem_write(telemetry_address, struct.pack("<IIBB2xIBBBx", captures, 80, 1, 0, 2, 2, 1, 0))
    board.cpu.mem_write(telemetry_address + 20, struct.pack("<IIII", 321, 55, 42, 2))
    board.call(update, started_at + 999, sample_address)
    assert not board.read(enabled) & tx_event and board.read(PA + 0x0c) & tx
    board.call(update, started_at + 1000, sample_address)
    assert deadline(tx_compare) - elapsed == bit_ticks
    expected = (b"chamber_C:-1.2,heater_C:45.1,rh_pct:0.0,lid_open:1,fan_rpm_est:2970,fan_fg_Hz:99.0,"
                b"fan_pwm_pct:80,heat_on:0,exhaust_closed:1,exhaust_drive:1,exhaust_fault:0,inlet_closed:0,"
                b"inlet_drive:-1,inlet_fault:1,chamber_valid:1,heater_valid:1,rh_valid:0,"
                + f"ms:{started_at + 1000},target_C:55,phase:2,at_temp_s:42,heat_ticks:321\r\n".encode())
    transmitted = exchange(wire(b"Hallo UART!\r\n"))
    decoded = bytes(sum(transmitted[start + bit + 1] << bit for bit in range(8))
                    for start in range(0, len(transmitted), 10))
    assert transmitted == wire(expected), decoded
    assert board.read(enabled) == 0 and board.read(PA + 0x0c) & tx
    board.call(update, 1300, sample_address)
    assert board.call(prefix + "messageCount()") == 1 and message(0) == b"Hallo UART!"
    assert board.call(prefix + "takeMessagesChanged()")
    assert not board.call(prefix + "takeMessagesChanged()")

    # A bad stop bit must not replace the displayed message.
    exchange(wire(b"bad")[:-1] + [False, True] + wire(b"\n"))
    board.call(update, 1350, sample_address)
    assert not board.call(prefix + "takeMessagesChanged()")
    assert message(0) == b"Hallo UART!"

    exchange(wire(b"12345\tOK\n"))
    board.call(update, 1400, sample_address)
    assert board.call(prefix + "takeMessagesChanged()")
    assert message(0) == b"Hallo UART!" and message(1) == b"12345 OK"
    exchange(wire(b"0\n1\n2\n3\n4\n5\n6\n7\n"))
    board.call(update, 1500, sample_address)
    assert board.call(prefix + "messageCount()") == 8 and message(0) == b"0" and message(7) == b"7"

    board.call(update, started_at + 2000, sample_address)
    at_time(deadline(tx_compare))
    compare_interrupt(tx_event)
    assert not board.read(PA + 0x0c) & tx
    at_time(deadline(tx_compare) + bit_ticks // 2)
    compare_interrupt(tx_event)
    assert not board.read(enabled) & tx_event and board.read(PA + 0x0c) & tx
    board.call(update, started_at + 3000, sample_address)
    assert exchange()[:30] == wire(b"\r\nc")


def test_uart_toggle(board, was_enabled=False):
    board.has_real_inputs = True
    board.write(PC + 8, VENT_READY | 1)
    start = None
    reset_requested = False
    labels = []
    taps = [(43, 254), None, None, None, False, False, (240, 135), (384, 105), (345, 230)]

    def touch(cpu, _address, _size, _user):
        nonlocal start
        now = board.read(board.ticks)
        if start is None and board.home_at is not None:
            start = board.home_at + 100
        down = False
        if start is not None and now >= start:
            index, elapsed = divmod(now - start, 260)
            if index >= len(taps):
                cpu.emu_stop()
                return
            target = taps[index]
            down = target is not False and elapsed < (55 if target else 180)
            if down:
                point = target or (246, 298 - elapsed * 215 // 180)
                cpu.mem_write(cpu.reg_read(UC_ARM_REG_R1), struct.pack("<II", *point))
        cpu.reg_write(UC_ARM_REG_R0, int(down))
        cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

    def record_label(cpu, _address, _size, _user):
        pointer = cpu.reg_read(UC_ARM_REG_R1)
        if pointer:
            labels.append(bytes(cpu.mem_read(pointer, 38)).split(b"\0", 1)[0])

    def restart(cpu, _access, _address, _size, value, _user):
        nonlocal reset_requested
        assert value & 0xffff0004 == 0x05fa0004
        reset_requested = True
        cpu.emu_stop()

    if was_enabled:
        def read_pads(_cpu, _access, address, _size, _value, _user):
            board.write(address, board.read(PA + 0x0c) & (1 << 14))
        board.cpu.hook_add(UC_HOOK_MEM_READ, read_pads, begin=PA + 8, end=PA + 8)
    address = board.symbols["h1::board::Touchscreen::read(h1::board::TouchPoint&)"]
    board.cpu.hook_add(UC_HOOK_CODE, touch, begin=address, end=address)
    board.cpu.hook_add(UC_HOOK_CODE, record_label, begin=board.set_label, end=board.set_label)
    board.cpu.hook_add(UC_HOOK_MEM_WRITE, restart, begin=0xE000ED0C, end=0xE000ED0C)
    board.boot()
    assert reset_requested, labels[-20:]
    assert not board.heating and not board.read(FAN_COMPARE)
    assert (b"Disable UART?" if was_enabled else b"Enable UART?") in labels
    return bytes(board.cpu.mem_read(JOURNAL, 4096))


def test_boot(board, recovery=False, muted=False, uart=False):
    if recovery:
        board.load_saved_cycle((700 << 8) | 0xfb)
        board.expected_label = b"Resume saved cycle?\0"
    else:
        if muted:
            board.load_saved_cycle(0x60)  # Idle with sound off.
        board.expected_label = b"Set temp\0"
    if uart:
        def read_pads(_cpu, _access, address, _size, _value, _user):
            board.write(address, board.read(PA + 0x0c) & (1 << 14))
        board.cpu.hook_add(UC_HOOK_MEM_READ, read_pads, begin=PA + 8, end=PA + 8)
    board.capture_buzzer_notes()
    board.boot()
    clock = board.read(0xE000E014)
    assert board.read(RCU + 0x1c) & (3 << 21) == 0
    assert board.read(PB) >> 24 == 0x66 and (board.read(PB + 4) >> 8) & 0xff == 0x66
    exmc = (0x5011, 0x0e03) if clock == 47999 else (0x1011, 0x0201)
    assert (board.read(0xA0000000), board.read(0xA0000004)) == exmc
    assert board.flushes >= 2 and board.saw_screen_label, "Reset did not reach the expected screen"
    assert board.heater_clears and not board.heating and not board.read(FAN_COMPARE)
    assert board.read(PC + 0x0C) & MOTOR_DISABLED
    assert board.watchdog_started
    assert board.buzzer_notes == ([] if muted else BOOT_NOTES), board.buzzer_notes
    assert not board.read(BUZZ_TIMER) & 1 and not board.read(PA + 0x0c) & BUZZ_PIN
    assert (board.read(0x40010004) >> 24) & 7 == (4 if uart else 0)
    assert board.read(0x40000000) == int(uart)


def test_stack_guard(board):
    # Boot fills the guard band. A damaged word makes the next SysTick stop all outputs.
    test_boot(board)
    start, end = board.symbols["_stack_guard_start"], board.symbols["_stack_guard_end"]
    assert end - start == 32 and board.symbols["_code_end"] <= 0x08040000
    assert bytes(board.cpu.mem_read(start, end - start)) == struct.pack("<I", 0x5AC3A53C) * 8
    board.booting = False
    board.call("SysTick_Handler")

    entered = []
    handler = board.symbols["Default_Handler"]
    board.cpu.hook_add(UC_HOOK_CODE, lambda *_: entered.append(True), begin=handler, end=handler)
    board.write(end - 4, 0)
    board.cpu.reg_write(UC_ARM_REG_LR, RETURN | 1)
    board.cpu.emu_start(board.symbols["SysTick_Handler"] | 1, RETURN, count=50_000)
    assert entered, "Damaged stack guard did not reach the fault handler"
    assert not board.heating and not board.read(FAN_COMPARE)


class GpioI2cSlave:
    def __init__(self, clock_pin, data_pin, address, response):
        self.scl_pin, self.sda_pin = 1 << clock_pin, 1 << data_pin
        self.address, self.response = address, response
        self.scl = self.sda = self.active = False
        self.clock_stuck = self.pull_data_low = False
        self.frames, self.read_acks = [], []
        self.frame = bytearray()
        self.clocks = self.byte = 0

    def drive(self, levels):
        scl = bool(levels & self.scl_pin) and not self.clock_stuck
        sda = bool(levels & self.sda_pin)
        if not scl:
            self.pull_data_low = False
        elif self.scl and sda != self.sda:
            if sda and self.active:  # STOP
                self.frames.append(bytes(self.frame))
                self.active = False
                self.pull_data_low = False
            elif not sda:  # START
                self.active = True
                self.frame.clear()
                self.clocks = self.byte = 0
        elif self.active and not self.scl:
            self.clock(sda)
        self.scl, self.sda = scl, sda

    def clock(self, sda):
        index, bit = divmod(self.clocks, 9)
        self.clocks += 1
        if index and self.frame[0] == ((self.address << 1) | 1):
            if bit == 8:
                self.read_acks.append(not sda)
            elif index <= len(self.response):
                self.pull_data_low = not bool(self.response[index - 1] & (0x80 >> bit))
        elif bit == 8:
            self.pull_data_low = self.frame[0] >> 1 == self.address
        else:
            self.byte = (self.byte << 1) | int(sda)
            if bit == 7:
                self.frame.append(self.byte)
                self.byte = 0


def test_i2c(board, pins, address):
    slave = GpioI2cSlave(*pins, address, bytes(range(0xa1, 0xa8)))
    board.i2c_slaves.append(slave)
    bus, buffer = 0x2000e000, 0x2000e100
    prefix = "h1::board::I2cBus::"
    stall_at_stop = False

    def stall_stop(_cpu, _address, _size, _user):
        if stall_at_stop:
            slave.clock_stuck = True

    stop = board.symbols[prefix + "stop()"]
    board.cpu.hook_add(UC_HOOK_CODE, stall_stop, begin=stop, end=stop)
    board.call("h1::board::initialize()")
    board.call(prefix + "I2cBus(unsigned int, unsigned int)", bus, *pins)
    write = prefix + "write(unsigned char, unsigned char const*, unsigned int)"
    read = prefix + "read(unsigned char, unsigned char*, unsigned int)"
    board.cpu.mem_write(buffer, b"abc")
    assert not board.call(write, bus, address ^ 1, buffer, 3)
    slave.clock_stuck = True
    assert not board.call(write, bus, address, buffer, 3)
    slave.clock_stuck = False
    slave.drive(board.read(PB + 0x0c))
    assert board.call(write, bus, address, buffer, 3)
    assert slave.frames[-1] == bytes([address << 1]) + b"abc"
    assert not board.call(read, bus, address, buffer, 0)
    stall_at_stop = True
    assert not board.call(write, bus, address, buffer, 3)
    stall_at_stop = False
    slave.clock_stuck = False
    slave.drive(board.read(PB + 0x0c))
    assert board.call(write, bus, address, buffer, 3)
    for count in (1, 2, 3, 4, 5, 6, 7):
        slave.read_acks.clear()
        assert board.call(read, bus, address, buffer, count)
        assert board.cpu.mem_read(buffer, count) == slave.response[:count]
        assert slave.read_acks == [True] * (count - 1) + [False]


def test_touchscreen_gpio(board, fixed_address=None):
    address = fixed_address or 0x15
    response, register, clear = {
        0x15: (b"\x00\x00\x01\x00\x64\x00\xc8", b"\x00", b""),
        0x38: (b"\x01\x00\x64\x00\xc8", b"\x02", b""),
        0x5a: (b"\x06\x06\x0c\x48\x00\x01\xab", b"\xd0\x00", b"\xab"),
        0x5d: (b"\x81\x00\x64\x00\xc8\x00", b"\x81\x4e", b"\x00"),
    }[address]
    slave = GpioI2cSlave(6, 7, address, response)
    board.i2c_slaves.append(slave)
    bus, touch, point = 0x2000e000, 0x2000e020, 0x2000e040
    board.call("h1::board::initialize()")
    board.call("h1::board::I2cBus::I2cBus(unsigned int, unsigned int)", bus, 6, 7)
    slave.frames.clear()
    board.call("h1::board::Touchscreen::Touchscreen(h1::board::I2cBus&)", touch, bus)
    assert slave.frames == ([] if fixed_address else [b"\x70", b"\xba", b"\xb5", b"\x2b"])
    slave.frames.clear()
    read = "h1::board::Touchscreen::read(h1::board::TouchPoint&)"
    assert board.call(read, touch, point)
    assert (board.read(point), board.read(point + 4)) == (279, 100)
    write_address = bytes([address << 1])
    expected_frames = [write_address + register, bytes([(address << 1) | 1])]
    if clear:
        expected_frames.append(write_address + register + clear)
    assert slave.frames == expected_frames
    slave.response = bytes(len(response))
    assert not board.call(read, touch, point)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("image", type=Path)
    parser.add_argument("--nm", default="arm-none-eabi-nm")
    parser.add_argument("--touch-i2c-address", type=lambda value: int(value, 0),
                        choices=(0x15, 0x38, 0x5a, 0x5d))
    args = parser.parse_args()
    outputs = Board(args.image, args.nm)
    for pins, address in (((6, 7), 0x15), ((10, 11), 0x38)):
        test_i2c(Board(args.image, args.nm), pins, address)
    test_touchscreen_gpio(Board(args.image, args.nm), args.touch_i2c_address)
    print("GPIO I²C on both buses and touchscreen startup transactions and coordinates passed.")
    test_outputs(outputs)
    test_step_timing(Board(args.image, args.nm))
    test_fan_qualification(Board(args.image, args.nm))
    test_manual_fan(Board(args.image, args.nm))
    test_warmup_fan(Board(args.image, args.nm))
    test_reverse_rotation(Board(args.image, args.nm))
    test_manual_spool_without_fan(Board(args.image, args.nm))
    test_buzzer(Board(args.image, args.nm))
    test_diagnostic_vent_channels(Board(args.image, args.nm))
    test_open_lid_heater_diagnostic(Board(args.image, args.nm))
    test_flash(outputs)
    test_display(outputs)
    for words, probes, init in (
        ([0xff, 0, 0x77, 0x96], [0xd3], [0x11, 0xf0]),
        ([0xff, 0, 0x94, 0x88], [0xd3], [0xf7, 0xe0]),
        ([0xff, 0, 0, 0xff], [0xd3], [0xb0, 0x36]),
        ([0] * 4 + [1, 2, 3, 4, 5, 0, 0xff], [0xd3, 0x04], [0xb0, 0x36]),
        ([0xff] * 4, [0xd3], [0x11, 0xf0]),
        ([0] * 11, [0xd3, 0x04], [0x11, 0xf0]),
    ):
        test_display_initialization(Board(args.image, args.nm), words, probes, init)
    test_boot(Board(args.image, args.nm))
    test_boot(Board(args.image, args.nm), recovery=True)
    test_boot(Board(args.image, args.nm), muted=True)
    test_stack_guard(Board(args.image, args.nm))
    test_startup_requires_power_on(Board(args.image, args.nm), (1 << 27) | (1 << 28))
    test_startup_requires_power_on(Board(args.image, args.nm), 1 << 29)
    test_startup_requires_power_on(Board(args.image, args.nm), 1 << 27, previous_format=True)
    test_automatic_start_and_lid(Board(args.image, args.nm))
    test_cancel_automatic_start(Board(args.image, args.nm))
    for fallback, reload in ((Board(args.image, args.nm, crystal=False), 47999),
                             (Board(args.image, args.nm, high_drive=False), 47999),
                             (Board(args.image, args.nm, pll=False), 7999)):
        test_boot(fallback)
        assert fallback.read(0xE000E014) == reload
    test_filament_profile_flow(Board(args.image, args.nm))
    Board(args.image, args.nm).start_control_scenario()
    Board(args.image, args.nm).start_control_scenario(reminder=False)
    Board(args.image, args.nm).start_control_scenario(fault="sensor")
    test_fault_backlight(Board(args.image, args.nm))
    Board(args.image, args.nm).start_control_scenario(fault="over_temperature")
    print("ARM clocks, LCD, STEP, buzzer volume, journal, lid, fan PWM, isolated vent outputs, profile saving and heated touchscreen cycle passed.")
    test_uart(Board(args.image, args.nm))
    test_uart(Board(args.image, args.nm, crystal=False))
    test_uart(Board(args.image, args.nm, pll=False))
    for recover in (True, False):
        probe = Board(args.image, args.nm)
        probe.call("h1::board::initialize()")
        test_uart_pins(probe, stuck=True, recover=recover)
    print("UART pin recovery, simultaneous CSV and message history, framing errors and TX recovery passed.")
    enabled = test_uart_toggle(Board(args.image, args.nm))
    after_enable = Board(args.image, args.nm)
    after_enable.cpu.mem_write(JOURNAL, enabled)
    test_boot(after_enable, uart=True)
    before_disable = Board(args.image, args.nm)
    before_disable.cpu.mem_write(JOURNAL, enabled)
    disabled = test_uart_toggle(before_disable, was_enabled=True)
    after_disable = Board(args.image, args.nm)
    after_disable.cpu.mem_write(JOURNAL, disabled)
    test_boot(after_disable)
    print("Experimental menu, save and reset on both UART changes, and pin ownership after reboot passed.")


if __name__ == "__main__":
    main()

