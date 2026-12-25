// Network pages.

#include "ui/screens/network.hpp"

#include "ui/screens/format.hpp"
#include "ui/ui.hpp"

#include <cstring>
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

// The name of a network and its protection.
std::string network_title(const WifiNetwork& network)
{
    return network.ssid + " | " + security_label(network.security);
}
}

// Asks for the current mode and code.
LanScreen::LanScreen(Ui& ui) : Screen(ui) { printer_.query(Query::account); }

// Three cards: the mode, the access code and the clients.
void LanScreen::build()
{
    header("Local Area Network");
    const auto line = [this](const char* title, int top) {
        auto* card = make_.panel(root_, 14, top, 376, 56);
        make_.text(card, title, 14, 5, 200, theme().small, theme().subtle);
        return card;
    };
    auto* mode = line("LAN Mode", 57);
    mode_ = make_.text(mode, "", 14, 27, 220, theme().strong, theme().ink);
    change_ = make_.button(mode, "", 244, 8, 122, 40, [this] {
        if (!state_.lan_mode) return;
        const bool lan = !*state_.lan_mode;
        dialogs_.confirm("LAN Mode", lan ? "Account services will disconnect in LAN Mode. Turn it on?" : "Turn LAN mode off and use the cloud again?",
                         lan ? "Turn on" : "Turn off",
                         [this, lan] { report(printer_.change_lan(lan)); });
    });
    auto* access = line("Access code", 119);
    code_ = make_.text(access, "", 14, 27, 220, theme().strong, theme().accent);
    refresh_ = make_.button(access, "Refresh", 244, 8, 122, 40, [this] {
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
    make_.button(root_, "Scan", 14, 56, 88, 40, [this] {
        say(ui_.wifi() && ui_.wifi()->scan() ? "" : "Wi-Fi scan unavailable");
    });
    make_.button(root_, "Saved", 110, 56, 88, 40, [this] { ui_.open<SavedNetworksScreen>(); });
    make_.button(root_, "Hidden", 206, 56, 88, 40, [this] { ui_.open<JoinNetworkScreen>(JoinNetworkScreen::Kind::hidden); });
    power_ = make_.button(root_, "Turn on", 302, 56, 88, 40, [this] { toggle_radio(); });
    link_ = make_.text(root_, "", 14, 111, 250, theme().small, theme().good);
    make_.button(root_, "Disconnect", 270, 103, 120, 34, [this] {
        say(ui_.wifi() && ui_.wifi()->disconnect() ? "" : "Could not disconnect");
    });
    list_ = make_.scroll(root_, 144, 96);
    compatible_ = make_.button(root_, "", 14, 247, 376, 38, [this] { toggle_compatible(); });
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
    dialogs_.confirm("Maximum Compatibility", on ? "Helps with some routers, but Wi-Fi gets slower. The connection drops for a moment. Turn it on?"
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
    make_.set_caption(compatible_, "Enable Maximum Compatibility: " + on_off(status_.compatible));
    Widgets::enable(compatible_, status_.compatible.has_value() && !status_.busy);
    if (filled_ && revision == status_.revision) return;
    filled_ = true;
    lv_obj_clean(list_);
    int index = 0;
    for (const auto& network : status_.networks) {
        make_.row(list_, index++, network_title(network), [this, network] {
            ui_.open<JoinNetworkScreen>(JoinNetworkScreen::Kind::nearby, network);
        });
    }
    if (!index) make_.text(list_, status_.busy ? "Checking networks..." : "Tap Scan to find nearby networks", 12, 10, 340,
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
        make_.row(list_, index++, network_title(network), [this, network] {
            ui_.open<JoinNetworkScreen>(JoinNetworkScreen::Kind::saved, network);
        });
    }
    if (!index) make_.text(list_, "No saved networks", 12, 10, 340, theme().small, theme().subtle);
}

// `network` is empty for a hidden one.
JoinNetworkScreen::JoinNetworkScreen(Ui& ui, Kind kind, WifiNetwork network)
    : Screen(ui), kind_(kind), network_(std::move(network))
{}

// What the radio is doing.
std::string JoinNetworkScreen::hint() const
{
    return ui_.wifi() ? ui_.wifi()->snapshot().message : unavailable;
}

// Hidden networks also ask for a name and the protection. Saved ones need no password, and can be forgotten.
void JoinNetworkScreen::build()
{
    const bool saved = kind_ == Kind::saved;
    const bool hidden = kind_ == Kind::hidden;
    header(saved ? "Saved network" : "Join Wi-Fi", false);
    ssid_ = password_ = security_ = nullptr;
    if (hidden) {
        ssid_ = make_.entry(root_, "Network name (SSID)", 14, 54, 273, 42, 32);
        security_ = make_.dropdown(root_, "WPA Personal\nWPA3 Personal\nOpen", 295, 54, 171, 42);
    } else {
        make_.text(root_, network_.ssid, 14, 57, 432, theme().title, theme().ink);
        make_.text(root_, security_label(network_.security), 14, 88, 440, theme().small, theme().subtle);
    }
    const bool supported = hidden || network_.security != WifiSecurity::unsupported;
    if (supported && !saved && (hidden || network_.security != WifiSecurity::open)) {
        password_ = make_.entry(root_, "Password", 14, 111, 268, 42, 64);
        lv_textarea_set_password_mode(password_, true);
        auto* reveal = make_.button(root_, LV_SYMBOL_EYE_OPEN, 288, 111, 48, 42, [] {});
        Widgets::on_click(reveal, [this, reveal] {
            const bool hide = !lv_textarea_get_password_mode(password_);
            lv_textarea_set_password_mode(password_, hide);
            make_.set_caption(reveal, hide ? LV_SYMBOL_EYE_OPEN : LV_SYMBOL_EYE_CLOSE);
        });
        std::vector<lv_obj_t*> fields;
        if (ssid_) fields.push_back(ssid_);
        fields.push_back(password_);
        make_.keyboard(root_, 158, 125, std::move(fields), [this] { join(); });
    }
    if (supported) make_.button(root_, saved ? "Reconnect" : "Join", 344, 111, 122, 42, [this] { join(); }, true);
    if (saved) {
        make_.button(root_, "Forget network", 14, 166, 215, 44, [this] {
            dialogs_.warn("Forget saved network?", "The printer will forget this wireless network.", "Forget", [this] {
                if (ui_.wifi() && ui_.wifi()->forget(network_)) ui_.back();
                else say("Could not forget network");
            });
        });
    }
    notice(290);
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

// Collects the fields and hands them to the radio. Our copy of the password is wiped afterwards.
void JoinNetworkScreen::join()
{
    auto network = network_;
    if (ssid_) {
        constexpr WifiSecurity modes[]{WifiSecurity::wpa, WifiSecurity::sae, WifiSecurity::open};
        network.ssid = lv_textarea_get_text(ssid_);
        network.security = modes[lv_dropdown_get_selected(security_)];
    }
    std::string password = password_ ? lv_textarea_get_text(password_) : "";
    const auto name = network.ssid;
    const bool accepted = ui_.wifi() && ui_.wifi()->join(std::move(network), password, kind_ == Kind::saved);
    explicit_bzero(password.data(), password.size());
    // The password stays in its field until it has worked, so that a typing error can be corrected.
    if (accepted) joining_ = name;
    say(accepted ? "" : "Check the network name and password, then try again.");
}
