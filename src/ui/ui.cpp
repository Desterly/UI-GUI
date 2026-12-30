// The interface as a whole: the stack of open pages, and everything that can come up on any of them.

#include "ui/ui.hpp"

#include "device/storage.hpp"
#include "device/system.hpp"
#include "device/wifi.hpp"
#include "ui/screens/controls.hpp"
#include "ui/screens/filament.hpp"
#include "ui/screens/files.hpp"
#include "ui/screens/home.hpp"
#include "ui/screens/job.hpp"
#include "ui/screens/settings.hpp"

#include <fstream>
#include <unistd.h>

// Sets up the background and the shared parts. start() opens the first page.
Ui::Ui(lv_display_t* display, Moonraker& printer, const PrinterState& state, Options options)
    : printer_(printer), state_(state), options_(std::move(options)), root_(lv_display_get_screen_active(display)),
      translator_(options_.resources, options_.translations), settings_(options_.preferences), widgets_(display, translator_),
      dialogs_(root_, widgets_), menu_(widgets_, [this](Section section) { go(section); }, [this] { stack_.back()->emergency_stop(); }),
      alerts_(*this, root_, widgets_),
      sleeper_(display, widgets_, options_.display_power)
{
    lv_obj_set_scrollable(root_, false);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(root_, 0, 0);
    translator_.select(settings_.language());
}

// Deletes the widgets before the pages that they point to.
Ui::~Ui()
{
    // The widgets refer to the screens and the fonts, so they go first.
    lv_obj_clean(root_);
}

// Home is always at the bottom of the stack.
void Ui::start()
{
    push(std::make_unique<HomeScreen>(*this));
    if (settings_.root_access() && options_.system && !options_.system->ssh_running()) options_.system->set_ssh(true);
}

// Updates the page on top, then looks after everything that does not belong to a page.
void Ui::refresh()
{
    closed_.clear();
    if (!stack_.empty()) stack_.back()->refresh();
    if (!stack_.empty() && stack_.back()->section() != Section::none) menu_.update(state_.working());
    alerts_.update();
    update_prompts();
    update_cover();
    mark_update();
    start_wifi();
    return_home();
    const bool calibrating = std::any_of(state_.calibrations.begin(), state_.calibrations.end(), [](const auto& calibration) {
        return calibration.state == CalibrationResult::State::running;
    });
    const bool asked = prompt_ == Prompt::access || prompt_ == Prompt::recovery || alerts_.is_open();
    // Also during a pause, so that the display shows why a job waits. The timeout starts when the job has ended.
    const bool printing = settings_.awake_while_printing() && state_.active();
    sleeper_.update(settings_.screen_timeout(),
                    asked || calibrating || printing || (!stack_.empty() && stack_.back()->keep_awake()));
}

// During a print, only a pause counts: Home is the page of the print then. Problems and questions wait for the user. So
// does every page below the current one, such as a list of calibrations that goes on later.
bool Ui::settled() const
{
    if (stack_.size() < 2 || dialogs_.is_open() || alerts_.is_open()) return false;
    if (!state_.can_handle_filament() || state_.busy || state_.feeding.active()) return false;
    if (state_.active() && dynamic_cast<const PrintScreen*>(stack_.back().get())) return false;
    if (options_.storage && options_.storage->snapshot().busy) return false;
    return std::none_of(stack_.begin(), stack_.end(), [](const auto& screen) { return screen->stays_open(); });
}

// The time starts with the last touch, or when everything has ended if that was later.
void Ui::return_home()
{
    const auto timeout = static_cast<uint32_t>(settings_.home_timeout()) * 1000;
    if (!timeout || !settled()) {
        settled_at_ = lv_tick_get();
        return;
    }
    if (lv_tick_elaps(settled_at_) < timeout || lv_display_get_inactive_time(lv_obj_get_display(root_)) < timeout) return;
    settled_at_ = lv_tick_get();
    go(Section::home);
}

// Covers the page until the printer is ready. The user can go on without it.
void Ui::show_startup()
{
    auto* layer = dialogs_.open(LV_OPA_COVER);
    if (!layer) return;
    prompt_ = Prompt::startup;
    widgets_.spinner(layer, 212, 62, 56);
    startup_title_ = widgets_.text(layer, "", 20, 136, 440, theme().title, theme().ink);
    startup_text_ = widgets_.text(layer, "", 40, 172, 400, theme().body, theme().subtle, 4);
    for (auto* label : {startup_title_, startup_text_}) lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    startup_restart_ = widgets_.button(layer, "Restart Klipper", 14, 263, 221, 43, [this] { printer_.restart_klipper(); });
    widgets_.button(layer, "Go on without printer", 245, 263, 221, 43, [this] {
        startup_dismissed_ = true;
        dialogs_.close();
        prompt_ = Prompt::none;
    });
}

