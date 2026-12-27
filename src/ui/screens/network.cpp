// Network pages.

#include "ui/screens/network.hpp"

#include "ui/screens/format.hpp"
#include "ui/ui.hpp"

#include <cstring>
#include <iterator>
#include <utility>

namespace {
constexpr const char* unavailable = "Wi-Fi service is unavailable";

// The usual name for a kind of protection.
const char* security_label(WifiSecurity security)
{
    switch (security) {
    case WifiSecurity::open: return "Open";
    case WifiSecurity::wpa: return "WPA Personal";
    case WifiSecurity::sae: return "WPA3 Personal";
    default: return "Unsupported security";
    }
}

// The choices for a hidden network, in the order of the list.
constexpr WifiSecurity hidden_modes[]{WifiSecurity::wpa, WifiSecurity::sae, WifiSecurity::open};
}

// Asks for the current mode and code.
LanScreen::LanScreen(Ui& ui) : Screen(ui) { printer_.query(Query::account); }

// Three cards: the mode, the access code and the clients.
void LanScreen::build()
{
    header("Local area network");
    const auto line = [this](const char* title, int top) {
        auto* card = make_.panel(root_, 14, top, 376, 56);
        make_.text(card, title, 14, 5, 200, theme().small, theme().subtle);
        return card;
    };
    auto* mode = line("LAN mode", 57);
    mode_ = make_.text(mode, "", 14, 27, 220, theme().strong, theme().ink);
    change_ = make_.button(mode, "", 244, 8, 122, 40, [this] {
        if (!state_.lan_mode) return;
        const bool lan = !*state_.lan_mode;
        dialogs_.confirm("LAN mode", lan ? "Account services will disconnect in LAN mode. Turn it on?" : "Turn LAN mode off and use the cloud again?",
                         lan ? "Turn on" : "Turn off",
                         [this, lan] { report(printer_.change_lan(lan)); });
    });
    auto* access = line("Access code", 119);
    code_ = make_.text(access, "", 14, 27, 220, theme().strong, theme().ink);
    refresh_ = make_.button(access, "New code", 244, 8, 122, 40, [this] {
        dialogs_.confirm("New access code?", "Programs that use the old code have to be connected again.", "New code",
                         [this] { report(printer_.query(Query::access_code)); });
    });
    auto* clients = line("Connected clients", 181);
    clients_ = make_.text(clients, "", 14, 27, 220, theme().strong, theme().ink);
    disconnect_ = make_.button(clients, "Disconnect", 244, 8, 122, 40, [this] {
        dialogs_.confirm("Disconnect", "Disconnect every client on the local network?", "Disconnect", [this] { report(printer_.disconnect_clients()); });
    });
    notice(249, 14, 0, 2);
}

// Fills in the values, and disables what makes no sense now.
void LanScreen::update()
{
    make_.set(mode_, on_off(state_.lan_mode));
    make_.set_caption(change_, state_.lan_mode == true ? "Turn off" : "Turn on");
    make_.set(code_, state_.access_code.empty() ? "--" : state_.access_code);
    make_.set(clients_, reading(state_.clients, ""));
    Widgets::enable(change_, state_.lan_mode.has_value() && state_.idle());
    Widgets::enable(refresh_, state_.connected);
    Widgets::enable(disconnect_, state_.clients.value_or(0) > 0);
}

// Starts looking for networks right away.
NetworkScreen::NetworkScreen(Ui& ui) : Screen(ui)
{
    if (ui_.wifi()) ui_.wifi()->scan();
}

// The list stays empty until the radio has found something.
void NetworkScreen::build()
{
    header("Wi-Fi", false);
    auto* radio = make_.panel(root_, 14, 56, 376, 46);
    link_ = make_.text(radio, "", 14, 13, 232, theme().body, theme().good);
    power_ = make_.button(radio, "Turn on", 254, 3, 118, 40, [this] { toggle_radio(); });
    scan_ = make_.button(root_, "Scan", 14, 108, 88, 40, [this] {
        say(ui_.wifi() && ui_.wifi()->scan() ? "" : "Wi-Fi scan unavailable");
    });
    make_.button(root_, "Saved", 110, 108, 88, 40, [this] { ui_.open<SavedNetworksScreen>(); });
    make_.button(root_, "Hidden", 206, 108, 88, 40, [this] { ui_.open<JoinNetworkScreen>(JoinNetworkScreen::Kind::hidden); });
    disconnect_ = make_.button(root_, "Disconnect", 302, 108, 88, 40, [this] {
        say(ui_.wifi() && ui_.wifi()->disconnect() ? "" : "Could not disconnect");
    });
    list_ = make_.scroll(root_, 154, 96);
    auto* option = make_.tile(root_, 14, 254, 376, 34, [this] { toggle_compatible(); });
    make_.text(option, "Maximum compatibility", 14, 7, 280, theme().body, theme().ink);
    compatible_ = make_.text(option, "", 302, 7, 60, theme().body, theme().subtle);
    Widgets::align_right(compatible_);
    notice(292);
    filled_ = false;
}

