// Translates the interface with the language files that are installed on the printer.

#include "ui/translator.hpp"

#include "util/json.hpp"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <unistd.h>

namespace {
constexpr const char* english_code = "en-GB";
constexpr Translator::Language languages[]{
    {english_code, "English"}, {"de-DE", "German"}, {"es-ES", "Spanish"}, {"fr-FR", "French"},
    {"he-IL", "Hebrew"}, {"ja-JP", "Japanese"}, {"ko-KR", "Korean"}, {"pt-BR", "Portuguese"},
    {"ru-RU", "Russian"}, {"tr-TR", "Turkish"}, {"zh-CN", "Chinese (Simplified)"},
    {"zh-TW", "Chinese (Traditional)"}};

// Where this interface words something differently from the installed files: the key of the entry that means the
// same.
struct Alias {
    const char* english;
    const char* key;
};
constexpr Alias aliases[]{
    {"Resolved, Resume Printing", "resolve_continue_print"},
    {"Advanced options", "advanced_options"},
    {"Calibration completed", "cali_complete"},
    {"Cannot print yet", "cannot_print"},
    {"Checking build plate", "checking_plate_tip"},
    {"Checking toolheads", "checking_toolheads"},
    {"Cleaning nozzle", "cleaning_nozzle"},
    {"Attach", "take"},
    {"Attach toolhead", "take_extruder"},
    {"Park toolhead", "replace_extruder"},
    {"Park", "replace_extruder"},
    {"Device name", "device_name"},
    {"Empty", "not_filament"},
    {"Extrude", "EXTRUDE"},
    {"Extrude again", "extrude_again"},
    {"Extruding", "extruding"},
    {"Failed", "fail"},
    {"Feeding filament", "feeding"},
    {"Filament loaded", "filament_auto_load_finish"},
    {"Filament setup", "config_filament"},
    {"Forget saved network?", "delete_wifi_tip"},
    {"Heating nozzle", "nozzle_heating"},
    {"High flow", "high_flow"},
    {"Standard", "standard_flow"},
    {"Homing", "homing"},
    {"Keep printing", "continue"},
    {"Keep going", "continue"},
    {"Go back", "return_edit"},
    {"Is every nozzle free of dirt and leftover filament? Otherwise the offsets can be wrong.", "confirm_skip_clean_toolhead_tip"},
    {"Skip cleaning", "skip_clean"},
    {"This file does not say which filaments it needs, so it may not be made for this printer. The print can fail or damage the printer. "
     "Continue anyway?", "gcode_file_unknown_tip"},
    {"Resume", "recover"},
    {"Insert a USB drive first", "insert_usb"},
    {"Load filament", "load_material"},
    {"Loading", "auto_filament_loading"},
    {"Loading filament", "auto_loading_filament"},
    {"Manual loading", "manual_load"},
    {"Manual leveling complete", "manual_level_success"},
    {"Measuring motor resonance", "motor_denoising"},
    {"Measuring vibration", "calibrating_vibration"},
    {"Measuring toolhead offset", "extruder_cali"},
    {"No print files on a USB drive", "empty_gcode_file"},
    {"No files yet. Send one from your slicer, or connect a USB drive.", "empty_gcode_file"},
    {"No firmware file found", "empty_upgrade_file"},
    {"No messages. When something needs your attention, it is listed here.", "msg_empty"},
    {"No filament loaded", "not_filament"},
    {"Nozzle temperature", "nozzle_temp"},
    {"Password", "wifi_password"},
    {"Preheating bed", "bed_preheating"},
    {"Preheating chamber", "cavity_temp_adjusting"},
    {"Priming nozzle", "pre_extruding"},
    {"Print complete", "completed"},
    {"Print preferences", "print_preferences"},
    {"Continue the saved job?", "power_loss_restore_tip"},
    {"The printer lost power during a print. Continue the saved job?", "power_loss_restore_tip"},
    {"Purge", "flushing"},
    {"Purging old filament", "flushing"},
    {"Recover", "recover"},
    {"Refilling filament", "auto_reload_filament"},
    {"Restoring print", "power_loss_restoring_tip"},
    {"Resume", "recover"},
    {"Resuming print", "resuming_print"},
    {"Retract", "RETRACT"},
    {"Saved networks", "saved_network"},
    {"Scan for help", "scan_for_tip"},
    {"Checking bed", "bed_detecting"},
    {"Not now", "later"},
    {"Stop print", "abort_print"},
    {"Stop calibration?", "tip_exit_calibration"},
    {"Exit calibration?", "tip_exit_calibration"},
    {"Stop loading?", "exit_auto_load_filament_tip"},
    {"Stop unloading?", "exit_unloading_filament_tip"},
    {"Troubleshoot", "go_resolve"},
    {"Unloading filament", "filament_unloading"},
    {"Unloading failed", "unload_filament_fail"},
    {"Unload filament", "unload"},
    {"Turn on", "enable"},
    {"This can affect the quality of the print.", "lower_fan_speed_tip"},
    {"Less air passes through the filter then.", "lower_inner_fan_speed_tip"},
    {"The chamber is very warm, which can clog the extruder. Resume?", "cavity_temp_high"},
    {"AI monitoring sees less without the light. Turn it off?", "close_light_ai_tip"},
    {"Check that no print or tool is near the bed and the toolhead.", "move_z_tip"},
    {"Lubricate", "add_grease"},
    {"Open the filter cover, take the old filter out and put the new one in.", "change_filter_tip"},
    {"Put lithium grease on the 3 steel balls of each toolhead.", "add_grease_tip"},
    {"Wipe the contact pins of all toolheads and of the carriage with the cloth that came with the printer.", "clean_pogo_tip"},
    {"Export to USB", "export_to_usb"},
    {"Close root access", "close_open_root"},
    {"Maximum compatibility", "wifi_compatible"},
    {"Calibrate now", "go_calibrate"},
    {"Print cancelled", "print_cancelled"},
    {"Select the toolheads to unload.", "select_nozzle_unload_tip"},
    {"Temperature", "temperature"},
    {"Screen timeout", "close_screen_timeout"},
    {"Cooling nozzle", "extruder_cooling"},
    {"Use motor vibration compensation", "motor_denoise"},
    {"Disconnected", "disconnected"},
    {"Heated bed", "heat_bed_temperature"},
    {"Print speed", "print_speed"},
    {"Fans", "wind"},
    {"LED strip", "light"},
    {"Choose a file", "select_file"},
    {"Messages", "device_assist"},
    {"Printer", "local"},
    {"Try again", "retry"},
    {"Print again", "reprint"},
    {"Continue print", "recover"},
    {"Load by hand", "manual_load"},
    {"Install from a file", "local_upgrade"},
    {"Detection sensitivity", "sensitivity_tip"}};

// The same text in small letters. This interface and the installed files do not always agree on capitals.
std::string lowered(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
    return text;
}

// The installed font that has the letters of a language, or null when the fonts of the theme have them.
const char* font_file(const std::string& language)
{
    if (language == "he-IL") return "NotoSansHebrew-Regular.ttf";
    if (language == "ko-KR") return "NanumGothic-Regular.ttf";
    if (language == "zh-CN" || language == "zh-TW" || language == "ja-JP") return "HarmonyOS_Sans_SC_Regular.ttf";
    if (language == "ru-RU") return "Roboto-Medium.ttf";
    return nullptr;
}
}

