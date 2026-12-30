// Filament: what is loaded, and how to change it.

#pragma once

#include "ui/screen.hpp"

#include <array>

// What is loaded in each toolhead. A tap opens its spool or its profile.
class FilamentCards {
public:
    // Two rows of two cards, starting at `top`.
    void build(Ui& ui, lv_obj_t* parent, int top, int height);
    // Call on every update of the page.
    void update(const Widgets& make, const PrinterState& state);

private:
    // The widgets of one card.
    struct Card {
        lv_obj_t* swatch = nullptr;
        lv_obj_t* material = nullptr;
        lv_obj_t* vendor = nullptr;
        // What is left, or what to do.
        lv_obj_t* detail = nullptr;
        lv_obj_t* temperature = nullptr;
    };
    std::array<Card, tool_count> cards_{};
};

// A spool is loaded, but nobody and no tag said what it is.
bool needs_profile(const FilamentState& filament);

// An overview of the loaded filaments.
class FilamentScreen : public Screen {
public:
    explicit FilamentScreen(Ui& ui);
    Section section() const override { return Section::filament; }
    void build() override;
    void update() override;

private:
    FilamentCards cards_;
    // The page was built with a button for Spoolman.
    bool spoolman_ = false;
};

// The brand, material and color set for one tool.
class ProfileScreen : public Screen {
public:
    ProfileScreen(Ui& ui, int tool);
    void build() override;

protected:
    std::string hint() const override;

private:
    void choose_vendor();
    void choose_material();
    void choose_subtype();
    void set_material(const std::string& material);
    void save();

    int tool_;
    Moonraker::Profile profile_;
};

// Any color, mixed from red, green and blue.
class ColorScreen : public Screen {
public:
    ColorScreen(Ui& ui, uint32_t color, std::function<void(uint32_t)> apply)
        : Screen(ui), color_(color), apply_(std::move(apply)) {}
    void build() override;

private:
    void show();

    uint32_t color_;
    std::function<void(uint32_t)> apply_;
    lv_obj_t* sample_ = nullptr;
    lv_obj_t* code_ = nullptr;
};

// Which toolheads to load or unload through their feeders.
class FeederScreen : public Screen {
public:
    FeederScreen(Ui& ui, bool unload) : Screen(ui), unload_(unload) {}
    void build() override;
    void update() override;

private:
    std::vector<int> chosen_tools() const;
    void start();

    bool unload_;
    std::array<bool, tool_count> chosen_{};
    std::array<lv_obj_t*, tool_count> details_{};
    lv_obj_t* start_ = nullptr;
};

// The progress and result of a load or unload.
class FeedingScreen : public Screen {
public:
    using Screen::Screen;
    void build() override;
    void update() override;
    bool leave() override;
    bool keep_awake() const override { return state_.feeding.active(); }
    bool stays_open() const override { return keep_awake() || state_.feeding.state == FeedingJob::State::failed; }

private:
    std::string advice() const;
    void primary_action();

    std::array<lv_obj_t*, tool_count> steps_{};
    lv_obj_t* headline_ = nullptr;
    lv_obj_t* advice_ = nullptr;
    lv_obj_t* picture_ = nullptr;
    lv_obj_t* stop_ = nullptr;
    lv_obj_t* primary_ = nullptr;
};

// Loading by hand. The buttons follow the stage that the firmware reports.
class ManualLoadScreen : public Screen {
public:
    explicit ManualLoadScreen(Ui& ui, int tool = 0) : Screen(ui), tool_(tool) {}
    void build() override;
    void update() override;
    bool leave() override;
    bool keep_awake() const override { return started(); }
    bool stays_open() const override;

private:
    // What the page shows at one stage, and what its two buttons do.
    struct Stage {
        std::string title;
        std::string text;
        std::string primary;
        ManualFeed primary_action = ManualFeed::prepare;
        std::string secondary = {};
        ManualFeed secondary_action = ManualFeed::prepare;
        bool working = false;
    };
    Stage stage() const;
    bool started() const;
    void run(ManualFeed action);

    int tool_;
    bool leaving_ = false;
    std::array<lv_obj_t*, tool_count> tools_{};
    lv_obj_t* title_ = nullptr;
    lv_obj_t* text_ = nullptr;
    lv_obj_t* primary_ = nullptr;
    lv_obj_t* secondary_ = nullptr;
};

// The feeders themselves: automatic loading, and freeing a stuck one.
class FeederServiceScreen : public Screen {
public:
    using Screen::Screen;
    Section section() const override { return Section::settings; }
    void build() override;
    void update() override;

private:
    std::array<lv_obj_t*, tool_count> status_{};
    std::array<lv_obj_t*, tool_count> automatic_{};
    std::array<lv_obj_t*, tool_count> release_{};
};

// What a feeder reports, in words. Empty when it reports nothing in particular.
std::string feeder_step(const FeederState& feeder);
