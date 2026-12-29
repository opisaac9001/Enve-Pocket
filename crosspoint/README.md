# Enve Pocket for CrossPoint

[Download the preview](https://github.com/opisaac9001/Enve-Pocket/releases/tag/v0.3.0-preview.2). Choose one installation method. The Sticky image already contains the apps.

| Package | Where it runs | What you get |
| --- | --- | --- |
| `Enve-Pocket-Sticky.zip` | Seeed reTerminal Sticky ESP32-S3, 8 MiB PSRAM and 32 MiB flash | Enve boot screen, Hearth, Library, native EPUB reader, Insights, phone setup, Grimmory shelves and sync |
| `Enve-Pocket-Dessen.zip` | CrossPoint with Dessen, shelf services and a selectable home launcher | Hearth, Library and Insights on microSD. Phone setup opens the host's file transfer screen. The host controls boot, reading, networking and progress. |

The firmware is specific to the Sticky. The apps have been exercised on a physical 480 × 800 Sticky and in the Dessen runner with 480 × 800 and 600 × 800 layouts. Other boards need their own host firmware.

## Install the apps on an existing CrossPoint reader

1. Back up your card. Unzip the Dessen download. Merge its `plugins` folder into the card root, keeping other apps. You should see `/plugins/enve-hearth/app.bin`, `/plugins/enve-library/app.bin` and `/plugins/enve-insights/app.bin`, each next to its own `manifest.json`.
2. Eject the card and restart. Enable **Settings → Connectivity → Plugins**. Use only apps and cards you trust. Plugins can read card files.
3. Choose **Settings → Display → Home launcher → Enve Hearth**. Use **Apps** to see the installed plugins. To go back, select the built-in home launcher before removing the three Enve folders.

On older CrossPoint versions without those menus, check the host's Dessen support before copying files. The apps target [this SDK revision](https://github.com/Free-Ink/dessen/tree/ab09b6073d71b532e55215d8204bf746b216355b).

## Install the full Sticky image

**The first install replaces the bootloader, partition table, firmware and internal settings.** Back up the card and make a verified full flash backup first. Keep the backup private. It may contain Wi-Fi and library credentials. Use a USB data cable, a charged reader, a FAT32 microSD card and esptool 4.9. Run the following in the extracted firmware directory, substituting the serial port shown by `python -m serial.tools.list_ports`. Verify the downloaded archive against `SHA256SUMS` before extracting it.

```sh
python -m pip install 'esptool>=4.9,<5'
PORT=/dev/cu.usbmodemXXXX
python -m esptool --chip esp32s3 -p "$PORT" flash_id
```

Stop if the chip, RAM or flash size differs from the table above. Use a new filename for each backup.

```sh
python -m esptool --chip esp32s3 -p "$PORT" -b 921600 read_flash 0 0x2000000 sticky-backup.bin
python -m esptool --chip esp32s3 -p "$PORT" -b 921600 verify_flash 0 sticky-backup.bin
python -m esptool --chip esp32s3 image_info Enve-Pocket-Sticky.update.bin
```

After verification, install the factory image at address zero. This command erases internal flash. Leave the SD card out during flashing and insert it before restarting.

```sh
python -m esptool --chip esp32s3 -p "$PORT" -b 921600 write_flash --erase-all 0 Enve-Pocket-Sticky.factory.bin
```

On a fresh card the reader installs all three apps and *The Last Light*. Existing CrossPoint settings and app files take precedence. If you see the built-in home screen, follow steps 2 and 3 above. Choose **Library → Index** to open CrossPoint's full catalog. Use the refresh icon there after copying files by hand.

**From preview 1**, use **Settings → System → SD Card Firmware Update** with the smaller `.update.bin` on the same Pocket partition layout. The separate update download matches the file inside the Sticky zip. Keep the factory image out of the SD updater. Existing installations get the new Library app automatically.

**From preview 2**, choose **Settings → System → Check for Updates** to look for a higher `v0.3.0-preview.N` on GitHub. Checks run on demand. Connect to Wi-Fi and confirm the version to install. Charge to at least 30% and leave power connected. Pocket downloads the Sticky update over HTTPS to the inactive app slot. It checks size, SHA-256 against the GitHub asset digest, the Sticky board tag and the ESP image before selecting the slot. The digest comes from the same release as the image. Keep a recovery backup. Replace app folders from the Dessen zip to update existing plugins.

**Recovery** uses the full backup on the same reader. Restore the matching card backup separately if needed.

```sh
python -m esptool --chip esp32s3 -p "$PORT" -b 921600 write_flash 0 sticky-backup.bin
python -m esptool --chip esp32s3 -p "$PORT" -b 921600 verify_flash 0 sticky-backup.bin
```

## Browse books

On the Sticky tap **Library** on Hearth. On other CrossPoint hosts choose **Apps → Enve Library**. Tap a book to open it, or hold it to toggle a favorite. Button readers can hold Confirm. Favorites are local to the card and follow the book path. Swipe or use the page buttons to move four books at a time. Tap search to enter a title or author. Back clears filters and search before leaving. The grid covers the first 1,024 recent and indexed titles with up to 256 favorites. **Index** opens the host library for the full catalog. Cover rendering depends on the host.

## Pair a phone

On Hearth choose **Phone setup → Phone setup**. Scan the first QR to join the reader's temporary WPA2 network. Its lack of internet is expected. Keep that connection, then scan the second QR or open [192.168.4.1](http://192.168.4.1/) in a browser. Each session issues a new key, accepts one client and lasts up to ten minutes. Repeat for another reader. Each reader keeps its own settings.

* **Manage Pocket** shows card space, battery and installed apps. Send DRM-free EPUBs to `/Books` in batches (64 MiB per file), remove recent entries while keeping the books, restore missing bundled apps, choose a home launcher, set the sleep timer, change the built-in font size or show the book progress bar. Existing filenames are protected. Return to Hearth after saving. These controls work without a Grimmory account.
* **Sign in and load shelves** uses your home network and normal Grimmory password account. Pick a 2.4 GHz network, enter its password and the server's base URL and sign in. The Sticky contacts the server, so the phone can stay connected to Pocket. Select a shelf, then **Connect and sync**. For later downloads choose **Phone setup → Sync shelf**. New primary EPUBs go into account-specific folders under `/Enve`. Open **Library** to see titles. Removing books from a shelf leaves local files alone.
* **Reading position** uses a separate login. In Grimmory enable KOReader sync for the user and create its device credentials. In **Manage Pocket** choose Grimmory or another KOReader server. Enter the full endpoint, typically `https://books.example.org/api/koreader`, and the device credentials. CrossPoint Sync is another option. Use the same provider and identical EPUB files on each reader. Saving replaces the current sync credentials and custom headers. Open a book, tap the middle, choose **…** and scroll to **Sync Progress**. Choose **Upload local progress** or **Apply remote progress** after comparing both positions. Shelf refreshes never push progress. Select **This reader only** to clear the progress login.
* **Automatic progress** is opt-in under **Reading position**. The reader checks progress over saved Wi-Fi on EPUB open and resumes at a later server position. After you change pages and close the book, Pocket checks again before sending a later position. If the server changed, the reader keeps your place locally. Use **Sync Progress** to compare. The check and upload are separate requests, so avoid simultaneous edits. The last automatic result appears in Manage Pocket until restart. Automatic checks skip low battery below 20%, and sleep is separate from closing a book. For longer offline sessions, leave automatic progress off.
* **Discover** opens CrossPoint's OPDS browser. **Apps** opens its plugin manager. **Insights** reads the reader's session history locally. The streak ends on the latest day with recorded activity. Reading time is grouped by session start hour.

The local browser companion works independently of the iOS and Android Book Player installations. No native pairing feature has been added to those apps.

### Privacy

Use a trusted network and a dedicated device password. The setup page uses HTTP on the private Wi-Fi link. Shelf and progress requests verify HTTPS certificates against the system trust bundle. Self-signed servers are unsupported. HTTP requires explicit consent in phone setup and exposes credentials to the network. Treat the card as private. CrossPoint stores recoverable Wi-Fi and progress credentials there. Pocket keeps the shelf profile in internal flash. To unlink the shelf, hold Down for four seconds during phone setup. Remove saved Wi-Fi separately in CrossPoint settings. The [standalone reader](https://github.com/opisaac9001/Enve-Pocket/tree/main/firmware) uses Grimmory's EPUB position API directly.

## Build from source

Use Node.js 22+, Chrome, Python 3.12, Git, Make, a C++ compiler, OpenSSL development headers, and LLVM with RISC-V support, lld and llvm-objcopy on PATH. The Android NDK r27 toolchain also works. Alternatively set `RISCV` to a GCC prefix ending in a dash. Use a dedicated cache path without spaces.

```sh
npm ci
export POCKET_CROSSPOINT="$HOME/.cache/enve-pocket/crosspoint"
crosspoint/prepare.sh
python3 -m venv "$HOME/.cache/enve-pocket/venv"
. "$HOME/.cache/enve-pocket/venv/bin/activate"
python -m pip install platformio==6.2.0 -r "$POCKET_CROSSPOINT/requirements.txt"
crosspoint/build.sh
python crosspoint/package.py
```

For apps alone run `crosspoint/apps.sh`, `node crosspoint/tests/apps.mjs` and `node crosspoint/tests/companion.mjs` after preparation. Output lives under `crosspoint/build`. The test runner uses a temporary card and the browser uses fixtures. `crosspoint/build.sh --diagnostic` enables USB input and framebuffer capture for bench testing. Never distribute that build.

The build copies [CrossPoint](https://github.com/crosspoint-reader/crosspoint-reader/tree/82bb8a3cb7d0d711afc2a3d360c9c61e00d95171) and its pinned submodules into a sibling `enve-sticky` build directory. It uses PlatformIO's standard Arduino libraries, reserves 512 KiB for Pocket's profile, and replaces the upstream online updater with the Pocket preview check. See `stage.py` for the precise changes and the firmware zip's `LICENSE.txt` for corresponding source links and third-party notices. The combined firmware follows CrossPoint's GPLv3 distribution terms. The monochrome boot mark comes from the [Enve Book Player app artwork](https://github.com/opisaac9001/Enve-Book-Player/blob/main/android/BuildSupport/AppIcon/enve-book-player-mark.svg).
