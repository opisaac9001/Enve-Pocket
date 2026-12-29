# Enve Pocket

A pocket ebook reader for the **Seeed Studio reTerminal Sticky**. Pick a Grimmory shelf on your phone, download its EPUBs over Wi-Fi, then read offline on the 480 × 800 monochrome screen. You can also put books straight onto a microSD card.

Pocket is a standalone companion to [Enve Book Player](https://github.com/opisaac9001/Enve-Book-Player). This repository contains the ESP32-S3 firmware and a desktop simulator you can try without the hardware.

![Enve Pocket simulator showing The Last Light on Hearth, with controls for page turns, type size and library sync](docs/screenshots/simulator.png)

[Download the CrossPoint preview](https://github.com/opisaac9001/Enve-Pocket/releases/tag/v0.3.0-preview.2) · [Try the simulator](#try-the-simulator) · [Read on the Sticky](#read-on-the-sticky) · [Connect Grimmory](#connect-grimmory) · [Build the firmware](firmware/README.md)

## CrossPoint and Dessen preview

The [Sticky firmware and Dessen apps](crosspoint/README.md) share Enve Hearth. Install the **Sticky** image for phone pairing, Grimmory shelf downloads and the Enve boot screen. If you already run a compatible CrossPoint build, the **Dessen** zip adds Hearth, Library and Insights by copying three folders to your card. It keeps the host firmware and its file transfer screen.

| Startup | Hearth | Phone setup |
| --- | --- | --- |
| ![Monochrome Enve Book Player mark over Enve Pocket](docs/screenshots/pocket-boot.png) | ![Hearth with Alice, a progress bar and six actions](docs/screenshots/pocket-home.png) | ![Pocket menu for pairing, shelf sync and file transfer](docs/screenshots/pocket-connect.png) |
| The Book Player mark in one-bit ink. | Swipe the card to switch books. Tap the cover to read. | Pair once, then refresh the shelf from the reader. |

| Phone companion | Reading position | Insights |
| --- | --- | --- |
| ![Manage Pocket on a phone with upload and appearance controls](docs/screenshots/companion.png) | ![A remote page and a local page with a choice to apply or upload](docs/screenshots/pocket-progress.png) | ![Offline reading sessions, streak and time by hour](docs/screenshots/insights-480x800.png) |
| Send EPUBs and change reader settings. | Compare both positions before syncing. | View local reading history. |

### Browse and sync

| Library | Reader menu | System |
| --- | --- | --- |
| ![Two books on the Sticky with search and reading filters](docs/screenshots/pocket-library.png) | ![More panel over a page of Alice in Wonderland](docs/screenshots/pocket-menu.png) | ![System settings showing the online and SD card update options](docs/screenshots/pocket-system.png) |
| Hold a cover to save a favorite. | Tap the page, then **…** for bookmarks, clippings and sync. | Check GitHub or install an update from the card. |

Choose **Library** on Hearth to search by title or author. Filter by **Reading**, **Unread** or **Favorites**. Hold a book to add it to Favorites. Use **Index** for the full CrossPoint library and its refresh control.

In **Phone setup → Manage Pocket**, send several EPUBs at once, remove books from recents, restore missing apps or adjust the sleep timer. For optional automatic progress, enter your Grimmory KOReader login and enable **Sync when opening and closing an EPUB**. Manual comparison is still available.

Use **Settings → System → Check for Updates** on preview 2 to check GitHub for later Pocket previews. [Installation, updating and recovery](crosspoint/README.md#install-the-full-sticky-image).

The reader screens above are Sticky framebuffer captures. The phone and Insights previews use test data. The phone companion runs in your browser. The Book Player apps are unchanged.

On the Sticky we tested pairing from a Pixel, sign-in errors, shelf selection, download, repeat sync, offline reading, EPUB transfer and a progress round trip with disposable Grimmory accounts. Progress uses Grimmory's separate KOReader credentials. Review the [setup and privacy notes](crosspoint/README.md#privacy) before signing in. This is a preview for the Sticky. Other screen sizes have simulator coverage only.

## Standalone Pocket

The original ESP-IDF reader and desktop simulator remain available. The rest of this guide describes that edition.

| Feature | Standalone Sticky | Desktop simulator |
| --- | --- | --- |
| Local books | DRM-free EPUBs on microSD | EPUB and UTF-8 TXT imports |
| Grimmory | One shelf at a time | Shelf sync, search and browsing |
| OPDS 1.x | Unavailable | Browse Atom feeds and download EPUBs |
| Reading position | Local bookmarks and Grimmory sync | Local bookmarks and Grimmory sync |
| Display | Black and white | Four gray levels with adjustable text size |

**Standalone status** — This edition is experimental. Offline reading, the display, microSD and phone setup have been exercised on the Sticky. Automated tests cover the Grimmory protocol. A complete shelf download and progress round trip on physical hardware still need verification.

## Try the simulator

Install Node.js 22 or newer. From the repository root, run

```sh
npm ci
npm start
```

Open [127.0.0.1:4317](http://127.0.0.1:4317) in one browser tab. On macOS you can also double-click **Start Enve Pocket.command**. Keep the Terminal window open while reading.

Open *The Last Light*, the included short story, or choose **Import book**. Click the left or right side of the page to turn, use the list button to jump between sections, and press **Esc** to go back. The left and right arrow keys work too.

![Ink theme showing the North Head chapter alongside the current EPUB reading position](docs/screenshots/reading.png)

The orange controls belong to the simulator. Switch between **Paper** and **Ink** to change the surrounding theme. The reader stays monochrome. Try changing the text size after a page turn. The page numbers shift as the text wraps, while **Reading position** shows the EPUB location Pocket uses to find the passage again.

**Connect library** accepts a Grimmory server or an OPDS 1.x catalog. OPDS supports optional Basic authentication and EPUB links on the catalog’s own origin. OPDS bookmarks stay local.

To enter Grimmory details from a phone, put both devices on the same trusted network and choose **Set up from phone**. Scan the single QR code within three minutes. The computer already has a network connection, so this form only asks for the library login. If you have a shelf named **Pocket**, the simulator downloads it automatically. Click its name to change shelves or turn off automatic downloads.

The simulator uses a browser for layout. It does not reproduce the Sticky’s memory limits, battery life or e-paper refresh timing.

## Read on the Sticky

Follow the [firmware build and installation guide](firmware/README.md) for the first install. Once Pocket is installed, the built-in story works without a server or card. For your own books, put the reader to sleep and copy EPUBs to the root of a FAT32 microSD card or its `Books` folder. Eject the card, insert it and wake the reader. Pocket scans the card on startup.

| Hearth | Reading |
| --- | --- |
| ![Firmware home screen with the book cover, saved page, Phone setup and Sync now](docs/screenshots/hearth.png) | ![Firmware reading screen showing The Borrowed Hour, section and page counts](docs/screenshots/page.png) |
| Pick a book and resume at the saved page. | The bottom line tracks the section and the page within it. |

These two images come directly from the firmware renderer at 480 × 800. Physical contrast and refresh artifacts depend on the panel.

| Action | Touch | Buttons |
| --- | --- | --- |
| Choose a book | Tap either end of the book selector | Up or Down on Hearth |
| Open a book | Tap the cover or reading button | Press AI/power briefly |
| Turn a page | Tap the left or right side | Up or Down |
| Return to Hearth | Tap the title | Press AI/power briefly |
| Set up or sync | Tap **Phone setup** or **Sync now** | On Hearth, hold Up for setup or Down for sync for one second, then release |

Hold AI/power for about two seconds to sleep. Pocket also sleeps after ten idle minutes. Press AI/power to wake it. Keep local filenames and paths stable so Pocket can find their bookmarks.

## Connect Grimmory

You need a microSD card, a 2.4 GHz WPA2 or WPA3 personal network, and a Grimmory password account with download access. Choose a shelf where the books have EPUB as their primary format. The Sticky must be able to reach your server from home Wi-Fi.

1. On Hearth, tap **Phone setup**. Scan the first QR code to join the reader’s temporary Wi-Fi. Stay connected if the phone reports **No internet**.
2. Scan the second code or open [192.168.4.1](http://192.168.4.1/) on that network. Select your home network, enter its password and fill in the Grimmory server URL and login. Use **Other network** for a hidden network.
3. Tap **Sign in and load shelves**. Pocket joins home Wi-Fi and checks the account. After **Signed in to Grimmory** appears, choose a shelf from the list.
4. Tap **Connect and sync**. Your phone can return to its usual network. Check Hearth for the download result. Later, use **Sync now** on the reader without a phone or computer.

<table>
  <tr>
    <th>Choose a network and sign in</th>
    <th>Pick a shelf</th>
  </tr>
  <tr>
    <td valign="top"><img src="docs/screenshots/setup.png" width="330" alt="Pocket setup page on a phone with a Wi-Fi picker and Grimmory sign-in fields"></td>
    <td valign="top"><img src="docs/screenshots/shelves.png" width="330" alt="Successful sign-in with Pocket selected as the shelf to sync"></td>
  </tr>
</table>

The screenshots use sample network and account details. Shelf counts include all formats. To switch shelves, open setup again and choose **Use saved connection**. Renaming a shelf keeps the link intact. Removing a book from the shelf leaves its offline copy on the card.

### How progress sync works

Pocket saves your place locally when you turn a page. During sync it exchanges an EPUB location called a CFI with Grimmory. That lets another reader find the same passage even if its page size differs. If both copies moved while offline, choose which position to keep. On the Sticky, press **Up** for Pocket, **Down** for Grimmory or **AI** to skip the conflict until the next sync.

In the simulator, turn off **Wi-Fi**, advance a page and turn Wi-Fi back on to try offline sync. The simulator also syncs when you open a book or return to Hearth. Closing the browser tab leaves pending progress for the next sync.

### Troubleshooting

- **No internet on the phone** is expected while connected to Pocket. The phone uses the local setup page. The reader makes its own connection to Grimmory. If setup expires after ten minutes, reopen it on Hearth.
- **IP address in use** means the reader joined Wi-Fi and detected a conflict with the address offered by the router. Check the router’s DHCP leases and reservations for `enve-pocket`. Reserve an unused address and retry. Grimmory hasn’t checked the login at this point.
- **Sign-in fails** — use the server root URL including any reverse proxy prefix, and a password account. SSO and private certificate authorities are unsupported. HTTPS may need internet access to set the clock after a cold boot.
- **A book is missing** — check that the primary file is a DRM-free EPUB. The Sticky processes up to 150 entries per shelf, 64 MiB per EPUB, 512 KiB per API response and 384 KiB per decompressed XML or XHTML file. It renders Latin-1 text and approximates common punctuation. Pictures and publisher styling are skipped.

### What stays on each device

Use trusted books and networks. Keep pairing codes private and use HTTPS for Grimmory. HTTP exposes credentials and book data on the network.

- **Sticky** stores the Wi-Fi key and Grimmory tokens in unencrypted internal flash. The Grimmory password is discarded after sign-in. Hold Down for four seconds on the setup screen to forget the connection. This leaves the books under `/Enve` on the card and does not revoke sessions on the server.
- **Simulator** keeps credentials and tokens in memory. Downloaded text, metadata, bookmarks and preferences persist unencrypted in `.data/`. Disconnecting hides the account’s books and keeps the cache. The simulator listens on loopback. Phone pairing briefly serves a separate HTTP page on the local network. The QR key encrypts the submitted form, but a hostile network could modify the page itself.

## Development

Run `npm test` for EPUB parsing, layout and progress tests. With Chrome installed, run `npm run test:ui` for the browser tests. They use temporary libraries and local services. The [firmware guide](firmware/README.md) covers the native reader tests, phone setup checks, build dependencies and flashing.