// What the radio is doing.
std::string NetworkScreen::hint() const
{
    return ui_.wifi() ? status_.message : unavailable;
}

// Only switching it off asks first.
void NetworkScreen::toggle_radio()
{
    if (!ui_.wifi()) return;
    if (status_.enabled) {
        dialogs_.confirm("Turn Wi-Fi off?", "This will disconnect the printer from its wireless network.", "Turn off", [this] {
            const bool accepted = ui_.wifi()->enable(false);
            if (accepted) ui_.settings().save_wifi_on(false);
            say(accepted ? "" : "Could not turn Wi-Fi off");
        });
    } else {
        const bool accepted = ui_.wifi()->enable(true);
        if (accepted) ui_.settings().save_wifi_on(true);
        say(accepted ? "" : "Could not turn Wi-Fi on");
    }
}

// The connection drops for a moment, so it asks first.
void NetworkScreen::toggle_compatible()
{
    if (!ui_.wifi() || !status_.compatible) return;
    const bool on = !*status_.compatible;
    dialogs_.confirm("Maximum compatibility", on ? "Helps with some routers, but Wi-Fi gets slower. The connection drops for a moment. Turn it on?"
                                                 : "The connection drops for a moment. Turn it off?", on ? "Turn on" : "Turn off", [this, on] {
        const bool accepted = ui_.wifi()->set_compatible(on);
        if (accepted) ui_.settings().save_wifi_compatible(on);
        say(accepted ? "" : "Wi-Fi is busy. Try again.");
    });
}

// Builds the list again when the radio reports something new.
void NetworkScreen::update()
{
    const auto revision = status_.revision;
    if (ui_.wifi()) status_ = ui_.wifi()->snapshot();
    make_.set(link_, status_.connected.empty() ? (status_.enabled ? "Not connected" : "Wi-Fi off")
                                                     : "Connected to " + status_.connected);
    Widgets::set_text_color(link_, status_.connected.empty() ? theme().subtle : theme().good);
    make_.set_caption(power_, status_.enabled ? "Turn off" : "Turn on");
    Widgets::enable(power_, ui_.wifi() != nullptr);
    Widgets::enable(scan_, status_.enabled);
    Widgets::enable(disconnect_, !status_.connected.empty());
    make_.set_switch(compatible_, status_.compatible);
    Widgets::enable(lv_obj_get_parent(compatible_), status_.compatible.has_value() && !status_.busy);
    if (filled_ && revision == status_.revision) return;
    filled_ = true;
    lv_obj_clean(list_);
    int index = 0;
    for (const auto& network : status_.networks) {
        auto* protection = make_.value_row(list_, index++, network.ssid, [this, network] {
            ui_.open<JoinNetworkScreen>(JoinNetworkScreen::Kind::nearby, network);
        }, 150, true);
        make_.set(protection, security_label(network.security));
    }
    if (!index) make_.text(list_, !status_.enabled ? "Turn Wi-Fi on to find networks." : status_.busy ? "Looking for networks..." : "Tap Scan to find nearby networks.", 12, 10, 340,
                           theme().small, theme().subtle);
}

// The list is filled when the radio has answered.
void SavedNetworksScreen::build()
{
    header("Saved networks", false);
    list_ = make_.scroll(root_, 56, 222);
    notice(289);
    filled_ = false;
}

// What the radio is doing.
std::string SavedNetworksScreen::hint() const
{
    return ui_.wifi() ? status_.message : unavailable;
}

// Builds the list again when the radio reports something new.
void SavedNetworksScreen::update()
{
    const auto revision = status_.revision;
    if (ui_.wifi()) status_ = ui_.wifi()->snapshot();
    if (filled_ && revision == status_.revision) return;
    filled_ = true;
    lv_obj_clean(list_);
    int index = 0;
    for (const auto& network : status_.saved) {
        auto* protection = make_.value_row(list_, index++, network.ssid, [this, network] {
            ui_.open<JoinNetworkScreen>(JoinNetworkScreen::Kind::saved, network);
        }, 150, true);
        make_.set(protection, security_label(network.security));
    }
    if (!index) make_.text(list_, "No saved networks. The printer remembers a network once you join it.", 12, 10, 340, theme().small, theme().subtle, 2);
}

// `network` is empty for a hidden one.
JoinNetworkScreen::JoinNetworkScreen(Ui& ui, Kind kind, WifiNetwork network)
    : Screen(ui), kind_(kind), network_(std::move(network))
{
    // By far the most common kind.
    if (kind_ == Kind::hidden && network_.ssid.empty()) network_.security = WifiSecurity::wpa;
}

