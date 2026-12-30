# U1-GUI

While the stock Snapmaker UI touchscreen interface works well, given that it's closed source it makes it difficult to make meaningful modifications or enhancements.  This was built as an opensource alternative. 

![Home, Printing, Files, Filament, Control and Movement](docs/images/screens.png)

> [!WARNING]
> This is an independent project. It is not affiliated with, endorsed by or supported by Snapmaker.  While installing custom software does not automatically void the product warranty, any damage caused by or attributable to the installation or use of custom firmware is not covered under warranty. Use at your own risk. See Snapmaker Terms of Use for details.

> Custom firmware and software is intended for users with appropriate technical knowledge. Ensure you understand the implications before proceeding.

## Features

- **Files:** local and USB files with thumbnails, multiple selection to delete or copy to USB, and sliced 3MF files with several plates.
- **Printing:** matching filaments to toolheads, progress and remaining time, pause, resume and stop, skipping objects, printing again, and recovery after a power loss.
- **Control:** temperatures, fans, speed, light, movement, homing, and picking up and parking toolheads.
- **Filament:** material and color for each toolhead, and loading or unloading several toolheads in turn.
- **Calibration:** toolhead offsets, bed leveling, vibration, motors, and manual leveling.
- **Settings:** Wi-Fi, LAN mode, print preferences, AI monitoring, storage, time-lapse videos, language, firmware updates from a USB drive, and maintenance guides.
- **Messages:** printer errors with an explanation and a help code to scan.

Additional features:

