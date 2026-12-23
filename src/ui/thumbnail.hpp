// The preview picture of a print file.

#pragma once

#include "preview/print_preview.hpp"
#include "ui/widgets.hpp"

// A framed PNG preview, scaled to fit.
class Thumbnail {
public:
    ~Thumbnail();
    // Creates the empty frame.
    void build(const Widgets& make, lv_obj_t* parent, int left, int top, int width, int height);
    // Null, or a plate without an image, shows a placeholder.
    void show(const Widgets& make, const PlatePreview* plate);

private:
    lv_obj_t* frame_ = nullptr;
    int width_ = 0;
    int height_ = 0;
    // LVGL does not copy the picture, so it is kept here for as long as it is shown.
    std::vector<unsigned char> png_;
    lv_image_dsc_t image_{};
};