// What the radio is doing.
std::string JoinNetworkScreen::hint() const
{
    return ui_.wifi() ? ui_.wifi()->snapshot().message : unavailable;
}

// A keyboard needs most of the display, so a hidden network is asked for in two steps: its name, and then its password on
// the same page as for any other network. Saved ones need no password, and can be forgotten.
void JoinNetworkScreen::build()
{
    ssid_ = password_ = security_ = nullptr;
    const auto security = network_.security;
    if (kind_ == Kind::hidden) {
        build_name();
    } else if (kind_ == Kind::nearby && security != WifiSecurity::unsupported && security != WifiSecurity::open) {
        build_password();
    } else {
        build_details();
    }
}

// The name of a hidden network, and how it is protected.
void JoinNetworkScreen::build_name()
{
    header("Join Wi-Fi", false);
    ssid_ = make_.entry(root_, "Network name (SSID)", 14, 56, 206, 43, 32);
    lv_textarea_set_text(ssid_, network_.ssid.c_str());
    security_ = make_.dropdown(root_, "WPA Personal\nWPA3 Personal\nOpen", 228, 56, 140, 43);
    for (uint32_t index = 0; index < std::size(hidden_modes); ++index) {
        if (hidden_modes[index] == network_.security) lv_dropdown_set_selected(security_, index);
    }
    make_.button(root_, "Next", 376, 56, 90, 43, [this] { name_done(); }, true);
    notice(103);
    make_.keyboard(root_, 122, 192, {ssid_}, [this] { name_done(); });
}

void JoinNetworkScreen::build_password()
{
    header("Join " + network_.ssid, false);
    password_ = make_.entry(root_, "Password", 14, 56, 268, 43, 64);
    lv_textarea_set_password_mode(password_, true);
    auto* reveal = make_.button(root_, LV_SYMBOL_EYE_OPEN, 290, 56, 48, 43, [] {});
    Widgets::on_click(reveal, [this, reveal] {
        const bool hide = !lv_textarea_get_password_mode(password_);
        lv_textarea_set_password_mode(password_, hide);
        make_.set_caption(reveal, hide ? LV_SYMBOL_EYE_OPEN : LV_SYMBOL_EYE_CLOSE);
    });
    make_.button(root_, "Join", 346, 56, 120, 43, [this] { join(); }, true);
    notice(103);
    make_.keyboard(root_, 122, 192, {password_}, [this] { join(); });
}

// A network that needs no password now.
void JoinNetworkScreen::build_details()
{
    const bool saved = kind_ == Kind::saved;
    header(saved ? "Saved network" : "Join Wi-Fi", false);
    make_.text(root_, network_.ssid, 14, 57, 432, theme().title, theme().ink);
    make_.text(root_, security_label(network_.security), 14, 88, 440, theme().small, theme().subtle);
    if (network_.security != WifiSecurity::unsupported) {
        make_.button(root_, saved ? "Reconnect" : "Join", 344, 111, 122, 44, [this] { join(); }, true);
    }
    if (saved) {
        make_.button(root_, "Forget network", 14, 111, 215, 44, [this] {
            dialogs_.warn("Forget saved network?", "The printer will forget this wireless network.", "Forget", [this] {
                if (ui_.wifi() && ui_.wifi()->forget(network_)) ui_.back();
                else say("Could not forget network");
            });
        });
    }
    notice(290);
}

// An open network can be joined right away. The name is kept for when the user comes back to correct it.
void JoinNetworkScreen::name_done()
{
    network_.ssid = lv_textarea_get_text(ssid_);
    network_.security = hidden_modes[lv_dropdown_get_selected(security_)];
    if (network_.ssid.empty()) say("Enter the name of the network first.");
    else if (network_.security == WifiSecurity::open) join();
    else ui_.open<JoinNetworkScreen>(Kind::nearby, network_);
}

// Clears the password once it has worked.
void JoinNetworkScreen::update()
{
    if (joining_.empty() || !ui_.wifi()) return;
    const auto status = ui_.wifi()->snapshot();
    if (status.busy || status.connected != joining_) return;
    joining_.clear();
    if (password_) lv_textarea_set_text(password_, "");
}

// Hands the network and the password to the radio. Our copy of the password is wiped afterwards.
void JoinNetworkScreen::join()
{
    auto network = network_;
    std::string password = password_ ? lv_textarea_get_text(password_) : "";
    const auto name = network.ssid;
    const bool accepted = ui_.wifi() && ui_.wifi()->join(std::move(network), password, kind_ == Kind::saved);
    explicit_bzero(password.data(), password.size());
    // The password stays in its field until it has worked, so that a typing error can be corrected.
    if (accepted) joining_ = name;
    say(accepted ? "" : "Check the network name and password, then try again.");
}
