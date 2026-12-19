#include "ui.hpp"

#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>

using namespace h1::cold;
namespace {
constexpr unsigned width = 480;
constexpr unsigned height = 320;
std::array<lv_color_t, width * height> framebuffer;
std::array<lv_color_t, width * 10> drawPixels;
lv_disp_draw_buf_t drawBuffer;
lv_disp_drv_t screen;
lv_indev_drv_t pointer;
lv_point_t point{};
bool touched = false;
unsigned pixelsFlushed = 0;
unsigned flushWindows = 0;

void flush(lv_disp_drv_t* driver, const lv_area_t* area, lv_color_t* pixels) {
    for (int y = area->y1; y <= area->y2; ++y) {
        for (int x = area->x1; x <= area->x2; ++x) framebuffer[y * width + x] = *pixels++;
    }
    pixelsFlushed += static_cast<unsigned>((area->x2 - area->x1 + 1) * (area->y2 - area->y1 + 1));
    ++flushWindows;
    lv_disp_flush_ready(driver);
}

void read(lv_indev_drv_t*, lv_indev_data_t* data) {
    data->state = touched ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    data->point = point;
}

void tick() {
    lv_tick_inc(40);
    lv_timer_handler();
}

void tap(Ui& ui, int x, int y, Action action) {
    point = {static_cast<lv_coord_t>(x), static_cast<lv_coord_t>(y)};
    touched = true;
    tick();
    touched = false;
    tick();
    const auto observed = ui.takeAction();
    if (observed != action) {
        std::fprintf(stderr, "Touch at (%d, %d), wanted action %u, received %u\n",
                     x, y, static_cast<unsigned>(action), static_cast<unsigned>(observed));
        assert(observed == action);
    }
}

void swipe(int x, int y, int dx, int dy) {
    touched = true;
    for (int step = 0; step <= 8; ++step) {
        point = {static_cast<lv_coord_t>(x + dx * step / 8), static_cast<lv_coord_t>(y + dy * step / 8)};
        tick();
    }
    touched = false;
    for (int i = 0; i < 20; ++i) tick();
}

lv_obj_t* findLabel(lv_obj_t* object, const char* label) {
    if (lv_obj_check_type(object, &lv_label_class) &&
        std::strcmp(lv_label_get_text(object), label) == 0) return object;
    for (unsigned i = 0; i < lv_obj_get_child_cnt(object); ++i) {
        if (auto* match = findLabel(lv_obj_get_child(object, static_cast<int>(i)), label)) return match;
    }
    return nullptr;
}

bool hasLabel(lv_obj_t* object, const char* label) {
    return findLabel(object, label) != nullptr;
}

void checkProfileSelection(lv_obj_t* selected, lv_obj_t* other) {
    assert(hasLabel(selected, LV_SYMBOL_OK) && !hasLabel(other, LV_SYMBOL_OK));
    assert(lv_obj_get_style_bg_color(selected, 0).full == lv_obj_get_style_bg_color(other, 0).full);
    auto* selectedTemperature = lv_obj_get_child(selected, 1);
    auto* otherTemperature = lv_obj_get_child(other, 1);
    assert(lv_obj_get_style_text_color(selectedTemperature, 0).full ==
           lv_obj_get_style_text_color(otherTemperature, 0).full);
}

void saveFrame(const std::string& directory, const char* name) {
    tick();
    auto* file = std::fopen((directory + "/" + name + ".ppm").c_str(), "wb");
    assert(file);
    std::fprintf(file, "P6\n%u %u\n255\n", width, height);
    for (auto pixel : framebuffer) {
        const unsigned char rgb[]{
            static_cast<unsigned char>(pixel.ch.red * 255 / 31),
            static_cast<unsigned char>(pixel.ch.green * 255 / 63),
            static_cast<unsigned char>(pixel.ch.blue * 255 / 31)
        };
        std::fwrite(rgb, 1, sizeof rgb, file);
    }
    std::fclose(file);
}
}

