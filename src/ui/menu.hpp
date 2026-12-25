// The menu on the left of most pages.

#pragma once

#include "ui/glyphs.hpp"
#include "ui/widgets.hpp"

#include <functional>

// The parts of the interface. Every page belongs to one of them.
enum class Section {
    // Pages that need the whole display, or that have to be finished or left on purpose. They have no menu.
    none,
    home, control, filament, settings, files
};

// Leads to the main pages. The last place belongs to the files while the printer is idle, and to the emergency stop
// while it works, because files are of no use then.
class Menu {
public:
    static constexpr int width = 76;

    Menu(const Widgets& widgets, std::function<void(Section)> open, Click emergency_stop)
        : make_(widgets), open_(std::move(open)), emergency_stop_(std::move(emergency_stop))
    {}
    // Marks the part that the page belongs to.
    void build(lv_obj_t* parent, Section current);
    // Swaps the last button. Only call this while the menu is shown.
    void update(bool working);

private:
    lv_obj_t* add(lv_obj_t* parent, int place, Glyph glyph, const char* title, Click action);
    static void paint(lv_obj_t* button, uint32_t background, uint32_t pressed, uint32_t ink);

    const Widgets& make_;
    std::function<void(Section)> open_;
    Click emergency_stop_;
    lv_obj_t* files_ = nullptr;
    lv_obj_t* stop_ = nullptr;
};