// Starts in English. Nothing is read before a language is selected.
Translator::Translator(std::string resources, std::string additions)
    : resources_(std::move(resources)), additions_(std::move(additions))
{}

// Frees the fonts that were loaded.
Translator::~Translator()
{
    for (const auto& entry : fonts_) {
        if (entry.second) lv_tiny_ttf_destroy(entry.second);
    }
}

// The file with the strings of a language.
std::string Translator::locale_path(const std::string& code) const
{
    return resources_ + "/locales/" + code + ".json";
}

// English always works, even without any files.
std::vector<Translator::Language> Translator::available() const
{
    std::vector<Language> result;
    std::copy_if(std::begin(languages), std::end(languages), std::back_inserter(result), [this](const Language& language) {
        return language.code == std::string(english_code) || access(locale_path(language.code).c_str(), R_OK) == 0;
    });
    return result;
}

// Builds the table from English to the new language. The installed files share their keys, so the English file leads
// to the translation. Aliases and added translations come after that.
void Translator::select(const std::string& code)
{
    const bool known = std::any_of(std::begin(languages), std::end(languages),
                                   [&code](const Language& language) { return code == language.code; });
    if (!known) return;
    strings_.clear();
    composed_.clear();
    language_ = english_code;
    if (code == english_code) return;
    const auto english = json::load(locale_path(english_code));
    const auto local = json::load(locale_path(code));
    if (!json_object_is_type(english.get(), json_type_object) || !local) return;
    language_ = code;
    json_object_object_foreach(english.get(), key, entry) {
        const auto source = json::text(entry);
        const auto translated = json::text(json::get(local.get(), key));
        // Strings with placeholders are built differently here, so they stay in English.
        if (source.empty() || translated.empty() || translated.find('%') != std::string::npos) continue;
        strings_.emplace(source, translated);
        strings_.emplace(lowered(source), translated);
    }
    for (const auto& alias : aliases) {
        const auto translated = json::text(json::get(local.get(), alias.key));
        if (!translated.empty() && translated.find('%') == std::string::npos) strings_.emplace(alias.english, translated);
    }
    if (additions_.empty()) return;
    const auto added = json::load(additions_ + "/" + code + ".json");
    if (!json_object_is_type(added.get(), json_type_object)) return;
    json_object_object_foreach(added.get(), words, meaning) {
        const auto translated = json::text(meaning);
        if (!translated.empty()) strings_[words] = translated;
    }
}

