# roro9stack

[![CI](https://git.twis.la/twisla/roro9stack/actions/workflows/ci.yml/badge.svg?branch=main)](https://git.twis.la/twisla/roro9stack/actions?workflow=ci.yml) [![Coverage of lib/ by the host tests](https://git.twis.la/twisla/roro9stack/raw/branch/badges/coverage.svg)](#build-and-test-local-ci) [![Latest release](https://git.twis.la/twisla/roro9stack/raw/branch/badges/release.svg)](https://git.twis.la/twisla/roro9stack/releases/latest)

A multi-app firmware for the **M5Stack Cardputer ADV** with the **Cap LoRa-1262**. Licensed GPL-3.0. The user guide, the how-tos and every release are at **[roro9stack.net](https://roro9stack.net)**.

What it does today:

- **LoRa Scanner:** every packet it hears, with the Meshtastic or MeshCore header read; a spectrum Sweep; captures for Wireshark.
- **Mesh:** MeshCore in the background: Public, hashtag and private channels, private conversations with receipts, the nodes around with their distance, kept on the card. It listens by default and sends once you choose, within 10% of the air.
- **Repeater Admin:** a MeshCore repeater administered from the keyboard: its status, neighbours, access list, owner and telemetry; every setting it takes, with its default, presets and an explanation, a value typed checked before it is sent, Danger commands asked first; a trace out and back; a Console. The MeshCore app's repeater admin, trace and RX log work through the device too.
- **GNSS:** position, sky view, a compass that leads back to a marked place, tracks as GPX.
- **Gemini:** a browser, with bookmarks and pages saved for offline.
- **IRC:** over TLS, with logs on the card.
- **Wi-Fi Tools:** the networks around, sorted, filtered, logged.
- **Notes:** Gemtext files of any size, read as pages that link to each other, edited as raw text, saved by themselves.
- **ToDo:** Markdown task lists, checked with a key, edited as text.
- **Reminders:** a name, a time and a repeat: a Notification when it comes.
- **Storage:** the SD card: copy, move, rename, delete; viewers for text, hex, pictures (PNG, JPEG, BMP, GIF), tracks, captures and update files; **sharing with a phone's browser**.
- **Shell:** the firmware's commands on the device itself, with completion, including `ping`, `nslookup`, `port`, `traceroute`, `tls` and `ifconfig`.
- **System:** load, tasks, memory, network, battery, live.
- **SSH:** a terminal on another machine, with a password or the device's own key.
- **Player:** WAV, MP3 and FLAC from the card, a folder at a time, with tags, shuffle and repeat; it plays on with the App left and the screen off.
- **Games:** Pong, Snake, Tetris, Minesweeper, 2048 and Asteroids.
- **VPN:** a WireGuard tunnel.
- **Everywhere:** Fn+h lists the keys of the screen you are on; Fn+p takes a screenshot; Fn+- and Fn+= set the Volume; Fn+space pauses and plays the Player; Fn+n lists this session's Notifications, with when each came.
- **Updates:** signed, from the project's server, the card or a PC, with a rollback if the new firmware fails.
- **Debug Console:** the device's console over Wi-Fi, off until switched on.

- Domain language: [CONTEXT.md](CONTEXT.md)
- Decisions: [docs/adr/](docs/adr/)
- Milestones: [docs/milestones/](docs/milestones/)

## On the device: one key

**Fn+p, on any screen, saves a screenshot** to `/screenshots` on the card (not on the page that shows the Debug Console's token; issue #83).

**Fn+h, on any screen, lists the keys that work there** (`?` does the same outside a text field). No screen names its keys itself (docs/milestones/U1.md). Every screen's keys are one table in `lib/core/src/app_keys.h`: the help panel shows the table of the state an App is in, and the website's key tables are generated from the same file.

## Requirements

Only **Docker** is needed. The firmware is built by **ESP-IDF 6.1.1** in Espressif's own image (`espressif/idf:v6.1.1`, about 13 GB on disk once pulled), with no Arduino (ADR 0013); the host tests run with PlatformIO in a small image of ours (`docker/`). Their downloads are kept in the `roro9stack-idf-cache` and `roro9stack-pio` Docker volumes.

## Build and test (local CI)

```sh
scripts/ci.sh
```

This runs the host-side unit tests (`test/`, `native` environment), then builds the firmware (`idf/build.sh`). The output is `idf/build/roro9stack.bin`, the image a Firmware Update carries; `idf/build.sh merge-bin` joins it with the bootloader and partition table into one image for USB. `idf/README.md` says how the build is put together, and what each part of `src/platform/` stands in for.

`scripts/make_icons.py` turns the Launcher's icons (`assets/icons/<App id>.png`, and `folder-<id>.png` for its folders, 16 × 16, one colour, drawn at 2x or 3x) into the arrays in `src/ui/icons.cpp`; run it after changing a picture. CI fails when the two don't match.

`scripts/coverage.sh` runs the same tests with coverage counters and writes a line-by-line report to `.pio/coverage/index.html`. The badge above is its figure for `main`: the share of the lines of `lib/` that the host tests run. `lib/` is the logic that compiles on a PC; `src/` (the Apps, the Services, everything that needs the device) has no host tests and isn't in that figure.

ESP-IDF's settings are `idf/sdkconfig.defaults`, each with its reason; the build fails on one that Kconfig doesn't apply. The first build after a fresh checkout takes a few minutes; later builds take seconds when little has changed. `idf/build.sh --release` builds a release (its radio capped at 10% of the time, M5) in `idf/build-release/`.

## CI and releases

Gitea Actions (`.gitea/workflows/ci.yml`, docs/milestones/R1.md) runs the host tests on every push to `main`, and on a pull request also builds the firmware: changes reach `main` through pull requests. Pushing a tag `v*` runs all of it and publishes a release on Gitea with:

- `roro9stack-<version>.ota`, the signed Update File;
- `roro9stack-<version>-factory.bin`, the whole flash image for a first install over USB;
- `roro9stack-<version>.elf.gz`, to decode crash reports from that build;
- `SHA256SUMS`.

The release's text is the tag's message, then the files and the commits since the tag before. Its first line is what a device says when it finds the release. Make the tag annotated and verbatim: `git tag -a v0.31.0 --cleanup=verbatim -F notes.md`. Without `--cleanup=verbatim`, git drops every line that starts with `#`, so a Markdown heading disappears; v0.31.0's lost all of them, and its release text was put back on Gitea by hand.

CI signs with the project's key, held as a repository secret (ADR 0008). There is one firmware: the Debug Console is in every build, switched off until its owner switches it on (ADR 0010).

`scripts/ota_verify.py <file.ota>` checks an Update File on a PC the way a device does. `scripts/release_build.sh` and `scripts/release_publish.py` are what the workflow runs; they work the same by hand.

## The website

The project's site, **roro9stack.net**, is built from `site/` with Zola (see `site/README.md`): the home page, an Install page that flashes a Cardputer from the browser, and every release. Changes under `site/`, `docs/`, `README.md` and `CONTEXT.md` run only the site's CI job, not the firmware tests and builds.

## Flash

1. Connect the Cardputer by USB-C.
2. Run:

   ```sh
   scripts/flash.sh            # auto-detects the port; or: scripts/flash.sh /dev/ttyACM1
   ```

   This builds and uploads the firmware, then opens ESP-IDF's serial monitor, which decodes a crash's backtrace as it prints it. Quit the monitor with `Ctrl+]`.

**If the upload can't connect,** put the device in download mode: hold **G0** (the button next to the screen) while plugging in USB, or while pressing reset. Then retry.

**If you get "permission denied" on the port,** your user needs access to the serial device. Run this once, then log out and back in:

```sh
sudo usermod -aG dialout "$USER"
```

## Firmware Updates over Wi-Fi (OTA)

Once the Cardputer runs an OTA-capable firmware (flashed once over USB), updates can go over Wi-Fi:

```sh
scripts/ota_keygen.sh                  # once: creates the signing key (see ADR 0003)
scripts/flash.sh --ota 10.39.39.12     # build, sign and push; or set RORO_OTA_HOST
```

The device shows the push address in **Settings → System → Firmware**. It installs a correctly signed update right away, restarts (waiting up to 60 s if you're typing), and runs the new firmware on **Probation**. If the new firmware crashes, or can't reconnect Wi-Fi within 3 minutes, it rolls back to the previous one and says so.

To install from the SD card instead, copy the `.ota` file from `idf/build/` into `/updates` on the card, then use **Settings → System → Firmware**. With the Cardputer on USB, the card can stay in: `scripts/sd_put.sh <file.ota>` sends it over the serial console into `/updates` (about 30 s for 1.6 MB; the SHA-256 of what arrived is checked, then the file is read back from the card and checked again before it's renamed into place; `SD_PUT_DEBUG=1` shows the console while it runs).

**The private key** lives in `~/.config/roro9stack/ota-key.pem` and must never be committed. If it's lost, generate a new pair and flash once over USB. (CI signs releases with a copy kept as a repository secret, ADR 0008.)

### Updates from Gitea

With no PC and no card, the device can install the project's releases itself (docs/milestones/R1.md). In **Settings → System → Firmware**:

- **Latest release** checks the server (Enter, or `c`) and says `v0.11.0 (new)` or `(current)`. Enter again opens the release: its version, date, size and the tag's message, with **Install** when it's newer. The download goes straight into the inactive slot, so no card is needed; the signature is checked after the first 160 bytes, before anything is written, and the image's hash at the end. The new firmware then runs on Probation as for any update. A download that breaks is carried on from where it was (issue #54): the device waits up to a minute for Wi-Fi, asks for the rest of the file, and gives up only after three tries in a row that bring nothing.
- **Older releases** lists the last ten, newest first. Opening an older one offers to go back to it, with a different question.
- **Settings → System → Check for updates** (on by default): once a day, with Wi-Fi up and the clock set, the device looks at the latest release and says `v0.11.0 is out: see Settings > System > Firmware`, once per version, and once more after each restart until it is installed (`update status` says what it found). It installs nothing by itself, and doesn't announce a version that already failed and rolled back on this device.
- **Settings → System → Install updates** (`When asked` by default; `By itself`, issue #52): a newer release found by the daily check is installed without being asked for. The device waits until no key was pressed for 2 minutes and nothing would be cut by a restart (a Track, a Capture, a copy, an upload, an SSH session, a web share), then asks on the screen for 30 seconds, lighting it if it was off: Cancel leaves it until the next day's check; Accept, or no answer, installs it and restarts. What was installed and when, and what was undone, is written in `/system/updates.log` on the card.

The connection is checked against the two ISRG roots Let's Encrypt chains end in (ADR 0009), not the usual bundle of about 130 authorities. Whatever the connection, the Update File's own signature is what decides what gets installed.

**IRC steps aside.** A secure connection takes about 52 KB of memory at its peak, and IRC's own takes 40 KB of the 107 KB there is. A check or an install you ask for makes IRC disconnect for the few seconds it takes and reconnect afterwards. The daily check never does that: with IRC connected it waits for a moment when IRC isn't, so while IRC stays connected for days it doesn't run, and **Latest release** is the way to check.

**There is no separate Debug Build** any more (ADR 0010): every firmware installs releases, and the Debug Console is a setting, which an update leaves as it was.

## Networks without DHCP

Each Saved Network gets its address automatically (DHCP) or has a Fixed one (docs/milestones/S1.md): in Settings > Network > Wi-Fi, Enter on a network opens its page, where "IP address" switches between Automatic and Fixed, with an address, a prefix length (24 is 255.255.255.0) and an optional gateway. Switching to Fixed starts from what the network is giving the device at that moment. The setting is checked and applied when you leave the page. IPv4 only.

"DNS and NTP" on the same screen holds two DNS servers (9.9.9.9 and 1.1.1.1 by default), used on Fixed networks, or on every network with "Always use my DNS"; and two NTP servers (pool.ntp.org and time.cloudflare.com), used after any the network's DHCP offers. Enter on "Status" shows what's in use and where each value came from.

## System

The System App (docs/milestones/S1.md) shows what the device is doing, live and read-only, in any build. Tab moves between five views:

- **Overview:** each core's load, free memory, network traffic, battery, uptime and chip temperature, and both cores' load over the last two minutes.
- **Tasks:** every FreeRTOS task with its core, its share of a core over the last second, and the least stack it ever had left (in the warning colour under 512 bytes). `s` sorts by share, stack or name.
- **Memory:** free heap, the lowest since boot and the largest free block, with two minutes of free heap drawn against the three memory floors (55, 40 and 20 KB).
- **Network:** the connection, then for IRC, Gemini, the Debug Console and Firmware Updates the bytes read and written since boot and what's moving now. For TLS connections these are the bytes the service sees, without the encryption overhead.
- **System:** what `info` prints, plus the battery, the SD card with its write faults, the radio and the GNSS receiver.

It samples once a second and keeps its history only while it's open.

## Gemini

The Gemini App browses Geminispace (docs/milestones/G1.md): Tab and Shift+Tab pick a link, Enter follows it, Back returns (to where the page was scrolled), Space pages down, `g` types an address. Certificates are trusted on first use; a changed one stops the page and asks.

On a page, `b` bookmarks it, `s` saves it to the SD card to read offline (a non-text file goes to `/gemini/downloads/`), `S` saves it with the pages it links to on the same capsule (up to 30). The start page lists bookmarks and Saved Pages; inside a Saved Page, `r` refreshes it and `d` deletes it. With a card, every page streams through `/gemini/cache/` so a large one arrives whole even with IRC connected; what doesn't fit in memory stays on the card.

## LoRa Scanner

The LoRa Scanner (docs/milestones/M3.md) listens with the Cap's radio and **never transmits**. The Sniffer lists what it hears, newest first: time, RSSI, SNR, and for Meshtastic packets the sender and receiver (their last 4 hex digits) and hops; for MeshCore packets what they are (an advert with the node's name, a message with the first byte of each node's key, a message on the public channel read, with the name its sender gives; any other channel message with the channel's byte) and the hops in their path. Enter shows a packet's details: what is never encrypted (the Meshtastic header; MeshCore's header, path and, in an advert, the node's name, kind, key and position; and a public channel message's sender, time and text, decrypted with the channel's published key) and a hex dump. `p` picks **MeshCore** (the default; its EU/UK Narrow setting: 869.618 MHz, 62.5 kHz, SF8, CR 4/8) or one of the 7 Meshtastic presets allowed in EU868, `c` starts or stops a Capture: a pcap file with LoRaTap headers in `/captures/lora/`, for Wireshark. A Capture keeps recording with the App closed; otherwise the radio sleeps when the App isn't open. Tab switches to **Sweep**: the signal strength across 863–870 MHz in 100 kHz steps, as bars with peak hold and a waterfall, with the Sniffer's frequency marked; the Sniffer is paused meanwhile and picks up where it was. The GNSS receiver on the same Cap raises the radio's noise floor by 8 dB while it runs: Settings > GNSS and radio > "Pause GNSS for LoRa" (off by default) puts it in standby while the radio listens, except during a Track. The Status Bar shows `L` while the radio listens (bright for a moment on each packet), `SW` while sweeping, and `CAP` while capturing.

The Mesh App (docs/milestones/M4.md, M5.md) is **MeshCore**. **Settings > GNSS and radio > Mesh** is **Off**, **Listening** (the default: the Mesh Service hears the mesh in the background, on MeshCore's EU/UK Narrow setting, and transmits nothing) or **Sending** (with the Region confirmed; the first time, the device makes its own Ed25519 key and keeps it). **Channels:** Public, and the ones you follow: `a` adds one, as `#name` (a hashtag channel, whose key anyone can work out from its name) or as a name, a space and its secret in 32 hex digits (a private one); `d` stops following one. **Private conversations** are listed after them; `m` on a node's page starts one. A channel or a conversation has a line to write in: Enter sends (160 bytes). Your messages say `sending`, `sent`, `delivered` (a private one acknowledged), `failed` (no acknowledgement after 3 tries; ctrl+r sends it again) or `heard repeated` (a repeater passed a channel message on). New messages are counted, put a dot after the radio's `L`, and show as a Notification, silently unless **Mesh sound** is on. **Nodes** (Tab): every node whose advert was heard and whose signature checks out, with its kind, when, and how far when both it and the GNSS have a position; Enter shows its page. Sending, the device advertises itself zero-hop at each start; `a` on the node list sends a flood advert after asking; **Mesh position** says what adverts give of where you are (not sent, exact, or rounded to about 1 km). **It transmits at +22 dBm, at most 10% of any hour** (a constant no setting changes; when the hour is spent the App says how long to wait), never without the time, and never relays. The device's key is exported and imported over USB only (`mesh key export`, `mesh key import`). Nodes and messages are kept on the card in `/mesh/`, as plain text; without a card the App says "not saved".

**Repeater Admin** (docs/milestones/M7.md, step 2, Q467-Q477) administers a MeshCore repeater (repeater-v1.19.0's commands) over the mesh. It lists the repeaters of the node list, favourites first; Enter logs in with the password kept for it (rooms and repeaters share one store of 12, `mesh_rooms`), or asks for it (`p` always asks). Nothing goes without the real time, since the repeater would drop it as a replay (Q465); a wrong password gets no answer, and the login says "no answer"; an admin login makes the repeater a favourite. Then the groups of `lib/apps_model`'s catalogue (Status, Neighbours, Access list, Owner, Telemetry, Radio, Forwarding, Adverts, Name and passwords, Clock, GPS and position, Regions, Power and log, Console) and a Trace page. Opening a group reads its values, one command out at a time, each with an `xx|` prefix to match its reply, none retried (SENT's timeout plus 2 s, then "no answer"); `r` reads again. Enter on a row: the default, the presets, "Other…" typed and checked on the device against what the repeater parses; `i` is its **RptAdmHelp**; a Danger command asks with its consequence, Cancel first; `start ota` and `region load` only from the Console; `setperm` with the device's own key and 0 is refused. The status, neighbours, access list, owner and telemetry answers are pages; Trace sends a trace by the known route, through the repeater and back, and lists each hop's SNR. Every command and reply is written to the repeater's conversation in the Mesh App and on the card, passwords as `****`, no Notification; a new admin password the repeater confirms is kept for the next login. From the Mesh App: `r` on a repeater's node page, ctrl+a in its conversation. Its state is allocated while it is open only.

## ToDo

The ToDo App keeps lists in `/todo`, one Markdown task list each (`# Title`, then `- [ ] item` lines; `lib/todo`, host-tested). A list opens in check mode: Enter or Space checks an item and the file is rewritten at once, through a temporary file; `c` clears the checked items. `e` opens the Notes editor at the line chosen, with one rule added: Enter starts a new line with `- [ ] `, or takes the box off an item still empty. The console's `todo` lists the lists with their counts.

## Reminders

The Reminders App and the Reminder Service (`lib/reminders`, host-tested): a reminder has a name, a description, a local date and time and a repeat (once, daily, weekly), and is kept as a line of `/reminders/reminders.md`. The Service checks each second, once the clock is set: what is due raises a Notification (source Reminders, so Enter in the Notifications opens the App); a one-off is then done, a repeating one moves to its next time at the same local hour, whatever the clocks did. What came due while the clock wasn't set fires once, marked missed. The console's `reminders` lists them and `remind <minutes> <name>` adds one.

## Storage

The Storage App (docs/milestones/F1.md) shows what's on the SD card: each folder's entries with their size and date, folders first. Enter opens a folder, Back goes up; `s` sorts by name, date or size. It works on one item at a time, with a clipboard:

| Key | Does |
|---|---|
| `c` / `x` | Copies or cuts the selected file or folder; the footer shows what `v` would paste |
| `v` | Pastes it into the folder shown. A copy next to its original is named `name (2).txt`; anything in the way is asked about first |
| `r` | Renames |
| `d` | Deletes, after saying what's inside: "Delete saved and its 42 files (1.2 MB)?" |
| `n` | Makes a folder |
| `i` | Details: type, exact size, date, and why an item is read-only if it is |

A copy runs in the background of the card (about 400 KB a second) in short turns, so Logs and Captures keep being written; it shows its progress, Back cancels it and takes back what was copied, and each file's size is checked afterwards. Three things can't be changed: the top-level folders the firmware keeps its files in (what's inside them can), `/gemini/cache`, and any file being written right now (today's IRC Logs, a Track or a Capture being recorded). The App says why when it refuses. A folder with more than 256 entries shows the first 256 by name and says so.

**`w` shares the card with a browser on the same network** (issue #88): a small HTTP server and one page, for a phone with nothing to install. The screen shows the address as a QR code and a six-digit code, new each time; whoever has typed it can list, download, upload (streamed to the card under a temporary name), make folders and delete, under the Storage App's rules. It runs only while that screen is open, takes one request at a time, moves about 200 KB a second, and is not encrypted. It costs 57 KB of flash, and 13 KB of memory while it is on.

Enter on a file opens it by type; Tab switches to the same file as a hex dump or as text:

- **Text** (`.txt`, `.log`, `.gmi`, `.csv`, and anything that looks like text): only the screen's worth is read from the card, so a file of any size opens at once. Logs open at the end. Up and Down move a line, Left and Right a page, `t` and `b` go to the top and the end, `e` edits it, whatever its size (see Notes).
- **Pictures** (`.png`, `.jpg`, `.bmp`, `.gif`; issue #45): shrunk to fit the screen, or at their own size with Enter, the arrows then moving half a screen at a time; `i` gives the size in pixels. Dithered to the screen's 256 colours, decoded straight into the screen's buffer with no copy in memory, on the storage task so the keys keep working (12 megapixels of JPEG: 7 s). A GIF shows its first picture. A progressive JPEG or an interlaced PNG opens as hex, with the reason.
- **Captures** (`.pcap`): the packets as the LoRa Scanner lists them; Enter shows one with its Meshtastic or MeshCore header and bytes.
- **Tracks** (`.gpx`): the number of points, the start, the duration and the distance.
- **Update Files** (`.ota`): the version, and whether the file would install: it's checked as an install checks it (signature and contents) without writing anything. Enter then installs it.
- **Anything else:** a hex dump.

At the top of the card the last row, **Maintenance** (also `m`), holds the card's usage, Storage Clean-up and "Erase SD card", behind a warning: those delete for good. It replaces Settings > Storage.

## Player

The Player App and the Player Service (PR #186) play **Sound Files** from the card: WAV (PCM, 8 or 16 bits), MP3 (micro-mp3) and FLAC up to 24 bits (micro-flac), mono or stereo, up to 48 kHz, mixed down to the one speaker. The App lists `/music` and its folders, with each file's title from its tags (ID3, Vorbis comments, WAV INFO) and its length, read on the storage task; Enter plays the file and the rest of the folder, shuffled or repeated if asked. Now Playing shows the title, artist, a progress bar and the place in the folder; `,` and `/` move 10 s, `;` and `.` go to the previous and the next file. Playing goes on when the App is left and with the screen off (`PLAY`/`PAUS` in the Status Bar), Fn+space pauses from anywhere, and the last file and place are kept across restarts. The Player runs in its own task and reads the card as storage jobs; a file is admitted only when its memory fits (about 42 KB for a WAV, 65 for an MP3, 87 to 99 for a FLAC), and refused with what to close otherwise. Paused for 10 minutes, it stops to give that memory back.

## Notes

The Notes App (docs/milestones/F1.md) keeps notes in `/notes` on the SD card: Gemtext (`.gmi`, what a new note is) or plain text (`.txt`). The list shows each note's first line and its date, newest first; `s` switches to by file name. `n` starts a note, Enter opens one, `r` renames its file, `d` deletes it after asking.

A note opens in **view mode**, drawn as a page by the same code as the Gemini App's pages and Storage's `.gmi` files (`src/ui/gemtext_view`, the layout in `lib/gemini/src/gemtext_layout`, host-tested): headings on three levels, lists, quotes, links, preformatted blocks moved sideways. A big note is read a window of lines at a time (`lib/gemini/src/line_file`, the Gemini Service's paging made shared and host-tested). Tab and Enter follow a link: a file on the card opens as a note (Back returns), `gemini://` opens in the Gemini App. `e` opens the **editor** at the same place, and Back from it saves and returns to the page at the cursor.

In the editor, type. Enter starts a line, Del deletes backwards, Fn with the arrows moves the cursor through the wrapped text, Ctrl+A and Ctrl+E go to the start and the end of the line, Ctrl with Fn+Up and Fn+Down to the start and the end of the note, Tab types two spaces, and the Compose Key gives accents as everywhere. **There's no save key:** the note is written five seconds after the last key, on Back, on leaving the App, when the screen turns off and before the device powers off. The top line says "typing" or "saved". Each save writes a temporary file and then puts it in the note's place, so a power cut costs a few seconds of typing and never the note; if a save was cut short, opening the note offers its copy back.

A new note has no file until something is typed; its file is then named after its first line (`shopping-list.txt`), or `note-<date>-<time>.txt`.

**A note can be any size** (issue #47): the editor keeps a window of about 8 KB around the cursor in memory and the rest on the card, so a megabyte opens as fast as a line and uses the same 17 KB. Up to 64 KB a save rewrites the file. Above, the five-second save writes only what changed to a side file, `<note>.edit`, and the file itself is rewritten when the note is left, with a progress bar (about 450 KB a second). After a power cut, opening the note picks the edit up where it was saved. Saving needs room on the card for a second copy. The Storage App's text viewer has `e` to edit a file with the same editor, anywhere on the card, unless the file is read-only.

## SSH

The SSH App (docs/milestones/N1.md, issue #2) is a terminal on another machine: one session to a shell, over libssh 0.12 on mbedTLS (`idf/components/libssh`). `user@host[:port]`, typed in the App or as `ssh user@host` in the Shell; up to eight hosts are remembered. **A server is trusted the first time, on its fingerprint, and a changed key is a warning** whose selected answer is Cancel. **The password is typed each time and kept nowhere;** or the device makes itself an Ed25519 key (kept in the device, never shown, no passphrase) whose public half is shown, written to `/ssh/id_ed25519.pub` and printed by `ssh status`, for a server's `authorized_keys`.

`scp` in the Shell copies one file between the card and a server the App already trusts (`src/services/scp_service.cpp`). The file goes over the server's SFTP, in 4 KB reads and writes, as OpenSSH's own `scp` has done since 9.0: libssh 0.12 deprecates the old SCP protocol, and its SCP code isn't built in. A server without the `sftp` subsystem gets "this server has no SFTP".

The terminal (`lib/term`, host-tested) understands what a shell, `less`, `top`, `nano` and `vim` send: the cursor, erasing, sixteen colours, scroll regions, the alternate screen; no mouse. Five text sizes with Ctrl and + or -, from 60 x 20 to 26 x 8, told to the far end; 100 lines of scrollback with Alt and up or down. The backtick key sends Esc. **Leaving the App doesn't end the session:** `SSH` shows in the Status Bar and the App finds it again. It costs 292 KB of flash (109 KB of it one table, for signing with the device's key) and about 50 KB of memory while a session is open, so it isn't started under 75 KB free, or 92 KB while IRC is connected (IRC's next record keeps its 17 KB, `lib/net/src/tls_room.h`), and IRC doesn't connect while one is open.

## Games

The Games App (issue #101) holds six Games, shown as a row of icons. Two wait for a move: Minesweeper (20 x 9 with 28 mines, in cells of 12 pixels, laid at the first dig and never under or next to it; the fastest cleared field is kept) and 2048. Four run on a clock: Asteroids, steered by leaning the device (and Pong too, if `0` says so, tilted up and down) (the accelerometer, around the angle it was held at when the game began; `tiltTurn` in `lib/games` is host-tested), and Pong against the device (first to 7; the device's paddle has a top speed, so it can be beaten), Snake (38 x 19, the walls kill) and Tetris (10 x 20, the 7-bag, the next piece shown, a turn that shifts away from a wall, soft and hard drop). Each is a state machine in `lib/games`, host-tested: time and keys go in, the new state and what happened (a bounce, a line) come out, and a seed decides the dice, so a rule can be tested without playing.

Apps used to hear only key presses. `KeyMapper::held()` says which keys are down, for a paddle that moves while a key is held and for Tetris's repeat. An App that is in use with no key pressed says so (`App::keepsScreenOn`): the screen stays lit, and an update waiting for a quiet moment keeps waiting. A Game left in the middle is found again paused. The best of each Game (for Pong, the longest rally) is kept in internal flash. Tetris plays Korobeiniki, the folk tune it has always had, a note at a time on a speaker channel of its own (`lib/games/src/tune.h`, host-tested timing); `0` switches it, `8` and `9` set its loudness, both kept; it hurries with each level. The beeps and the tune obey Settings > This device > Sound & LED.

## VPN

A WireGuard tunnel (docs/milestones/N1.md), over whatever Wi-Fi the device is on: one peer, IPv4. Copy a client's `.conf` to the card as `/vpn/wg0.conf` and import it in Settings > Network > VPN (or `vpn import`); the configuration, private key included, is then kept in the device and never shown, and Settings offers to delete the file. A switch brings the tunnel up until the next restart; "Start with Wi-Fi" does it every time. It waits for the clock, which WireGuard needs. `VPN` shows in the Status Bar, bright once the server has answered.

**What goes through it is one of two things:** everything, when AllowedIPs has `0.0.0.0/0` (and then nothing leaves the device while the server is silent), or the one subnet the device's tunnel address is in. A home network behind the server needs the first: lwIP routes by an interface's subnet or by default, nothing finer, and the import says how many ranges it can't reach. With the tunnel up the Debug Console and the Update Service answer on the tunnel address too, behind their token and their signature. It costs 63 KB of flash and under 2 KB of memory while up.

## Shell

The Shell App (docs/milestones/S1.md) runs the commands below on the device's own screen and keyboard: no PC, no cable, no Wi-Fi. **It shows the replies to its own commands and nothing else**: the console knows who each line is printed for, so a listing read by another task a moment later is still the Shell's, and what USB or the Debug Console asked for is not. Ctrl+b shows everything instead. Tab completes a command word by word (`lora st` gives `lora status`) and, past it, a path on the SD card (`ls /no` gives `ls /notes/`), Fn with up and down recalls earlier lines, Alt with up and down scrolls back. **An App's name with a capital opens it** (`Notes`, `Irc`, `Wifi`, `Gnss`, `Gemini`, `Lora`, `Mesh`, `Repeater` (Repeater Admin), `Storage`, `Player`, `Ssh`, `System`, `Settings`, `Notifications`), from the consoles too. `rm` is Unix's, with a question: a folder needs `-r`; a file, or a folder with something in it, is asked about unless `-f` (`rm -rf`); an empty folder goes without a word. `*` and `?` in a name stand for several files (`rm /notes/*.txt` asks once, with the count; 64 at most). `clear` empties the screen and `quit` leaves. It is trusted like the USB port: `debug on` and `debug token` work from it. It uses about 7 KB of memory while it is open, and none otherwise. **For the network:** `ping`, `nslookup`, `port`, `traceroute`, `tls`, `ntp`, `ifconfig`, `arp` and `netstat` (issue #90).

## Development aids

`scripts/serial_log.sh [seconds] [command…]` records the serial output, and can send commands to the firmware first. For example, `scripts/serial_log.sh 30 short sleep:12 burst` sets short screen timeouts, waits 12 s, then sends a burst of Toasts.

The commands are one table, `lib/debug/src/command_table.cpp`: their names, what follows them, whether they run in Safe Mode, and what `help` prints (a host test checks it names every one). A line that isn't a command says so (`unknown command \`x\`: \`help\` lists them`), as does one with words where none go or none where some must.

| Command | Effect |
|---|---|
| `burst` | Publishes 5 Notifications at once |
| `led <r> <g> <b>` / `led off` | Lights the LED in a colour (0–255 each) until `led off`, the backlight held at 100% meanwhile (the LED is powered through the backlight's switch) |
| `key up\|down\|left\|right\|select\|back\|home\|del\|tab\|space\|help\|shot\|voldown\|volup\|playpause\|notifications`, or `key <char>` | Injects a key press (`help` is Fn+h: the keys of the screen that is showing; `shot` is Fn+p: a screenshot; `voldown`, `volup` and `playpause` are Fn+-, Fn+= and Fn+space; `notifications` is Fn+n). `ctrl-`, `alt-` and `shift-` before it hold that key: `key ctrl-down`, `key alt-up`, `key ctrl-b` |
| `sound on` / `sound off` | Toggles the Sound setting (beep + LED flash) |
| `volume` / `volume <0-10>` | Says the Volume, or sets it |
| `todo` | The ToDo lists: file, checked of all, title |
| `reminders` / `remind <minutes> <name>` | The Reminders, to come and done, with when; or a new one that many minutes from now |
| `notifications` / `notifications clear` | This session's Notifications, newest first: when each came, its level, its text and the App Enter opens; or empties the list |
| `play <path>` / `play pause\|stop\|next\|prev\|resume\|status` / `play seek <±seconds>` | The Player: plays a Sound File and the rest of its folder, pauses and plays on, stops, skips, resumes the last file, moves forward or back by that many seconds, or says what is playing (format, place, memory held) |
| `theme` / `theme <0-6> [light\|dark]` | Lists the colour themes, or picks one and its side |
| `short` / `normal` | Screen timeouts 5 s / 10 s, or 30 s / 60 s |
| `wifi add <ssid><TAB><password>` | Adds a Saved Network (so credentials stay out of the repo) |
| `wifi ip <ssid> dhcp` / `wifi ip <ssid> <address>/<prefix> [gateway]` | A Saved Network's IP setting: Automatic, or Fixed. Add `try <seconds>` to go back to the previous setting unless `wifi ip keep` follows |
| `wifi dns <a> [b]` / `wifi dns always on\|off` / `wifi ntp <a> [b]` | DNS servers (used on Fixed networks, or always), and NTP servers |
| `log <text>` | Appends a line to a test IRC Log (`/irc/dev/#test/<date>.log`) |
| `sd card` | What the SD card says it is: type, size, and its identity register (maker, name, revision, serial, date) |
| `sd list` | Lists the files of each Storage Clean-up category |
| `sd fill <folder> <count>` | Makes that many small files in a folder, to test a crowded one |
| `cat <path>` | Prints the first ~1.2 KB of a file on the SD card |
| `irc start` | Starts the IRC Service (normally done by opening the IRC App) |
| `irc stop` | Stops it, as `/quit` does: QUIT if connected, no more retries, and the App stays disconnected until you type |
| `gemini get <url>` | Fetches a Gemini page and prints its header, size, certificate fingerprint and heap use |
| `gemini trust <host> <port> <sha256>` | Pins a certificate by hand (the Gemini App asks when one changes) |
| `irc say <buffer> <text>` | Types into a Buffer, commands included (`irc say 0 /join #test`) |
| `irc dump` | Prints IRC status, memory, and the last lines of each Buffer |
| `wifi status` | Prints Wi-Fi state, network, signal, clock and free heap, then the address, gateway, DNS and NTP servers in use and where each came from |
| `info` | Firmware, uptime, last start reason, memory, Wi-Fi, the SD card and its write faults since boot, **which App is in front**, and both app slots with their versions and OTA states |
| `Notes`, `Irc`, `Wifi`, `Gnss`, `Gemini`, `Lora`, `Storage`, `Player`, `Shell`, `System`, `Settings`, `Notifications` | Opens that App: a capital letter is an App, not a command |
| `tasks` | FreeRTOS tasks over the next second: state, priority, lowest free stack, share of a core, each core's load, and how many passes the main loop made |
| `net` | Bytes each network service has read and written since boot |
| `reboot` / `boot other` | Restart, or restart into the other app slot (a manual Rollback) |
| `log level <0-5>` | ESP-IDF log level |
| `ls [folder]` / `du <path>` | Lists a folder of the SD card with sizes and dates, or counts the files and bytes under a path |
| `screenshot [seconds]` | The screen as a PNG in `/screenshots` on the card, now or after a pause to get to the screen you want (240 x 135, about 33 KB). Over the Debug Console a bare `screenshot` sends the screen to the PC instead |
| `cp [-f] <from> <to>` / `mv [-f] <from> <to>` / `rm [-r] [-f] <path>` / `mkdir <path>` / `cancel` | What the Storage App does, with its rules: copy (folders too), move or rename, delete (`rm -r` for a folder and what's in it, as Unix has it), new folder. `-f` replaces a file that's in the way; `*` and `?` in the last part of a path (`ls`, `du`, `rm`, `cp`, `mv`) run the command for each name matched, 64 at most; a tab separates paths that hold spaces; `cancel` stops a copy or a delete |
| `install <path>` | Update from SD with that `.ota` file, as Settings → System → Firmware does |
| `update check` / `update list` / `update status` / `update install <tag>` | The project's releases on Gitea: look at the latest, list the last ten, say what's known, or download and install one |
| `update pretend <version>` / `update probe <host>` / `update damage cut\|flip <n>` / `update daily` | Pretend to run another version (so a release counts as an update), see whether a server's certificate is accepted, break each connection of the next download after n bytes (it is carried on, issue #54) or damage one byte of it, run the daily check again |
| `lora probe` | Finds the radio: chip, oscillator, antenna switch, DIO1 interrupt, noise floor |
| `lora status` | Radio settings, who's listening, packet and error counters, noise floor, task stack |
| `lora rx on` / `lora rx off` | Listens and prints each packet on the console |
| `mesh status` | The mesh (M4): listening or paused, packets, adverts verified, forged and replayed, channel messages read and not, nodes in RAM, where the history goes |
| `mesh nodes` | The nodes heard, most recent first: key, kind, when, RSSI, SNR, hops, position, name |
| `mesh channels` / `mesh channel add #name` / `mesh channel add <name><TAB><32 hex digits>` / `mesh channel remove <name>` | The channels followed besides Public: hashtag ones by name, private ones with their secret |
| `mesh rx on` / `mesh rx off` | Each node and message on the console as it is heard |
| `mesh on` / `mesh off` | Settings > Mesh: the Mesh Service listens in the background (on by default) |
| `lora preset <name>` / `lora custom <MHz> <BW kHz> <SF> <CR> <sync hex> [preamble]` | Receive settings: a Meshtastic preset or `MeshCore`, or anything else (`lora custom 868.1 125 7 5 34 8` for LoRaWAN) |
| `lora capture start` / `lora capture stop` | A LoRa Capture, as `c` in the App |
| `lora sweep on [from MHz] [to MHz] [step kHz]` / `lora sweep off` / `lora sweep dump` | Sweep a band (863 870 100 by default), with a summary every 2 s (floor, strongest, peaks), or print the latest pass |
| `gnss quiet on` / `gnss quiet off` | The "Pause GNSS for LoRa" setting |
| `imu` | What the motion sensor reads: g on its three axes, then degrees a second (the Compass, issue #16) |
| `gnss status` / `gnss restart` | The receiver's state, and a restart of it |
| `gnss track start` / `gnss track stop` | A Track, as `r` in the GNSS App (the reason is printed if it can't start) |
| `gnss nmea on` / `gnss nmea off` | Prints each NMEA sentence the receiver sends, as `nmea: …` |
| `gnss send <sentence>` | Sends a sentence to the receiver, without the `$` and the checksum (it adds them) |
| `lora noise test [gnss\|quiet]` / `lora noise report` | Sweep under one changed condition at a time to find what raises the noise floor (Wi-Fi goes off for a few seconds); then the result |
| `lora inject <hex> [rssi] [snr]` | A packet into the Scanner as if received (nothing is sent) |
| `crash` | The last crash: which firmware, why, task, PC and backtrace (from the core dump in flash) |
| `coredump erase` | Forgets the core dump |
| `loop spin on` / `loop spin off` | Make the main loop spin without resting, to compare load and radio noise |
| `crash abort` / `crash wdt` | Crash on purpose, or hang the main loop until the watchdog fires |
| `ping <host> [count] [size]` / `nslookup <name> [server]` / `port <host> <port>` / `traceroute <host>` / `cancel` | Network troubleshooting (issue #90): does a host answer and how fast; a name's addresses, from which DNS server and in how long; is a TCP port open, refused or silent; the routers on the way. Each runs on a task of its own and prints as it goes, one at a time; `cancel` stops it |
| `tls <host> [port]` / `ntp [server]` | A TLS handshake that checks nothing, then the certificate said in words: who it is for, who signed it, until when, its SHA-256, and whether this device's roots and the name asked for accept it (about 52 KB of heap while it runs; refused under 70 KB free, and for the few hosts whose handshake would restart the device: ADR 0006). A time server's clock against the device's, with the round trip |
| `ifconfig` / `arp` / `netstat` | The interfaces (Wi-Fi and the VPN) with their addresses, MTU, which is the default route, and the DNS servers; the neighbours heard on the Wi-Fi; what listens and what is connected |
| `ssh user@host[:port]` / `ssh status` / `ssh stop` | Opens the SSH App and connects (the password is asked there, never on a console); the session's state and this device's public key; end the session |
| `scp [-f] [-P port] <file> user@host:path` / `scp [-f] [-P port] user@host:path <file>` | One file between the card and a server, with the device's key, or a password asked (masked) in the Shell, to a server the SSH App already trusts; `-f` replaces a file on the card; `cancel` stops it |
| `uname` | The firmware, its version and the chip it is built for (IRC has `/uname`) |
| `vpn status` / `vpn up [seconds]` / `vpn down` / `vpn import [path]` / `vpn forget` / `vpn auto on\|off` | The WireGuard tunnel: its state, on (for that many seconds, then off by itself: for trying a configuration from afar), off, read a `.conf` from the card (`/vpn/wg0.conf`), erase it, start with Wi-Fi. No key is ever printed |
| `debug status` / `debug off [seconds]` | The Debug Console: whether it's on, has a token and a client; switch it off. With a number of seconds, it comes back by itself after that long |
| `debug on` / `debug token <value>` / `debug token new` | USB serial only: switch it on (making a token if there's none), give it a token of 16 to 64 characters, or make a new one. The token is never printed |
| `help` | Lists the commands |

`scripts/flash.sh` stops a running serial log first, since it would hold the port.

### The Debug Console

Every firmware has the Debug Console (ADR 0010): the serial console over Wi-Fi, on TCP 2323. It is **off** until you switch it on in **Settings → System → Debug Console**, which also makes its token and shows it. With the device on USB, `scripts/flash.sh --debug` flashes it, switches the console on and gives it the token in `~/.config/roro9stack/debug-token`, so nothing has to be typed. Then, with `RORO_OTA_HOST` set to the device's IP:

```sh
scripts/rdbg.py                 # interactive: the console backlog, live lines, and commands
scripts/rdbg.py info            # one command and its reply
scripts/rdbg.py -b tasks        # the same, after the backlog (boot messages and so on)
scripts/rdbg.py -t K7QF-3M2X-9WBD-HT4P-6RNC info   # another device's token; or $RORO_DEBUG_TOKEN
```

The token never crosses the network: the device sends a challenge and `rdbg.py` answers with its HMAC. Five wrong answers in a row close the console for a minute. `debug status` and `debug off` work from anywhere; `debug on`, `debug token <value>` and `debug token new` work over USB serial only.

Every command above works there too, plus a few handled by the PC side or the console's own task:

```sh
scripts/rdbg.py crash           # the last crash, its backtrace decoded against that exact build's ELF
scripts/rdbg.py coredump        # fetch the core dump and decode it all (registers, every task) with esp-coredump
scripts/rdbg.py reset           # restart at once, even if the main loop is stuck
scripts/rdbg.py screenshot      # the screen as a PNG (2x)
scripts/rdbg.py put <file> [card path]    # to the SD card (default /updates/<name>), SHA-256 checked, ~300 KB/s
scripts/rdbg.py get <card path> [file]    # from the SD card
```

So a Firmware Update can also go `rdbg.py put roro9stack-….ota` then `rdbg.py install /updates/roro9stack-….ota`: the Update from SD path, without touching the device.

Every build keeps its ELF in `idf/elves/` (version and digest in the name) for that, and `rdbg.py crash` fetches a release's ELF from Gitea when it isn't there; `scripts/decode_backtrace.sh <version|digest> <addresses>` decodes any backtrace by hand.

After 3 crash restarts in a row the firmware starts in **Safe Mode** (ADR 0005): only Wi-Fi, Firmware Updates and, if it's switched on, the Debug Console, so a fix can be pushed as usual. `reboot` leaves it.