// Opens and closes the questions that can come up at any time: the start page, connection requests, and recovery
// after a power loss. Only one is open at a time.
void Ui::update_prompts()
{
    // A rebuilt screen, or an answer, closes the dialog.
    if (!dialogs_.is_open()) prompt_ = Prompt::none;
    if (state_.ready) startup_dismissed_ = false;
    if (state_.recovery != true) recovery_offered_ = false;

    const auto& requests = state_.access_requests;
    const auto wanted = [&requests] { return requests.empty() ? "" : requests.front().client; };
    const bool outdated = (prompt_ == Prompt::startup && state_.ready) ||
                          (prompt_ == Prompt::access && prompted_for_ != wanted()) ||
                          (prompt_ == Prompt::recovery && (state_.recovery != true || !state_.idle()));
    if (outdated) {
        dialogs_.close();
        prompt_ = Prompt::none;
    }
    if (prompt_ == Prompt::startup) {
        widgets_.set(startup_title_, state_.fault.empty() ? "Starting the printer" : "Printer stopped");
        widgets_.set(startup_text_, !state_.fault.empty() ? state_.fault : connection_text());
        Widgets::enable(startup_restart_, state_.connected && !state_.fault.empty());
    }
    if (dialogs_.is_open() || alerts_.is_open()) return;

    if (!state_.ready && !startup_dismissed_) {
        show_startup();
    } else if (!requests.empty()) {
        const auto& request = requests.front();
        const auto who = request.name.empty() ? request.client : request.name;
        const auto text = "A device on the local network asks to use the printer:\n" + who +
                          (request.app.empty() ? "" : "\n" + request.app);
        prompted_for_ = wanted();
        dialogs_.ask("Connection request", text, "Refuse", [this] { printer_.answer_access(false); },
                     "Allow", [this] { printer_.answer_access(true); });
        prompt_ = Prompt::access;
    } else if (state_.idle() && state_.recovery == true && !recovery_offered_) {
        recovery_offered_ = true;
        dialogs_.ask("Print recovery", "The printer lost power during a print. Continue the saved job?", "Not now", [] {},
                     "Continue", [this] {
            if (printer_.print(PrintAction::recover)) restart_at<PrintScreen>();
        });
        prompt_ = Prompt::recovery;
    }
}

// Says so when the top cover was taken off, and introduces it when it is connected for the first time.
void Ui::update_cover()
{
    // Nothing is known while Klipper is stopped, which says nothing about the cover.
    if (!state_.ready || !state_.purifier) return;
    if (cover_seen_ && !*state_.purifier) cover_lost_ = true;
    cover_seen_ = *state_.purifier;
    if (cover_seen_) cover_lost_ = false;
    if (dialogs_.is_open() || alerts_.is_open()) return;
    if (cover_lost_) {
        cover_lost_ = false;
        dialogs_.inform("Top cover", "The top cover was disconnected. Connect it again before you go on, for the best print quality.");
    } else if (cover_seen_ && !settings_.cover_introduced() && state_.idle() && stack_.size() == 1) {
        open<CoverGuideScreen>();
    }
}

// Each step is tried until it is accepted. An adapter can take a while to appear.
void Ui::start_wifi()
{
    if (wifi_mode_restored_ || !options_.wifi) return;
    if (!wifi_started_) {
        wifi_started_ = options_.wifi->enable(settings_.wifi_on());
        return;
    }
    if (!settings_.wifi_compatible()) {
        wifi_mode_restored_ = true;
        return;
    }
    const auto status = options_.wifi->snapshot();
    if (!status.compatible) return;
    wifi_mode_restored_ = *status.compatible || options_.wifi->set_compatible(true);
}

// Linux offers it as a small file.
std::string Ui::mac_address() const
{
    std::ifstream file(options_.mac_address);
    std::string address;
    file >> address;
    return address;
}

// The page below stays in memory and is built again when it comes back.
void Ui::push(std::unique_ptr<Screen> screen)
{
    stack_.push_back(std::move(screen));
    show_current();
}

// Leaves only Home.
void Ui::unwind()
{
    while (stack_.size() > 1) {
        closed_.push_back(std::move(stack_.back()));
        stack_.pop_back();
    }
}

// Tries again every few seconds, in case the printer did not take it.
void Ui::mark_update()
{
    const auto& progress = indicators().update.state;
    const bool start = progress == "upgrading" && state_.machine_state == MachineState::idle;
    const bool end = progress == "failed" && state_.machine_state == MachineState::upgrading;
    const auto now = std::chrono::steady_clock::now();
    if (!state_.ready || (!start && !end) || now - update_marked_at_ < std::chrono::seconds(3)) return;
    if (printer_.mark_updating(start)) update_marked_at_ = now;
}