// Reads one of the files with explanations, and keeps it.
const std::map<std::string, std::string>& Translator::texts(const std::string& file)
{
    const auto [item, inserted] = texts_.try_emplace(file);
    if (!inserted) return item->second;
    const auto document = json::load(resources_ + "/text/" + file + ".json");
    if (!json_object_is_type(document.get(), json_type_object)) return item->second;
    json_object_object_foreach(document.get(), key, value) item->second.emplace(key, json::text(value));
    return item->second;
}

// Looks in the current language first and then in English.
Translator::Explanation Translator::explain(const std::string& number, bool mainland)
{
    const auto find = [&number](const std::map<std::string, std::string>& all) {
        const auto found = all.find(number);
        return found == all.end() ? std::string() : found->second;
    };
    auto entry = find(texts("exception_" + language_));
    if (entry.empty()) entry = find(texts(std::string("exception_") + english_code));
    if (entry.empty()) return {};
    // "Title_Text"
    const auto split = entry.find('_');
    if (split == std::string::npos) return {"", entry, find(texts(mainland ? "qr_url_zh" : "qr_url_en"))};
    return {entry.substr(0, split), entry.substr(split + 1), find(texts(mainland ? "qr_url_zh" : "qr_url_en"))};
}

// Null if there is none for this text.
const std::string* Translator::find(const std::string& english) const
{
    auto found = strings_.find(english);
    if (found == strings_.end()) found = strings_.find(lowered(english));
    return found == strings_.end() ? nullptr : &found->second;
}

// Looks up the whole text, and then the parts of texts like "Estimated time: 2 h" or "Toolhead 1, new tag".
const std::string& Translator::translate(const std::string& english) const
{
    if (strings_.empty() || english.empty()) return english;
    const auto known = composed_.find(english);
    if (known != composed_.end()) return known->second;
    std::string result;
    if (const auto* whole = find(english)) {
        result = *whole;
    } else {
        for (std::size_t start = 0; start < english.size();) {
            auto end = std::min(english.find(": ", start), english.find(", ", start));
            end = std::min(end, english.size());
            const auto part = english.substr(start, end - start);
            const auto* meaning = find(part);
            result += (meaning ? *meaning : part) + english.substr(end, 2);
            start = end + 2;
        }
    }
    if (composed_.size() >= 200) composed_.clear();
    return composed_[english] = std::move(result);
}

// Loads a font when it is first needed. Falls back to the font of the theme if that fails.
const lv_font_t* Translator::font(const Face& face)
{
    const char* file = font_file(language_);
    if (!file) return face.font;
    // The fallback belongs to the loaded font, so another theme needs one of its own.
    const auto [item, inserted] = fonts_.try_emplace({file, face.font}, nullptr);
    if (inserted) {
        item->second = lv_tiny_ttf_create_file(("A:" + resources_ + "/font/" + file).c_str(), face.pixels);
        // The fonts of the theme also carry the interface symbols.
        if (item->second) item->second->fallback = face.font;
    }
    return item->second ? item->second : face.font;
}
