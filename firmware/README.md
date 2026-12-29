# Building Pocket for the reTerminal Sticky

The firmware targets the ESP32-S3 reTerminal Sticky with 8 MiB PSRAM, 32 MiB flash and a 480 × 800 display in portrait orientation. The tested unit uses the SSD1677 panel controller.

## Prepare the build

Use macOS with Node.js 22 or newer, Git, Google Chrome, the Xcode command line tools and ESP-IDF 5.4.5 with the ESP32-S3 toolchain and submodules. The host tests use CommonCrypto and libcurl.

Load the ESP-IDF environment in your shell. Check that `idf.py --version` works and `IDF_PATH` points to your ESP-IDF checkout. From the repository root, run

```sh
npm ci
cd firmware
./prepare.sh
```

The script checks out pinned revisions of [Seeed’s board support](https://github.com/Seeed-Projects/OSHW-reTerminal-Sticky), [miniz](https://github.com/richgel999/miniz), [TinyXML-2](https://github.com/leethomason/tinyxml2) and [Project Nayuki’s QR Code generator](https://github.com/nayuki/QR-Code-generator). The default cache is `$HOME/.cache/enve-pocket`. To change it, export `POCKET_DEPS` as an absolute path before preparation and keep it set for the tests and build.

Chrome rasterizes Inter and Source Serif 4 for the screen. Preparation also creates the sample EPUB and collects third-party notices in `generated/NOTICES.txt`. Rerun preparation after changing the fonts, cover or sample story.

## Test and compile

Run these from `firmware/` in order.

```sh
./test.sh
node host/setup.mjs
idf.py build
```

The host test compiles the reader and sync client with address and undefined behavior sanitizers. It reads the sample story forward and backward, checks reading positions and exercises a local Grimmory fixture. You can pass additional EPUB paths to `./test.sh`. The phone test decodes the monochrome QR frames from `generated/host/` and exercises the embedded setup page in Chrome.

The firmware binary is `build/enve_pocket.bin`. A full install also uses the matching bootloader and partition table.

## Install over USB

**Flashing replaces the installed firmware.** Confirm the board and serial port, then make and verify a private recovery backup before writing. Keep backups outside the repository. They may contain credentials.

On macOS, use `ls /dev/cu.*` to find the Sticky and set `PORT` to its serial device. From `firmware/`, run

```sh
idf.py -p "${PORT:?Set PORT to the Sticky serial device}" flash monitor
```

Check the startup log for the firmware version, display controller, microSD and touch status. Exit the monitor with **Ctrl+]**. With a working FAT32 card inserted, the first boot opens phone setup. Press AI/power to cancel and try the included book, or [connect a Grimmory shelf](../README.md#connect-grimmory).

## Check a device build

1. Open the sample book, turn a page and return to Hearth. Put the Sticky to sleep and check that it resumes at the same page.
2. Pair a phone on a trusted network and choose a small shelf on a disposable Grimmory account. Verify that a primary EPUB downloads, opens and remains readable with Wi-Fi off.
3. Turn a page, run **Sync now** and check the passage in Grimmory. Move forward there and sync again on the Sticky. Compare the passage rather than the page number.
4. Advance both copies offline and confirm that skipping the conflict preserves both positions. Sync again and choose the copy you want to keep.
