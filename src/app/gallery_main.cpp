// Entry point of the preview program, which saves a picture of every screen. It runs on a computer and is not a part of
// what goes to the printer.

#include "app/gallery.hpp"
#include "lvgl.h"

#include <chrono>
#include <iostream>

int main(int argc, char** argv)
{
    if (argc != 2 || !argv[1][0] || argv[1][0] == '-') {
        std::cerr << "u1-gui-preview DIRECTORY\n";
        return 2;
    }
    lv_init();
    lv_tick_set_cb([] {
        return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    });
    return app::write_gallery(argv[1]);
}
