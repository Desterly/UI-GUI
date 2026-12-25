// The icons for the camera, the cloud and Wi-Fi, which several pages show.

#pragma once

#include "ui/glyphs.hpp"

#include <array>

class Ui;

// Three small icons. A tap on them explains the state of the printer in words.
class StatusIcons {
public:
    void build(Ui& ui, lv_obj_t* parent, int left, int top);
    void update(const Ui& ui) const;

private:
    std::array<lv_obj_t*, 3> icons_{};
};

// Temperatures and connections, over the current screen.
void show_printer_status(Ui& ui);
