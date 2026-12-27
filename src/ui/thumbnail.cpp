// The preview picture of a print file.

#include "ui/thumbnail.hpp"

#include <algorithm>

// LVGL may still have the decoded picture in its cache, under an address that is about to become invalid.
Thumbnail::~Thumbnail()
{
    lv_image_cache_drop(&image_);
}

// Pages call this each time they are built.
void Thumbnail::build(const Widgets& make, lv_obj_t* parent, int left, int top, int width, int height)
{
    width_ = width;
    height_ = height;
    frame_ = make.panel(parent, left, top, width, height);
    Widgets::set_background(frame_, theme().page);
}

// Replaces the picture. Scales it so that all of it fits into the frame.
void Thumbnail::show(const Widgets& make, const PlatePreview* plate)
{
    lv_obj_clean(frame_);
    lv_image_cache_drop(&image_);
    image_ = {};
    png_.clear();
    if (!plate || plate->png.empty() || !plate->width || !plate->height) {
        // A small frame looks better without the word.
        Widgets::show(frame_, width_ >= 100);
        auto* label = make.text(frame_, "No preview", 0, 0, width_, theme().small, theme().subtle);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_center(label);
        return;
    }
    Widgets::show(frame_, true);
    png_ = plate->png;
    image_.header.magic = LV_IMAGE_HEADER_MAGIC;
    image_.header.cf = LV_COLOR_FORMAT_RAW_ALPHA;
    image_.header.w = plate->width;
    image_.header.h = plate->height;
    image_.data_size = png_.size();
    image_.data = png_.data();
    auto* image = lv_image_create(frame_);
    lv_image_set_src(image, &image_);
    const int scale = std::min(make.x(width_ - 7) * 256 / static_cast<int>(plate->width),
                               make.y(height_ - 7) * 256 / static_cast<int>(plate->height));
    lv_image_set_scale(image, std::max(scale, 1));
    lv_obj_center(image);
}
