# u1-gui in paxx12's extended firmware

These files add u1-gui to a build of [paxx12's extended firmware](https://github.com/paxx12/SnapmakerU1-Extended-Firmware). They form a [mod](https://github.com/paxx12/SnapmakerU1-Extended-Firmware/blob/develop/docs/mods.md): a folder of new files next to theirs. None of their files change, so updating the firmware project does not cause conflicts.

The result starts with the stock screen. You choose u1-gui in Firmware Config, in the same setting that offers HelixScreen.

| File | What it does |
| --- | --- |
| `install.sh` | Copies the mod and the finished program into the firmware project |
| `overlay/…/scripts/01-install-u1-gui.sh` | Puts the program into the firmware as `/usr/local/bin/u1-gui` |
| `overlay/…/lmd.d/31-u1-gui.sh` | Starts u1-gui instead of the stock screen when it is selected, and connects to Wi-Fi |
| `overlay/…/functions/27_settings_…_u1_gui.yaml` | Adds u1-gui to the **Touchscreen GUI** setting |

## What you need

- Linux, or WSL on Windows. Keep the firmware project on the Linux side, such as in your home directory. The build stops on a Windows drive (`/mnt/c`), because file owners get lost there.
- Docker. On an x86-64 computer it also has to run ARM programs. Docker Desktop can do that already. Elsewhere, run this once after each restart:

  ```sh
  docker run --privileged --rm tonistiigi/binfmt --install arm64
  ```

- Several GB of free space, and an internet connection. The build downloads the stock firmware.

## Building

1. Build u1-gui for the printer. In the u1-gui project:

   ```sh
   docker build --platform linux/arm64 --output type=local,dest=dist-arm64 .
   ```

2. Get the firmware project:

   ```sh
   git clone https://github.com/paxx12/SnapmakerU1-Extended-Firmware.git ~/u1-firmware
   ```

3. Add the mod. In the u1-gui project:

   ```sh
   bash packaging/paxx12/install.sh ~/u1-firmware
   ```

4. Build the firmware:

   ```sh
   cd ~/u1-firmware
   ./dev.sh make build PROFILE=extended-u1gui OUTPUT_FILE=firmware/U1_extended_u1gui.bin
   ```

The result is `~/u1-firmware/firmware/U1_extended_u1gui.bin`. Other mods can be added to the profile, such as `extended-u1gui-devel`.

After a change of u1-gui, repeat steps 1, 3 and 4. To move to a newer firmware, run `git pull` in the firmware project before that.

## Installing

Do this while nothing is printing. As with any firmware update, changes to system files are reset, but settings and print files stay.

1. Copy the `.bin` file to a USB drive that is formatted as FAT32, and plug it into the printer.
2. Install it on the stock touchscreen under **Settings > About > Firmware Version > Local Update**. The printer restarts with the stock screen.
3. Open `http://PRINTER_IP/firmware-config/`. Under **Snapmaker Components**, set **Touchscreen GUI** to **u1-gui**. The printer restarts again.

The internal camera must not be set to none, because the service that starts the screen does not run then.

## Going back

Set **Touchscreen GUI** to **Snapmaker**. If you cannot reach Firmware Config, one of these brings the stock screen back:

- Over SSH:

  ```sh
  extended-config.py add /oem/printer_data/config/extended/extended2.cfg components gui snapmaker
  reboot
  ```

- With a USB drive that has an empty file named `extended-recover.txt`: plug it in and restart the printer. This resets all settings of the extended firmware, not only this one.