// Asks the page first. It may want to save something, or only close a part of itself.
void Ui::back()
{
    if (stack_.size() < 2 || !stack_.back()->leave()) return;
    closed_.push_back(std::move(stack_.back()));
    stack_.pop_back();
    show_current();
}

// Every part starts at its main page. The home page of a printer that prints is the running print.
void Ui::go(Section section)
{
    // A page that only closed a part of itself, such as a selection, does not have to be asked again.
    if (!stack_.back()->leave() && dialogs_.is_open()) return;
    switch (section) {
    case Section::none: break;
    case Section::home: home(); break;
    case Section::control: restart_at<ControlsScreen>(); break;
    case Section::filament: restart_at<FilamentScreen>(); break;
    case Section::settings: restart_at<SettingsScreen>(); break;
    case Section::files: restart_at<FilesScreen>(); break;
    }
}

// Does not ask the pages in between.
void Ui::home()
{
    unwind();
    show_current();
}

// Tells the page that it is in front, and builds it.
void Ui::show_current()
{
    stack_.back()->open();
    rebuild();
}

// Deletes all widgets and lets the page on top create its own. The position of its list is kept, so that the user
// does not lose their place.
void Ui::rebuild()
{
    dialogs_.forget();
    alerts_.forget();
    if (shown_) {
        auto* list = Widgets::find_scroll(page_);
        shown_->scroll_ = list ? lv_obj_get_scroll_y(list) : 0;
    }
    shown_ = nullptr;
    lv_obj_clean(root_);
    Widgets::set_background(root_, theme().page);
    auto& screen = *stack_.back();
    const bool with_menu = screen.section() != Section::none;
    if (with_menu) menu_.build(root_, screen.section());
    page_ = widgets_.panel(root_, with_menu ? Menu::width : 0, 0, with_menu ? 480 - Menu::width : 480, 320);
    lv_obj_set_style_bg_opa(page_, LV_OPA_TRANSP, 0);
    screen.root_ = page_;
    screen.connection_ = screen.notice_ = screen.spinner_ = screen.stop_ = nullptr;
    screen.build();
    if (with_menu) menu_.update(state_.working());
    screen.refresh();
    // The refresh can have gone to another page, or built this one again.
    if (shown_ || stack_.back().get() != &screen) return;
    shown_ = &screen;
    if (auto* list = Widgets::find_scroll(page_)) {
        lv_obj_update_layout(list);
        lv_obj_scroll_to_y(list, screen.scroll_, LV_ANIM_OFF);
    }
}

// Pictures are found below the resource directory.
lv_obj_t* Ui::picture(lv_obj_t* parent, const std::string& name, int left, int top, int width, int height)
{
    return picture_file(parent, options_.resources + "/" + name, left, top, width, height);
}

// Loads a PNG or an animated GIF and scales it down to fit into the box, but never up. Returns null if the file is
// missing or damaged, so pages have to work without it.
lv_obj_t* Ui::picture_file(lv_obj_t* parent, const std::string& path, int left, int top, int width, int height)
{
    if (access(path.c_str(), R_OK) != 0) return nullptr;
    const auto source = "A:" + path;
    lv_obj_t* image = nullptr;
    int natural_width = 0;
    int natural_height = 0;
    if (path.size() > 4 && path.compare(path.size() - 4, 4, ".gif") == 0) {
#if LV_USE_GIF
        image = lv_gif_create(parent);
        lv_gif_set_src(image, source.c_str());
        if (!lv_gif_is_loaded(image)) {
            lv_obj_delete(image);
            return nullptr;
        }
        lv_obj_update_layout(image);
        natural_width = lv_obj_get_width(image);
        natural_height = lv_obj_get_height(image);
#else
        return nullptr;
#endif
    } else {
        lv_image_header_t header{};
        if (lv_image_decoder_get_info(source.c_str(), &header) != LV_RESULT_OK) return nullptr;
        image = lv_image_create(parent);
        lv_image_set_src(image, source.c_str());
        natural_width = header.w;
        natural_height = header.h;
    }
    if (natural_width < 1 || natural_height < 1) {
        lv_obj_delete(image);
        return nullptr;
    }
    lv_obj_set_clickable(image, false);
    const int box_width = widgets_.x(width);
    const int box_height = widgets_.y(height);
    const int scale = std::max(1, std::min({box_width * 256 / natural_width, box_height * 256 / natural_height, 256}));
    lv_obj_set_pos(image, widgets_.x(left), widgets_.y(top));
    lv_obj_set_size(image, box_width, box_height);
    lv_image_set_inner_align(image, LV_IMAGE_ALIGN_CENTER);
    lv_image_set_scale(image, static_cast<uint32_t>(scale));
    return image;
}

// Tells a missing connection from a printer that is still starting.
std::string Ui::connection_text() const
{
    if (state_.ready) return "Connected";
    return state_.connected ? "Waiting for Klipper" : "Disconnected";
}
