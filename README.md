# u1-gui

An alternative touchscreen interface for the Snapmaker U1, built on [LVGL](https://lvgl.io) 9.6. It is meant to feel familiar if you know the stock screen, while being open source, so that features can be added, changed and fixed.

![Home, Files, Filament setup, Print, Control and Filament](docs/images/screens.png)

> [!WARNING]
> **This is early work.** It moves motors and switches heaters, so stay close to the power switch when you try it, and use it at your own risk.

This is an independent project. It is not affiliated with, endorsed by or supported by Snapmaker.

## Features

- **Files:** local and USB files with thumbnails, multiple selection to delete or copy to USB, and sliced 3MF files with several plates.
- **Printing:** matching filaments to toolheads, progress and remaining time, pause, resume and stop, skipping objects, printing again, and recovery after a power loss.
- **Control:** temperatures, fans, speed, light, movement, homing, and picking up and parking toolheads.
- **Filament:** material and color for each toolhead, and loading or unloading several toolheads in turn.
- **Calibration:** toolhead offsets, bed leveling, vibration, motors, and manual leveling.
- **Settings:** Wi-Fi, LAN mode, print preferences, AI monitoring, storage, time-lapse videos, language, firmware updates from a USB drive, and maintenance guides.
- **Messages:** printer errors with an explanation and a help code to scan.

Additional features:

- An emergency stop button on the screen while the printer is working.
- An option to keep the screen on during a print.
- Restarting Klipper from the screen after an error.
- [Spoolman](https://github.com/Donkie/Spoolman): what is left on each spool and, with paxx12's firmware, choosing a spool for each toolhead and linking new RFID tags.
- Your own translations, without rebuilding.

### Not included

Anything related to Snapmaker accounts and proprietary calibrations. Use the stock interface for those functions.

## Requirements

- A Snapmaker U1. The main target is [paxx12's extended firmware](https://github.com/paxx12/SnapmakerU1-Extended-Firmware).
- SSH access to the printer, to copy the program to it.
- Linux or WSL to build it.

The program is one file with its libraries built in. It uses what the firmware already provides: Moonraker, `wpa_supplicant` for Wi-Fi, and Python 3 for thumbnails. Fonts, guide pictures and most translations are read from the printer and are not part of this repository.

## Building

Run these commands in the project directory. The build downloads LVGL, json-c and Paho MQTT C, so it needs an internet connection.

### For the printer, with Docker

This needs Docker with BuildKit and no other tools. On an x86-64 computer it cross-compiles.

```sh
docker build --platform linux/arm64 --output type=local,dest=dist-arm64 .
```

The result is `dist-arm64/u1-gui`.

### For the printer, without Docker

On Debian or Ubuntu, with CMake 3.22 or newer:

```sh
sudo apt install build-essential cmake ninja-build g++-aarch64-linux-gnu

cmake -S . -B build-arm64 -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE=cmake/aarch64-linux-gnu.cmake -DU1_GUI_STATIC=ON
cmake --build build-arm64 --target u1-gui
aarch64-linux-gnu-strip build-arm64/u1-gui
```

The result is `build-arm64/u1-gui`.

### Previewing on a computer

You can look at the main screens without a printer. This saves them as 480 × 320 PPM images, filled with sample data:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target u1-gui
build/u1-gui --preview build/preview
```

### Running the tests

The tests run the real program code against a simulated printer:

```sh
cmake -S . -B build-tests -G Ninja -DCMAKE_BUILD_TYPE=Debug -DU1_GUI_TESTS=ON
cmake --build build-tests
ctest --test-dir build-tests --output-on-failure
```

## Trying it on the printer

There is no installer yet. These steps put the program in the place of the stock interface until the next restart, without changing any firmware files. They are written for paxx12's firmware. Use a wired connection if you can, because the program takes over Wi-Fi when it starts.

The printer's `lmd` service starts the screen, and starts it again when it closes. Leave `lmd` running: it also runs the camera and the flow calculator, and flow calibration fails without it.

1. Make sure that nothing is printing, then copy the program to the printer. If an earlier copy is running, go back to the stock interface first (step 3).

   ```sh
   ssh root@PRINTER_IP 'cat > /tmp/u1-gui && chmod +x /tmp/u1-gui' < dist-arm64/u1-gui
   ```

2. Log in with `ssh root@PRINTER_IP`. Put this program in front of the stock one, then close the stock one so that `lmd` starts this one:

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
| `--no-power-down` | Turn the screen black instead of switching it off, for a screen that does not wake up when touched | |
| `--preview DIRECTORY` | Save pictures of the main screens and exit | |
| `--licenses` | Show the licenses of the built-in libraries and icons | |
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
| `src/ui` | Navigation, dialogs, translations and shared widgets |
| `src/ui/screens` | The screens |
| `src/ui/icons` | Icons for the bar on Home. After changing one, run `make_images.py` in this folder |
| `src/util` | JSON and file helpers |
| `tests` | Tests and the simulated printer |

To add a screen, derive a class from `Screen`, create its widgets in `build()` and keep them current in `update()`. Open it with `ui_.open<YourScreen>()`, and add the new `.cpp` file to `CMakeLists.txt`.

## Credits

- [LVGL](https://github.com/lvgl/lvgl), [json-c](https://github.com/json-c/json-c) and [Eclipse Paho MQTT C](https://github.com/eclipse-paho/paho.mqtt.c), which are built into the program
- [Material Design Icons](https://pictogrammers.com/library/mdi/) by Pictogrammers, for the bed, chamber, camera, cloud and Wi-Fi icons on Home (Apache License 2.0)
- [Montserrat](https://github.com/JulietaUla/Montserrat) and [Font Awesome](https://fontawesome.com), the text and symbols in LVGL's built-in fonts
- [Klipper](https://github.com/Klipper3d/klipper) and [Moonraker](https://github.com/Arksine/moonraker), which run the printer
- [paxx12's extended firmware](https://github.com/paxx12/SnapmakerU1-Extended-Firmware), which makes running other software on the U1 practical

## License

u1-gui is licensed under the [GNU General Public License v3.0](LICENSE). The built-in libraries and the Home icons have their own licenses, which `u1-gui --licenses` shows.
