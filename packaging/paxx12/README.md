# U1-GUI in paxx12's extended firmware

These files add u1-gui to a build of [paxx12's extended firmware](https://github.com/paxx12/SnapmakerU1-Extended-Firmware). Installed as a [mod](https://github.com/paxx12/SnapmakerU1-Extended-Firmware/blob/develop/docs/mods.md): No stock or SnapmakerU1-Extended-Firmware files are changed, so updating the firmware project does not cause conflicts.

This add's UI-GUI as an option in the extended firmware configuration page. 

| File | What it does |
| --- | --- |
| `install.sh` | Copies the mod and the finished program into the firmware project |
| `overlay/…/scripts/01-install-u1-gui.sh` | Puts the program into the firmware as `/usr/local/bin/u1-gui` |
| `overlay/…/lmd.d/31-u1-gui.sh` | Starts u1-gui instead of the stock screen when it is selected, and connects to Wi-Fi |
| `overlay/…/functions/27_settings_…_u1_gui.yaml` | Adds u1-gui to the **Touchscreen GUI** setting |

## What you need

- Linux, or WSL on Windows. 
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

The result is `~/u1-firmware/firmware/U1_extended_u1gui.bin`. 

## Installing

Install the extended firmware as normal.  Refer to Paxx12 for more information.

## Going back

Set **Touchscreen GUI** to **Snapmaker**. If you cannot reach Firmware Config, one of these brings the stock screen back:

- Over SSH:

  ```sh
  extended-config.py add /oem/printer_data/config/extended/extended2.cfg components gui snapmaker
  reboot
  ```

- With a USB drive that has an empty file named `extended-recover.txt`: plug it in and restart the printer. This resets all settings of the extended firmware, not only this one.

