// Translations and the fonts that go with them.

#pragma once

#include "lvgl.h"
#include "ui/theme.hpp"

#include <map>
#include <string>
#include <utility>
#include <vector>

// Interface text in the languages installed on the printer. English is the source language and the
// fallback for anything the firmware has no string for.
class Translator {
public:
    // The firmware's explanation of a message code.
    struct Explanation {
        std::string title;
        std::string text;
        // A help page, or empty.
        std::string help;
    };

    // A language to choose, with its name in English.
    struct Language {
        const char* code;
        const char* name;
    };

    // `additions` is a directory of LANGUAGE.json files. Their keys are the English text on the screen,
    // and they win over the firmware's strings.
    explicit Translator(std::string resources = "/home/lava/resource", std::string additions = {});
    ~Translator();
    Translator(const Translator&) = delete;
    Translator& operator=(const Translator&) = delete;

    // The languages this printer has strings for.
    std::vector<Language> available() const;
    // The code of the current language, such as "de-DE".
    const std::string& current() const { return language_; }
    // Falls back to English when the strings cannot be read.
    void select(const std::string& code);
    // Returns the text unchanged when there is no translation.
    const std::string& translate(const std::string& english) const;
    // Empty when the printer has no text for this number. `mainland` selects the help pages for China.
    Explanation explain(const std::string& number, bool mainland = false);
    // The font itself, or one of the same size that covers the current language.
    const lv_font_t* font(const Face& face);

private:
    const std::string* find(const std::string& english) const;
    std::string locale_path(const std::string& code) const;

    std::string resources_;
    std::string additions_;
    std::string language_ = "en-GB";
    // From English to the current language. Texts from the printer are also listed in small letters.
    std::map<std::string, std::string> strings_;
    // Texts that were already translated or put together.
    mutable std::map<std::string, std::string> composed_;
    // Read when first needed.
    std::map<std::string, std::map<std::string, std::string>> texts_;
    const std::map<std::string, std::string>& texts(const std::string& file);
    // Fonts that were loaded, by file and the font of the theme that they stand in for.
    std::map<std::pair<std::string, const lv_font_t*>, lv_font_t*> fonts_;
};
