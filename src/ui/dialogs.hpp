// Dialogs: messages, questions, and ways to enter a value.

#pragma once

#include "ui/widgets.hpp"

#include <optional>
#include <vector>

// Modal panels over the current screen. Only one is open at a time.
class Dialogs {
public:
    Dialogs(lv_obj_t* root, const Widgets& widgets) : root_(root), make_(widgets) {}

    // An empty full-screen layer that blocks the screen behind it, or null if one is already open.
    lv_obj_t* open(lv_opa_t opacity = LV_OPA_80);
    // Closes the dialog that is open, if there is one.
    void close();
    // The screen was rebuilt, which already deleted any open dialog.
    void forget() { layer_ = nullptr; }
    // Puts the dialog above anything that was opened after it.
    void bring_to_front();

    // A message with nothing to decide.
    void inform(const std::string& title, const std::string& message);
    // `yes_label` names what happens, so that the answers cannot be mixed up.
    void confirm(const std::string& title, const std::string& message, const std::string& yes_label, Click yes,
                 const std::string& no_label = "Cancel");
    // A question whose answers both do something. The second one is highlighted, unless it is not what most people should
    // choose without thinking.
    void ask(const std::string& title, const std::string& message, const std::string& no_label, Click no,
             const std::string& yes_label, Click yes, bool recommended = true);
    // Like confirm(), for something that cannot be taken back.
    void warn(const std::string& title, const std::string& message, const std::string& yes_label, Click yes,
              const std::string& no_label = "Cancel");
    bool is_open() const { return layer_; }

    // A number to choose, and its limits.
    struct Range {
        int value;
        int low;
        int high;
        // For the + and - buttons of slide().
        int step;
        const char* unit = "";
        // Larger steps, for number().
        std::vector<int> steps = {};
        // Common values, for slide().
        std::vector<int> presets = {};
    };
    // A number typed on a keypad or changed in steps.
    void number(const std::string& title, Range range, std::function<void(int)> apply);
    // A number set with a slider.
    void slide(const std::string& title, Range range, std::function<void(int)> apply);

    // One entry of choose(). `color` adds a color sample.
    struct Choice {
        std::string title;
        std::function<void()> pick;
        bool selected = false;
        std::optional<uint32_t> color = {};
    };
    // A list to pick one entry from.
    void choose(const std::string& title, std::vector<Choice> choices);

private:
    // The panel that all dialogs start from. Null if another dialog is open.
    lv_obj_t* card(const std::string& title, int top, int height);

    lv_obj_t* root_;
    const Widgets& make_;
    lv_obj_t* layer_ = nullptr;
};
