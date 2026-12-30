// The spools of a Spoolman server: what is left on them, and which toolhead uses which.

#pragma once

#include "ui/screen.hpp"

#include <array>
#include <string>
#include <vector>

// "642 g left"
std::string weight_left(const Spool& spool);
// Only "642 g", or "--".
std::string weight(const Spool& spool);
// Green, yellow below 300 g, and red below 200 g.
uint32_t weight_color(const Spool& spool);

// There is filament with a tag that belongs to no spool, and nothing says what it is.
bool needs_spool(const PrinterState& state, int tool);

// The spool of each toolhead.
class SpoolmanScreen : public Screen {
public:
    explicit SpoolmanScreen(Ui& ui);
    Section section() const override { return Section::filament; }
    void build() override;
    void update() override;

private:
    // The widgets of one toolhead.
    struct Card {
        lv_obj_t* level = nullptr;
        // At the top and in the middle of the scale.
        lv_obj_t* full = nullptr;
        lv_obj_t* half = nullptr;
        lv_obj_t* weight = nullptr;
        lv_obj_t* title = nullptr;
        // The number of the spool, or what a tap does while there is none.
        lv_obj_t* number = nullptr;
        lv_obj_t* detail = nullptr;
    };
    std::array<Card, tool_count> cards_{};
    // The page was built to say that Spoolman cannot be reached.
    bool unreachable_ = false;
};

// A list of spools. With a toolhead, a tap gives it the spool. Without one, a tap shows the spool.
class SpoolsScreen : public Screen {
public:
    explicit SpoolsScreen(Ui& ui, int tool = -1);
    Section section() const override { return Section::filament; }
    void build() override;
    void update() override;

protected:
    std::string hint() const override;

private:
    void fill();
    void add_row(int index, const Spool& spool);
    void turn_page(int direction);
    void show_matches(bool on);
    void choose(int id);
    // The toolhead that uses this spool, or -1.
    int user_of(int id) const;

    int tool_;
    // Only spools of the material at the toolhead. There may be none, or it may not be known.
    bool matches_ = true;
    bool has_matches_ = false;
    // Waits for the tag reader. A match closes the page.
    bool reading_ = false;
    int page_ = 0;
    int pages_ = 1;
    // What the list shows now.
    std::string shown_;
    lv_obj_t* list_ = nullptr;
    lv_obj_t* previous_ = nullptr;
    lv_obj_t* page_label_ = nullptr;
    lv_obj_t* following_ = nullptr;
};

// One spool. With a toolhead it follows the spool there, which can be changed or removed.
class SpoolScreen : public Screen {
public:
    SpoolScreen(Ui& ui, int id, int tool = -1);
    Section section() const override { return Section::filament; }
    void build() override;
    void update() override;

private:
    int current() const;
    std::string version() const;

    int id_;
    int tool_;
    std::string shown_;
};