int main(int argc, char* argv[]) {
    assert(argc == 2);
    lv_init();
    lv_disp_draw_buf_init(&drawBuffer, drawPixels.data(), nullptr, drawPixels.size());
    lv_disp_drv_init(&screen);
    screen.hor_res = width;
    screen.ver_res = height;
    screen.flush_cb = flush;
    screen.draw_buf = &drawBuffer;
    lv_disp_drv_register(&screen);
    lv_indev_drv_init(&pointer);
    pointer.type = LV_INDEV_TYPE_POINTER;
    pointer.read_cb = read;
    lv_indev_drv_register(&pointer);

    Cycle cycle;
    Ui ui;
    const std::string output = argv[1];
    const Readings sample{2340, 187, 2675, true, true};

    ui.show(Page::home, cycle);
    ui.update(cycle, sample);
    assert(hasLabel(lv_scr_act(), "27 °C") && hasLabel(lv_scr_act(), "19 %RH"));
    auto* nav = lv_obj_get_child(lv_scr_act(), 0);
    for (unsigned i = 0; i < 3; ++i) {
        auto* tab = lv_obj_get_child(nav, i);
        assert(lv_obj_get_child_cnt(tab) == 1);
        assert(lv_obj_get_style_text_font(lv_obj_get_child(tab, 0), 0) == &lv_font_montserrat_24);
    }
    saveFrame(output, "home");
    pixelsFlushed = flushWindows = 0;
    ui.update(cycle, sample);
    tick();
    assert(pixelsFlushed == 0 && flushWindows == 0);
    auto changed = sample;
    lv_tick_inc(1000);
    changed.thermistorHundredths += 100;
    changed.thermistorAt = lv_tick_get();
    ui.update(cycle, changed);
    tick();
    assert(hasLabel(lv_scr_act(), "28 °C"));
    assert(pixelsFlushed > 0 && pixelsFlushed < width * height / 16 && flushWindows > 0);
    std::printf("Single heater reading update flushed %u of %u pixels.\n", pixelsFlushed, width * height);
    tap(ui, 40, 165, Action::options);
    tap(ui, 315, 269, Action::start);
    tap(ui, 203, 97, Action::chamber);
    tap(ui, 195, 184, Action::editTemperature);
    tap(ui, 390, 184, Action::editCustom);

    pixelsFlushed = flushWindows = 0;
    ui.show(Page::options, cycle);
    ui.update(cycle, sample);
    tick();
    assert(pixelsFlushed > 0 && pixelsFlushed < width * height);
    std::printf("Home to Options flushed %u of %u pixels.\n", pixelsFlushed, width * height);
    pixelsFlushed = flushWindows = 0;
    ui.show(Page::options, cycle);
    ui.update(cycle, sample);
    tick();
    assert(pixelsFlushed == 0 && flushWindows == 0);
    saveFrame(output, "options");
    assert(!hasLabel(lv_scr_act(), "Lid open detection"));
    assert(!hasLabel(lv_scr_act(), "Pause to change options"));
    const auto tapOption = [&ui](int index, Action action) {
        auto* list = lv_obj_get_child(lv_obj_get_child(lv_scr_act(), -1), -1);
        auto* row = lv_obj_get_child(list, index);
        lv_obj_scroll_to_view(row, LV_ANIM_OFF);
        tick();
        assert(lv_obj_get_height(row) == 65);
        tap(ui, 215, (row->coords.y1 + row->coords.y2) / 2, action);
    };
    tapOption(0, Action::presets);
    tapOption(1, Action::editTemperature);
    tapOption(2, Action::editCustom);
    assert(hasLabel(lv_scr_act(), "Interval"));
    tapOption(3, Action::rotate);
    tapOption(4, Action::fanControl);
    ui.show(Page::spoolRotation, cycle);
    ui.update(cycle, sample);
    saveFrame(output, "spool-rotation-interval");
    assert(hasLabel(lv_scr_act(), "Runs per 10 min") && hasLabel(lv_scr_act(), "2 x 1 min"));
    tap(ui, 439, 248, Action::rotationRuns);
    assert(ui.sliderValue() == maxRotationRuns);
    tap(ui, 238, 86, Action::rotationOff);
    tap(ui, 238, 132, Action::rotationContinuous);
    tap(ui, 238, 174, Action::rotationInterval);
    cycle.settings.rotation = Rotation::continuous;
    cycle.settings.rotationSpeed = 75;
    ui.show(Page::spoolRotation, cycle);
    ui.update(cycle, sample);
    saveFrame(output, "spool-rotation-continuous");
    assert(hasLabel(lv_scr_act(), "Rotation speed") && hasLabel(lv_scr_act(), "75%"));
    tap(ui, 39, 248, Action::rotationSpeed);
    assert(ui.sliderValue() == 0);
    ui.show(Page::fanControl, cycle);
    tick();
    assert(hasLabel(lv_scr_act(), "Manual fan"));
    tap(ui, 240, 155, Action::manualFan);
    assert(ui.sliderValue() > 40 && ui.sliderValue() < 60);

    swipe(240, 155, 205, 0);
    assert(ui.takeAction() == Action::manualFan && ui.sliderValue() == 100);

    const Inputs ready{true, 234, true, false, true, 0};
    assert(cycle.start(0, ready) == StartResult::started);
    ui.show(Page::home, cycle);
    ui.update(cycle, sample);
    tick();
    assert(!hasLabel(lv_scr_act(), "Air 23.4 °C  |  0 min warm"));
    saveFrame(output, "running");
    tap(ui, 329, 269, Action::pause);
    tap(ui, 428, 196, Action::none);
    tap(ui, 424, 269, Action::stop);
    cycle.pause(800);
    pixelsFlushed = flushWindows = 0;
    ui.show(Page::home, cycle);
    ui.update(cycle, sample);
    tick();
    assert(!hasLabel(lv_scr_act(), "Paused") && hasLabel(lv_scr_act(), LV_SYMBOL_PLAY));
    assert(pixelsFlushed > 0 && pixelsFlushed < width * height);
    std::printf("Pausing on Home flushed %u of %u pixels.\n", pixelsFlushed, width * height);
    tap(ui, 329, 269, Action::resume);
    ui.show(Page::options, cycle);
    tick();
    assert(!hasLabel(lv_scr_act(), "Pause to change options"));
    tapOption(0, Action::presets);
    tapOption(1, Action::editTemperature);
    tapOption(2, Action::editCustom);
    tapOption(3, Action::rotate);
    tapOption(4, Action::fanControl);
    ui.show(Page::fanControl, cycle);
    tick();
    tap(ui, 240, 155, Action::manualFan);
    assert(ui.sliderValue() > 40 && ui.sliderValue() < 60);
    assert(cycle.start(900, ready) == StartResult::started);
    ui.show(Page::options, cycle);
    tick();
    assert(hasLabel(lv_scr_act(), "Auto") && hasLabel(lv_scr_act(), "Pause to change options"));
    for (int row = 0; row < 5; ++row) tapOption(row, Action::none);
    ui.show(Page::fanControl, cycle);
    tick();
    assert(hasLabel(lv_scr_act(), "Automatic"));
    tap(ui, 240, 155, Action::none);
    cycle.stop();

    ui.show(Page::start, cycle);
    saveFrame(output, "start");
    tap(ui, 352, 248, Action::confirm);

    Cycle longCycle;
    longCycle.selectCustom(55, 720);
    auto heaterInputs = ready;
    heaterInputs.thermistorTenths = 530;
    assert(longCycle.start(0, heaterInputs) == StartResult::started);
    ui.show(Page::home, longCycle);
    const auto expectHeater = [](const char* value) {
        auto* content = lv_obj_get_child(lv_scr_act(), -1);
        assert(hasLabel(lv_obj_get_child(content, 0), value));
    };
    auto heater = sample;
    const auto updateHeater = [&](std::uint32_t elapsed, int hundredths, bool valid = true) {
        lv_tick_inc(elapsed);
        heater.thermistorHundredths = hundredths;
        heater.thermistorValid = valid;
        heater.thermistorAt = lv_tick_get();
        ui.update(longCycle, heater);
    };
    updateHeater(200, -1500, false);
    expectHeater("--");
    updateHeater(200, 5300);
    expectHeater("55 °C");
    for (unsigned i = 0; i < 10; ++i) {
        updateHeater(200, i % 2 ? 5300 : 5900);
        expectHeater("55 °C");
    }
    updateHeater(1000, 5100);
    expectHeater("54 °C");
    updateHeater(1000, 5101);
    expectHeater("55 °C");
    updateHeater(1000, 5901);
    expectHeater("56 °C");
    longCycle.settings.fahrenheit = true;
    ui.show(Page::home, longCycle);
    ui.update(longCycle, heater);
    expectHeater("133 °F");
    longCycle.settings.fahrenheit = false;
    ui.show(Page::home, longCycle);

    for (const int temp : {7500, 3500}) {
        const bool rising = temp == 7500;
        for (unsigned i = 0; i < 4; ++i) {
            updateHeater(200, temp);
            expectHeater(rising ? "56 °C" : "57 °C");
        }
        lv_tick_inc(199);
        ui.update(longCycle, heater);
        expectHeater(rising ? "56 °C" : "57 °C");
        updateHeater(1, temp);
        expectHeater(rising ? "57 °C" : "56 °C");
    }

    longCycle.pause(1000);
    ui.show(Page::home, longCycle);
    updateHeater(3000, 5900);
    expectHeater("59 °C");
    longCycle.stop();
    ui.show(Page::home, longCycle);
    updateHeater(1000, 5800);
    expectHeater("58 °C");
    updateHeater(200, -1500, false);
    expectHeater("--");
    updateHeater(200, 5150);
    expectHeater("52 °C");

    longCycle.settings.fahrenheit = true;
    ui.show(Page::home, longCycle);
    updateHeater(200, -1500, false);
    expectHeater("--");
    updateHeater(200, 2972); // 85.496 °F rounds to 85 °F.
    expectHeater("85 °F");
    longCycle.settings.fahrenheit = false;
    assert(longCycle.start(2000, heaterInputs) == StartResult::started);
    longCycle.update(61000, heaterInputs);
    ui.show(Page::home, longCycle);
    ui.update(longCycle, heater);
    tick();
    assert(!hasLabel(lv_scr_act(), "+30 min"));

    ui.show(Page::presets, cycle);
    tick();
    assert(hasLabel(lv_scr_act(), "PLA") && !hasLabel(lv_scr_act(), "Save current as preset"));
    auto* builtInList = lv_obj_get_child(lv_scr_act(), -1);
    auto* firstCard = lv_obj_get_child(builtInList, 0);
    auto* secondCard = lv_obj_get_child(builtInList, 1);
    auto* thirdCard = lv_obj_get_child(builtInList, 2);
    assert(lv_obj_get_width(firstCard) == 218 && lv_obj_get_height(firstCard) == 68);
    checkProfileSelection(firstCard, secondCard);
    assert(lv_obj_get_child_cnt(firstCard) == lv_obj_get_child_cnt(secondCard) + 1);
    assert(firstCard->coords.y1 == secondCard->coords.y1 && firstCard->coords.x2 < secondCard->coords.x1);
    assert(firstCard->coords.x1 == thirdCard->coords.x1 && firstCard->coords.y2 < thirdCard->coords.y1);
    tap(ui, 120, 149, Action::presetBase);
    tap(ui, 344, 149, static_cast<Action>(static_cast<unsigned>(Action::presetBase) + 1));
    swipe(125, 236, 0, -100);
    assert(ui.takeAction() == Action::none);
    const auto builtInScroll = lv_obj_get_scroll_y(builtInList);
    assert(builtInScroll > 0);
    saveFrame(output, "presets");
    tap(ui, 350, 87, Action::myProfiles);
    UiContext named{};
    named.namedProfiles = true;
    ui.show(Page::presets, cycle, named);
    tick();
    assert(!hasLabel(lv_scr_act(), "PLA") && hasLabel(lv_scr_act(), "No saved profiles yet."));
    assert(hasLabel(lv_scr_act(), "Save current as preset") && !hasLabel(lv_scr_act(), "+ New preset"));
    assert(cycle.saveProfile(0, {"PETG-CF", 65, 360, 20}));
    assert(cycle.saveProfile(2, {"PLA matte", 55, 240, 0}));
    ui.show(Page::presets, cycle, named);
    saveFrame(output, "my-profiles");
    assert(hasLabel(lv_scr_act(), "PETG-CF") && hasLabel(lv_scr_act(), "20% RH") &&
           hasLabel(lv_scr_act(), "Save current as preset"));
    tap(ui, 130, 144, static_cast<Action>(static_cast<unsigned>(Action::presetBase) + firstSavedProfile));
    auto* ownList = lv_obj_get_child(lv_scr_act(), -1);
    auto* firstOwn = lv_obj_get_child(ownList, 0);
    auto* secondOwn = lv_obj_get_child(ownList, 1);
    assert(firstOwn->coords.y1 == secondOwn->coords.y1 && firstOwn->coords.x2 < secondOwn->coords.x1);
    checkProfileSelection(secondOwn, firstOwn);
    assert(lv_obj_get_child_cnt(secondOwn) == 4 && lv_obj_get_child_cnt(firstOwn) == 4);
    assert(lv_obj_get_style_bg_color(lv_obj_get_child(firstOwn, -1), 0).full ==
           lv_obj_get_style_bg_color(lv_obj_get_child(secondOwn, -1), 0).full);
    tap(ui, 198, 162, Action::profileEditBase);
    tap(ui, 342, 146, static_cast<Action>(static_cast<unsigned>(Action::presetBase) + firstSavedProfile + 2));
    tap(ui, 424, 162, static_cast<Action>(static_cast<unsigned>(Action::profileEditBase) + 2));
    tap(ui, 300, 292, Action::saveCurrentProfile);
    tap(ui, 123, 87, Action::builtInProfiles);
    ui.show(Page::presets, cycle);
    tick();
    assert(lv_obj_get_scroll_y(lv_obj_get_child(lv_scr_act(), -1)) == builtInScroll);

    UiContext draftSettings{};
    Filament custom{{}, 65, 360, 20, 120};
    draftSettings.draft = &custom;
    ui.show(Page::temperature, cycle, draftSettings);
    saveFrame(output, "temperature");
    assert(hasLabel(lv_scr_act(), "65 °C"));
    assert(hasLabel(lv_scr_act(), "Autosave") && !hasLabel(lv_scr_act(), "Apply"));
    tap(ui, 442, 198, Action::setTemperature);
    assert(ui.sliderValue() == (regularTemperatureLimit - customTemperatureMin) / customTemperatureStep);
    tap(ui, 58, 34, Action::back);
    assert(!hasLabel(lv_scr_act(), "Save as preset"));

    ui.show(Page::custom, cycle, draftSettings);
    saveFrame(output, "custom");
    assert(!hasLabel(lv_scr_act(), "Target temperature") && !hasLabel(lv_scr_act(), "Apply") &&
           !hasLabel(lv_scr_act(), "Save as preset"));
    assert(hasLabel(lv_scr_act(), "Humidity target") && hasLabel(lv_scr_act(), "Time near goal (+2% RH)"));
    assert(hasLabel(lv_scr_act(), "02:00"));
    tap(ui, 432, 163, Action::chooseDuration);
    ui.show(Page::durationPicker, cycle, draftSettings);
    saveFrame(output, "duration-picker");
    tap(ui, 60, 120, Action::shorterTime);
    tap(ui, 420, 120, Action::longerTime);
    tap(ui, 55, 213, Action::time8h);
    tap(ui, 148, 213, Action::time24h);
    tap(ui, 240, 213, Action::time48h);
    tap(ui, 332, 213, Action::time72h);
    tap(ui, 424, 213, Action::time96h);
    custom.minutes = customTimeMaxMinutes;
    ui.updateCustom(custom, false);
    assert(hasLabel(lv_scr_act(), "96:00"));
    tap(ui, 240, 280, Action::back);
    ui.show(Page::custom, cycle, draftSettings);
    tick();
    custom.temperature = 85;
    custom.minutes = 720;
    ui.updateCustom(custom, false);
    assert(hasLabel(lv_scr_act(), "12:00"));
    tap(ui, 350, 87, Action::humidityMode);
    tap(ui, 124, 87, Action::timedMode);
    tap(ui, 59, 34, Action::back);

    ui.show(Page::settings, cycle);
    tick();
    tap(ui, 243, 87, Action::units);
    tap(ui, 243, 161, Action::sound);
    tap(ui, 243, 235, Action::display);
    tap(ui, 390, 303, Action::lid);
    auto* settings = lv_obj_get_child(lv_obj_get_child(lv_scr_act(), -1), -1);
    auto* powerOn = lv_obj_get_child(settings, 4);
    assert(hasLabel(powerOn, "Off"));
    lv_obj_scroll_to_view(powerOn, LV_ANIM_OFF);
    tick();
    tap(ui, 243, (powerOn->coords.y1 + powerOn->coords.y2) / 2, Action::powerOnSettings);
    ui.show(Page::powerOnSettings, cycle);
    saveFrame(output, "power-on-settings");
    tap(ui, 243, 92, Action::powerOnOff);
    tap(ui, 243, 150, Action::powerOnLast);
    tap(ui, 243, 205, Action::choosePowerOnProfile);
    const auto checkStartupName = [&](const char* name) {
        ui.show(Page::settings, cycle);
        tick();
        auto* menu = lv_obj_get_child(lv_obj_get_child(lv_scr_act(), -1), -1);
        auto* row = lv_obj_get_child(menu, 4);
        auto* label = lv_obj_get_child(row, 0);
        auto* value = lv_obj_get_child(row, 1);
        assert(hasLabel(row, name));
        assert(label->coords.x2 < value->coords.x1 && lv_label_get_long_mode(value) == LV_LABEL_LONG_DOT);
    };
    assert(cycle.settings.setPowerOnProfile(powerOnLast));
    checkStartupName("Last program");
    auto startup = named;
    startup.choosingPowerOn = true;
    assert(cycle.settings.setPowerOnProfile(firstSavedProfile));
    checkStartupName("PETG-CF");
    ui.show(Page::presets, cycle, startup);
    saveFrame(output, "power-on-preset");
    assert(!hasLabel(lv_scr_act(), "Edit") && !hasLabel(lv_scr_act(), "Save current as preset"));
    tap(ui, 125, 145, static_cast<Action>(static_cast<unsigned>(Action::presetBase) + firstSavedProfile));
    constexpr unsigned absPreset = 3;
    assert(cycle.settings.setPowerOnProfile(absPreset));
    checkStartupName("ABS");
    ui.show(Page::powerOnWait, cycle);
    assert(hasLabel(lv_scr_act(), "Starting program \"ABS\" in 10 seconds."));
    ui.updatePowerOnCountdown(1);
    assert(hasLabel(lv_scr_act(), "Starting program \"ABS\" in 1 second."));
    ui.updatePowerOnCountdown(0);
    assert(hasLabel(lv_scr_act(), "Waiting to start \"ABS\". Close the lid and wait for the sensors."));
    assert(hasLabel(lv_scr_act(), "Cancel"));
    tick();
    tap(ui, 349, 228, Action::confirm);
    ui.show(Page::display, cycle);
    tick();
    tap(ui, 434, 159, Action::displayTimeout);
    assert(ui.sliderValue() == 4);
    saveFrame(output, "display");
    assert(hasLabel(lv_scr_act(), "Display") && hasLabel(lv_scr_act(), "Theme"));
    assert(hasLabel(lv_scr_act(), "Amber") && hasLabel(lv_scr_act(), "Jade") && hasLabel(lv_scr_act(), "Paper"));
    tap(ui, 146, 285, Action::themeDefault);
    tap(ui, 236, 285, Action::themeAmber);
    tap(ui, 326, 285, Action::themeJade);
    tap(ui, 416, 285, Action::themePaper);

    // Render a few pages in each other theme, then return to the default look.
    constexpr const char* themeNames[]{"default", "amber", "jade", "paper"};
    static_assert(sizeof themeNames / sizeof *themeNames == themeCount);
    for (unsigned theme = 1; theme < themeCount; ++theme) {
        ui.setTheme(theme);
        cycle.settings.theme = theme;
        const std::string name = themeNames[theme];
        ui.show(Page::display, cycle);
        saveFrame(output, (name + "-display").c_str());
        ui.show(Page::home, cycle);
        ui.update(cycle, sample);
        saveFrame(output, (name + "-home").c_str());
        ui.show(Page::settings, cycle);
        saveFrame(output, (name + "-settings").c_str());
    }
    ui.setTheme(0);
    cycle.settings.theme = 0;
    ui.show(Page::settings, cycle);
    tick();
    auto* settingsList = lv_obj_get_child(lv_obj_get_child(lv_scr_act(), -1), -1);
    assert(hasLabel(lv_obj_get_child(settingsList, 5), "Diagnostics"));
    assert(hasLabel(lv_obj_get_child(settingsList, 6), "Error log"));
    auto* experimental = lv_obj_get_child(settingsList, 7);
    assert(hasLabel(experimental, "Experimental"));
    lv_obj_scroll_to_view(experimental, LV_ANIM_OFF);
    tick();
    tap(ui, 243, (experimental->coords.y1 + experimental->coords.y2) / 2, Action::experimental);
    ui.show(Page::experimental, cycle);
    tick();
    const auto uartToggle = [] {
        return lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(lv_scr_act(), -1), 0), -1);
    };
    assert(!lv_obj_has_state(uartToggle(), LV_STATE_CHECKED));
    tap(ui, 380, 107, Action::uartToggle);
    tap(ui, 240, 182, Action::uartMessages);
    tap(ui, 265, 255, Action::temperatureLimit);
    auto* precision = lv_obj_get_child(lv_obj_get_child(lv_scr_act(), -1), 3);
    lv_obj_scroll_to_view(precision, LV_ANIM_OFF);
    tick();
    tap(ui, 240, (precision->coords.y1 + precision->coords.y2) / 2, Action::precisionHeat);
    saveFrame(output, "experimental");
    ui.show(Page::uartRestart, cycle);
    tick();
    assert(hasLabel(lv_scr_act(), "Enable UART?"));
    tap(ui, 362, 244, Action::confirm);
    ui.show(Page::uartMessages, cycle);
    assert(hasLabel(lv_scr_act(), "UART is off."));
    cycle.settings.uartEnabled = true;
    ui.show(Page::experimental, cycle);
    tick();
    assert(lv_obj_has_state(uartToggle(), LV_STATE_CHECKED));
    ui.show(Page::uartRestart, cycle);
    assert(hasLabel(lv_scr_act(), "Disable UART?"));
    ui.show(Page::uartMessages, cycle);
    assert(hasLabel(lv_scr_act(), "Waiting for a message"));
    const char* received = "Hallo via de UART!\nTweede bericht";
    ui.updateUartMessages(received);
    assert(hasLabel(lv_scr_act(), received));
    saveFrame(output, "uart-messages");
    tap(ui, 36, 30, Action::back);
    cycle.settings.uartEnabled = false;

    Cycle experiment;
    ui.show(Page::experimental, experiment);
    tick();
    auto* experimentList = lv_obj_get_child(lv_scr_act(), -1);
    lv_obj_scroll_to_y(experimentList, LV_COORD_MAX, LV_ANIM_OFF);
    tick();
    for (int i = 4; i <= 5; ++i) {
        auto* row = lv_obj_get_child(experimentList, i);
        assert(!lv_obj_has_state(lv_obj_get_child(row, -1), LV_STATE_CHECKED));
        tap(ui, 240, (row->coords.y1 + row->coords.y2) / 2, i == 4 ? Action::fastRotation : Action::nonStop);
    }
    experiment.settings.setFastRotation(true);
    experiment.setNonStop(true);
    ui.show(Page::experimental, experiment);
    saveFrame(output, "experimental-rotation-nonstop");
    experiment.settings.rotation = Rotation::continuous;
    ui.show(Page::spoolRotation, experiment);
    ui.update(experiment, sample);
    tick();
    tap(ui, 439, 248, Action::rotationSpeed);
    assert(ui.sliderValue() == 6);
    experiment.settings.rotationSpeed = 200;
    ui.update(experiment, sample);
    assert(hasLabel(lv_scr_act(), "200%"));
    saveFrame(output, "spool-rotation-200");
    ui.show(Page::home, experiment);
    ui.update(experiment, sample);
    assert(hasLabel(lv_scr_act(), "Non-stop") && hasLabel(lv_scr_act(), "Until stopped"));
    ui.show(Page::start, experiment);
    assert(hasLabel(lv_scr_act(), "Start non-stop drying?"));
    saveFrame(output, "nonstop-start");
    tap(ui, 355, 245, Action::confirm);
    assert(experiment.start(0, ready) == StartResult::started);
    auto heated = ready;
    heated.thermistorTenths = 540;
    experiment.update(100 * 3600000 + 61000, heated);
    ui.show(Page::home, experiment);
    ui.update(experiment, sample);
    assert(hasLabel(lv_scr_act(), "Non-stop") && hasLabel(lv_scr_act(), "100:01"));
    saveFrame(output, "nonstop-active");
    ui.show(Page::chamber, experiment);
    ui.update(experiment, sample);
    assert(hasLabel(lv_scr_act(), "Non-stop elapsed") && hasLabel(lv_scr_act(), "100:01"));

    ui.show(Page::units, cycle);
    tick();
    tap(ui, 353, 123, Action::fahrenheit);
    cycle.settings.fahrenheit = true;
    ui.show(Page::chamber, cycle);
    ui.update(cycle, sample);
    assert(hasLabel(lv_scr_act(), "74.1 °F") && hasLabel(lv_scr_act(), "80.2 °F"));
    changed = sample;
    changed.chamberHundredths += 150;
    ui.update(cycle, changed);
    assert(hasLabel(lv_scr_act(), "74.1 °F"));
    lv_tick_inc(499);
    ui.update(cycle, changed);
    assert(hasLabel(lv_scr_act(), "74.1 °F"));
    lv_tick_inc(1);
    ui.update(cycle, changed);
    assert(hasLabel(lv_scr_act(), "76.8 °F"));
    saveFrame(output, "chamber");
    ui.show(Page::diagnostics, cycle);
    ui.update(cycle, changed);
    saveFrame(output, "diagnostics");
    assert(!hasLabel(lv_scr_act(), "Drying graph") && hasLabel(lv_scr_act(), "Manual control"));
    tap(ui, 355, 190, Action::allTests);
    tap(ui, 356, 277, Action::manualControl);
    tap(ui, 102, 270, static_cast<Action>(static_cast<unsigned>(Action::testBase) + SelfTest::count));

    Cycle recovery({{11, false, Rotation::interval, true, true}, 245});
    ui.show(Page::recovery, recovery);
    saveFrame(output, "recovery");
    tap(ui, 344, 230, Action::confirm);
    tap(ui, 211, 230, Action::back);

    cycle.settings.fahrenheit = false;
    History history;
    for (unsigned i = 0; i < 40; ++i) {
        history.add(i * 30, {static_cast<std::int16_t>(240 + 9 * i),
                             static_cast<std::int16_t>(300 + 12 * i), static_cast<std::int16_t>(520 - 8 * i)});
    }
    FaultHistory faults;
    for (unsigned i = 0; i < FaultHistory::capacity; ++i) faults.add(Notice::thermostat, 733);
    SelfTest service;
    service.start(TestItem::buzzer, 0);
    assert(service.takeBuzzer());
    service.update(3600, ready, 0, false, true);
    std::strcpy(custom.name, "PETG-CF");
    custom.humidity = 20;
    UiContext context{&custom, &faults, &service, &history};
    ui.show(Page::selfTest, cycle, context);
    saveFrame(output, "self-test");
    assert(hasLabel(lv_scr_act(), "Did you hear three rising tones?"));
    tap(ui, 295, 291, Action::testPassed);
    assert(!hasLabel(lv_scr_act(), "Manual control"));

    ManualControl manual;
    manual.open();
    UiContext manualContext{};
    manualContext.manual = &manual;
    ui.show(Page::manualControl, cycle, manualContext);
    tick(); // Lay out the new screen before the first touch.
    assert(hasLabel(lv_scr_act(), "Fan") && hasLabel(lv_scr_act(), "Spool motor") && hasLabel(lv_scr_act(), "Vents"));
    assert(hasLabel(lv_scr_act(), "Off") && hasLabel(lv_scr_act(), "Stopped") && hasLabel(lv_scr_act(), "Both open"));
    tap(ui, 125, 87, Action::manualFanPage);
    tap(ui, 353, 87, Action::manualSpoolPage);
    tap(ui, 125, 131, Action::manualVentsPage);
    tap(ui, 58, 34, Action::back);

    ui.show(Page::manualFan, cycle, manualContext);
    tick();
    assert(hasLabel(lv_scr_act(), "Off") && hasLabel(lv_scr_act(), "90%") && hasLabel(lv_scr_act(), "--"));
    tap(ui, 129, 134, Action::manualFanOn);
    tap(ui, 350, 134, Action::manualFanOff);
    tap(ui, 100, 231, Action::manualFanSpeed);
    tap(ui, 58, 34, Action::back);

    ui.show(Page::manualSpool, cycle, manualContext);
    tick();
    assert(hasLabel(lv_scr_act(), "Stopped") && hasLabel(lv_scr_act(), "100%") && hasLabel(lv_scr_act(), "Closed"));
    tap(ui, 94, 134, Action::spoolReverse);
    tap(ui, 240, 134, Action::spoolStop);
    tap(ui, 386, 134, Action::spoolForward);
    tap(ui, 100, 231, Action::manualSpeed);

    ui.show(Page::manualVents, cycle, manualContext);
    tick();
    assert(hasLabel(lv_scr_act(), "Back vent") && hasLabel(lv_scr_act(), "Bottom vent"));
    tap(ui, 129, 150, Action::exhaustOpen);
    tap(ui, 350, 150, Action::exhaustClose);
    tap(ui, 129, 274, Action::inletOpen);
    tap(ui, 350, 274, Action::inletClose);

    manual.fan(true, 0);
    manual.setFanDuty(60);
    manual.spool(SpoolCommand::reverse, 0);
    manual.setSpeed(75, cycle.settings.rotationLimit());
    manual.vent(1, h1::VentTarget::open, 0);
    manual.update(2000, true, 1, 0, 2);
    ManualReadings readings;
    readings.fanRpm = 1850;
    readings.lidOpen = true;
    readings.ventClosed[1] = true;
    readings.ventDrive[0] = h1::VentTarget::open;
    manual.report(readings);
    ui.show(Page::manualControl, cycle, manualContext);
    assert(hasLabel(lv_scr_act(), "Running, 60%") && hasLabel(lv_scr_act(), "Reverse, 75%") &&
           hasLabel(lv_scr_act(), "Back open"));
    saveFrame(output, "manual-control");
    ui.show(Page::manualFan, cycle, manualContext);
    assert(hasLabel(lv_scr_act(), "Running") && hasLabel(lv_scr_act(), "60%") && hasLabel(lv_scr_act(), "1850 RPM"));
    saveFrame(output, "manual-fan");
    ui.show(Page::manualSpool, cycle, manualContext);
    assert(hasLabel(lv_scr_act(), "Turning in reverse") && hasLabel(lv_scr_act(), "75%") && hasLabel(lv_scr_act(), "Open"));
    saveFrame(output, "manual-spool");
    ui.show(Page::manualVents, cycle, manualContext);
    assert(hasLabel(lv_scr_act(), "Open") && hasLabel(lv_scr_act(), "Closed"));
    assert(hasLabel(lv_scr_act(), "Switch: not closed    Motor: opening") &&
           hasLabel(lv_scr_act(), "Switch: closed    Motor: off"));
    saveFrame(output, "manual-vents");
    manual.update(9000, false, 0, 1, 2);
    ui.updateManual(manual);
    assert(hasLabel(lv_scr_act(), "Failed to move"));
    ui.show(Page::manualControl, cycle, manualContext);
    assert(hasLabel(lv_scr_act(), "No feedback") && hasLabel(lv_scr_act(), "Failed"));
    // Manual control during a cycle has its own message, not the self-test one.
    ui.show(Page::manualUnavailable, cycle, context);
    assert(hasLabel(lv_scr_act(), "Stop the active cycle before using manual control.") &&
           !hasLabel(lv_scr_act(), "Stop the active cycle before starting a self-test."));

    for (unsigned page = 0; page <= static_cast<unsigned>(Page::profileLimit); ++page) {
        ui.show(static_cast<Page>(page), cycle, context);
        ui.update(cycle, sample);
        tick();
    }
    ui.show(Page::profileName, cycle, context);
    saveFrame(output, "profile-name");
    assert(std::strcmp(ui.profileNameDraft(), "PETG-CF") == 0 && hasLabel(lv_scr_act(), "Save preset"));
    tap(ui, 403, 34, Action::continueProfile);
    ui.show(Page::profileProgram, cycle, context);
    saveFrame(output, "profile-program");
    tap(ui, 398, 32, Action::confirm);
    assert(hasLabel(lv_scr_act(), "20% RH") && hasLabel(lv_scr_act(), "Maximum duration"));
    auto* rhLabel = findLabel(lv_scr_act(), "Humidity target");
    lv_obj_scroll_to_view(lv_obj_get_parent(rhLabel), LV_ANIM_OFF);
    tick();
    auto* rhTrack = lv_obj_get_child(lv_obj_get_parent(rhLabel), -1);
    lv_area_t bounds{};
    lv_obj_get_coords(rhTrack, &bounds);
    tap(ui, bounds.x2, (bounds.y1 + bounds.y2) / 2, Action::setHumidity);
    assert(ui.sliderValue() == 99);
    auto* holdLabel = findLabel(lv_scr_act(), "Time near goal (+2% RH)");
    lv_obj_scroll_to_view(lv_obj_get_parent(holdLabel), LV_ANIM_OFF);
    tick();
    auto* holdTrack = lv_obj_get_child(lv_obj_get_parent(holdLabel), -1);
    lv_obj_get_coords(holdTrack, &bounds);
    tap(ui, bounds.x2, (bounds.y1 + bounds.y2) / 2, Action::setHumidityHold);
    assert(ui.sliderValue() == custom.minutes / customTimeStepMinutes - 1);
    ui.show(Page::faultLog, cycle, context);
    saveFrame(output, "error-log");
    tap(ui, 444, 33, Action::nextLog);
    context.logOffset = 27;
    ui.show(Page::faultLog, cycle, context);
    tick();
    assert(hasLabel(lv_scr_act(), "10 / 10"));
    tap(ui, 326, 33, Action::previousLog);
    ui.show(Page::finished, cycle, context);
    tick();
    tap(ui, 145, 231, Action::graph);
    ui.show(Page::home, cycle, context);
    tick();
    auto* graphButton = lv_obj_get_parent(findLabel(lv_scr_act(), "Graph"));
    tap(ui, (graphButton->coords.x1 + graphButton->coords.x2) / 2,
        (graphButton->coords.y1 + graphButton->coords.y2) / 2, Action::graph);
    ui.show(Page::graph, cycle, context);
    saveFrame(output, "graph");
    ui.show(Page::sound, cycle, context);
    saveFrame(output, "sound");
    ui.show(Page::unlock, cycle, context);
    saveFrame(output, "unlock");
    ui.show(Page::about, cycle);
    saveFrame(output, "about");
    assert(hasLabel(lv_scr_act(), "Made by Lukas Hilverda") && hasLabel(lv_scr_act(), "lukashilverda.nl"));

    Cycle example;
    ui.show(Page::spoolRotation, example);
    auto* reminder = lv_obj_get_parent(findLabel(lv_scr_act(), "Secure filament reminder"));
    auto* reminderSwitch = lv_obj_get_child(reminder, -1);
    lv_obj_scroll_to_view(reminder, LV_ANIM_OFF);
    tick();
    assert(lv_obj_has_state(reminderSwitch, LV_STATE_CHECKED));
    tap(ui, 392, (reminder->coords.y1 + reminder->coords.y2) / 2, Action::filamentReminder);
    example.settings.filamentReminder = false;
    ui.update(example, sample);
    assert(!lv_obj_has_state(reminderSwitch, LV_STATE_CHECKED));
    saveFrame(output, "filament-reminder-off");

    Filament examplePreset{{}, 65, 360};
    UiContext creation{&examplePreset};
    creation.namedProfiles = true;
    ui.show(Page::presets, example, creation);
    saveFrame(output, "new-preset-1-my-profiles");
    tap(ui, 235, 291, Action::saveCurrentProfile);
    std::strcpy(examplePreset.name, "PETG Matte");
    ui.show(Page::profileName, example, creation);
    saveFrame(output, "new-preset-3-name");
    tap(ui, 403, 34, Action::continueProfile);
    assert(example.saveProfile(0, examplePreset));
    ui.show(Page::presets, example, creation);
    saveFrame(output, "new-preset-4-saved");
    assert(hasLabel(lv_scr_act(), "PETG Matte") && hasLabel(lv_scr_act(), LV_SYMBOL_OK));

    assert(example.saveProfile(0, {"PETG-CF", 65, 360, 20, 120}));
    assert(example.start(0, ready) == StartResult::started);
    auto drying = ready;
    drying.chamberTenths = drying.filteredChamberTenths = 645;
    drying.thermistorTenths = 650;
    drying.humidityTenths = 260;
    example.update(42 * 60 * 1000, drying);
    Ui dryingPreview;
    dryingPreview.show(Page::home, example);
    dryingPreview.update(example, {6450, 260, 6500, true, true, lv_tick_get()});
    assert(hasLabel(lv_scr_act(), "65 °C") && hasLabel(lv_scr_act(), "26 %RH"));
    saveFrame(output, "home-drying");

    lv_mem_monitor_t memory{};
    lv_mem_monitor(&memory);
    assert(memory.max_used < 24 * 1024);
    std::printf("LVGL touch and all pages passed, maximum heap use %u bytes.\n",
                static_cast<unsigned>(memory.max_used));
}