- A menu on every main page, with an emergency stop in it while the printer is working.
- Dials for temperatures, speeds and progress.
- An option to keep the screen on during a print.
- Restarting Klipper from the screen after an error.
- [Spoolman](https://github.com/Donkie/Spoolman): what is left on each spool and, with paxx12's firmware, choosing a spool for each toolhead and linking new RFID tags.
- Your own translations, without rebuilding.

### Not included

Anything related to Snapmaker accounts and proprietary calibrations.

## Requirements

- A Snapmaker U1. The GUI has only been tested on [paxx12's extended firmware](https://github.com/paxx12/SnapmakerU1-Extended-Firmware).

The GUI is only one file, containing all needed libraries to operate.  Screens execute default printer functions by means of: Moonraker, `wpa_supplicant` for Wi-Fi, and Python 3 for thumbnails. Guide pictures, most translations, and the fonts for languages that do not use the Latin alphabet are read from the printer firmware and are not part of this repository.

## Building

A Linux distribution (or WSL) is required to build.
The build downloads all needed components: LVGL, json-c and Paho MQTT C.

### Build With Docker
Docker with BuildKit is required. Cross-compilation is handled by the docker image.

```sh
docker build --platform linux/arm64 --output type=local,dest=dist-arm64 .
```
### Without Docker

Install the needed packages first. The following are for Debian and Ubuntu. CMake 3.22 or newer is required:

```sh
sudo apt update
sudo apt install build-essential cmake ninja-build ca-certificates g++-aarch64-linux-gnu python3
```

| Package | Used for |
| --- | --- |
| `build-essential`, `cmake`, `ninja-build` | Every build |
| `ca-certificates` | Downloading the libraries |
| `g++-aarch64-linux-gnu` | Building the appropriate ARM binary |
| `python3` | Running the tests |

Compile the GUI (ARM format):

```sh
cmake -S . -B build-arm64 -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE=cmake/aarch64-linux-gnu.cmake -DU1_GUI_STATIC=ON
cmake --build build-arm64 --target u1-gui
mkdir -p dist-arm64
aarch64-linux-gnu-strip build-arm64/u1-gui -o dist-arm64/u1-gui
```

### Output
Both Docker and local builds the compiled gui will be in `dist-arm64/u1-gui`

### Previewing on a computer

Screens can be visualized without a printer. This saves them as 480 × 320 PPM images, filled with sample data. This is currently only built outside of Docker.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target u1-gui
build/u1-gui --preview build/preview
```

### Running the tests

The tests run against a simulated printer. They need the same packages, and take a few minutes:

```sh
cmake -S . -B build-tests -G Ninja -DCMAKE_BUILD_TYPE=Debug -DU1_GUI_TESTS=ON
cmake --build build-tests
ctest --test-dir build-tests --output-on-failure
```

## Trying it out

The steps below will temporarily enable the GUI until the next printer restart.  No actual changes are made to the firmware. To make it a permanent, build it directly into the paxx12 firmware by following [build it into paxx12's firmware](packaging/paxx12/README.md). 

### Background
The printer's `lmd` service starts the screen, and restarts it again when it closes. Leave `lmd` running as it controls other critical functions.

### Installation
1. Make sure that nothing is printing, then copy the GUI to the printer. If an earlier copy is running, go back to the stock interface first (step 3).

   ```sh
   ssh root@PRINTER_IP 'cat > /tmp/u1-gui && chmod +x /tmp/u1-gui' < dist-arm64/u1-gui
   ```

2. Log in with `ssh root@PRINTER_IP`. Mount this in place of the stock GUI, then kill the current process. `lmd` will auto restart the GUI:

   ```sh
   mount -o ro --bind /tmp/u1-gui /usr/bin/gui
   killall gui
   ```

3. To go back, restart the printer, or run:

   ```sh
   umount -l /usr/bin/gui
   killall gui
   ```

### Options

| Option | Meaning | Default |
| --- | --- | --- |
| `--fb PATH` | Display | `/dev/fb0` |
| `--touch PATH` | Touch input | Detected |
| `--socket PATH` | Moonraker socket | `/home/lava/printer_data/comms/moonraker.sock` |
| `--preferences PATH` | Where the screen settings are saved | `/home/lava/printer_data/config/u1-gui-timeout` |
| `--no-power-down` | Only draw a sleeping screen black, and leave its backlight on | |
| `--preview DIRECTORY` | Save pictures of the main screens and exit | |
| `--licenses` | Show the licenses of the built-in libraries, icons and fonts | |
| `--version`, `--help` | Show the version or the options | |

## Translations

The interface uses the languages installed on the printer and shows English where a text is missing. To add or replace texts, put a JSON file named after the language on the printer, such as `/home/lava/printer_data/config/u1-gui-locales/de-DE.json`:

```json
{
  "Ready to print": "Druckbereit",
  "Settings": "Einstellungen"
}
```

## Contributing

Bug reports, translations and pull requests are welcome. Please run the tests before you send a change.

| Path | Contents |
| --- | --- |
| `src/app` | Display, touch and the preview |
| `src/printer` | Printer state and the Moonraker connection |
| `src/device` | Wi-Fi, USB export and other system functions |
| `src/preview` | Reading thumbnails and 3MF plates |
| `src/ui` | Navigation, the menu, dialogs, translations and shared widgets |
| `src/ui/screens` | The screens |
| `src/ui/themes` | Colors, fonts and corners of each theme |
| `src/ui/fonts` | Fonts of the themes. After changing one, run `make_fonts.sh` in this folder |
| `src/ui/icons` | Icons. After changing one, run `make_images.py` in this folder |
| `src/util` | JSON and file helpers |
| `packaging/paxx12` | Adds u1-gui to a build of paxx12's firmware |
| `tests` | Tests and the simulated printer |

To add a screen, create a new class derived from `Screen`, create its widgets in `build()` and keep them current in `update()`. Open it with `ui_.open<YourScreen>()`, and add the new `.cpp` file to `CMakeLists.txt`. A page that returns a `section()` is shown next to the menu, which leaves it 404 of the 480 pixels. Other pages get the whole display.

Pages never name a color or a font of their own. They ask the theme for a role, such as `theme().accent` or `theme().title`. To add a theme, describe it in a file like `src/ui/themes/gauges.cpp`, list it in `src/ui/theme.cpp`, and add the file to `CMakeLists.txt`. A test checks that every page follows the theme.

## Credits

- [LVGL](https://github.com/lvgl/lvgl), [json-c](https://github.com/json-c/json-c) and [Eclipse Paho MQTT C](https://github.com/eclipse-paho/paho.mqtt.c), which are built into the program
- [Material Design Icons](https://pictogrammers.com/library/mdi/) by Pictogrammers, for the icons (Apache License 2.0)
- [Saira Semi Condensed](https://github.com/Omnibus-Type/Saira) by Omnibus-Type, for the text (SIL Open Font License 1.1)
- [Montserrat](https://github.com/JulietaUla/Montserrat) and [Font Awesome](https://fontawesome.com), the symbols in LVGL's built-in fonts
- [Klipper](https://github.com/Klipper3d/klipper) and [Moonraker](https://github.com/Arksine/moonraker), which run the printer
- [paxx12's extended firmware](https://github.com/paxx12/SnapmakerU1-Extended-Firmware), which makes running other software on the U1 practical
- [Snapmaker](https://www.snapmaker.com) for the great printer

## License

u1-gui is licensed under the [GNU General Public License v3.0](LICENSE). The built-in libraries, icons and fonts have their own licenses, which `u1-gui --licenses` shows.
