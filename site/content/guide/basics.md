+++
title = "The basics"
description = "The keys, the Launcher, the Status Bar and what happens the first time you switch the device on."
weight = 1
[extra]
group = "Start here"
tag = "Start here"
screens = ["launcher.png", "launcher-radio.png", "help.png"]
+++

## One key to remember

**<kbd>Fn</kbd> + <kbd>h</kbd>, on any screen, lists the keys that work there.** No screen names its keys: that key does. It works everywhere, in a text field too, and <kbd>?</kbd> does the same whenever you are not typing. The arrows scroll the list; any other key closes it.

The list is for *the screen you are on*: in Storage it is the file keys, in a dialog it is the dialog's, in a text field it is the editing keys. Each list ends with the keys that work everywhere.

If you only read one paragraph of this guide, this was it.

## The keys

The Cardputer's keyboard has no arrow keys and no Escape, so the firmware gives a few keys a second job:

| Key | Does |
|---|---|
| <kbd>Enter</kbd> | Opens or confirms the selected item |
| <kbd>`</kbd> | **Back**: one step out of a screen, and out of an App |
| <kbd>Fn</kbd> + <kbd>`</kbd> | **Home**: back to the Launcher |
| <kbd>Fn</kbd> + <kbd>;</kbd> <kbd>.</kbd> <kbd>,</kbd> <kbd>/</kbd> | The arrows: up, down, left, right |
| <kbd>;</kbd> <kbd>.</kbd> <kbd>,</kbd> <kbd>/</kbd> alone | The same arrows, as long as you are **not** typing text |
| <kbd>Fn</kbd> + <kbd>h</kbd>, or <kbd>?</kbd> when not typing | **Help:** the keys of the screen you are on |
| <kbd>Fn</kbd> + <kbd>p</kbd> | **A screenshot:** the screen as it is, saved as a picture in `/screenshots` on the SD card |
| <kbd>Fn</kbd> + <kbd>-</kbd> and <kbd>Fn</kbd> + <kbd>=</kbd> | **Volume** down and up, also with the screen off ([Volume](#volume)) |
| <kbd>Fn</kbd> + <kbd>space</kbd> | **Pauses and plays the [Player](/guide/player/)**, also with the screen off |
| <kbd>Fn</kbd> + <kbd>n</kbd> | **The [Notifications](/guide/notifications/)** of this session, newest first; again to go back |
| <kbd>Tab</kbd> | Switches view in an App that has more than one |
| <kbd>Del</kbd> | Deletes backwards when you type |
| <kbd>opt</kbd> then an accent, then a letter | Types an accented letter: <kbd>opt</kbd> <kbd>'</kbd> <kbd>e</kbd> gives é |

While you type text (a note, an IRC line, a setting), `;` `.` `,` `/` type their own characters and you need <kbd>Fn</kbd> for the arrows. The Status Bar shows `opt` while a compose is waiting for its letter.

## The Launcher

The home screen shows four folders, **Radio**, **Network**, **Local** and **System**, as large icons with their names. Move with the four arrows and open one with <kbd>Enter</kbd>; a folder shows its Apps the same way, and <kbd>Enter</kbd> opens one.

| Folder | Its Apps |
|---|---|
| Radio | [Mesh](/guide/mesh/), [Repeater Admin](/guide/repeater-admin/), [LoRa Scanner](/guide/lora-scanner/), [GNSS](/guide/gnss/) |
| Network | [IRC](/guide/irc/), [SSH](/guide/ssh/), [Gemini](/guide/gemini/), [Wi-Fi Tools](/guide/wifi-tools/) |
| Local | [Notes](/guide/notes/), [Storage](/guide/storage/), [Games](/guide/games/), [LED](/guide/led/) |
| System | [Settings](/guide/settings/), [System](/guide/system/), [Shell](/guide/shell/) |

An open folder has its name in the Status Bar. **Back** goes up one level: from an App to its folder, with that App still selected, and from a folder to the four folders. **Home** (<kbd>Fn</kbd> + <kbd>`</kbd>) always goes to the four folders. Each folder remembers the App you chose last until the device restarts.

Left and right go through every tile and wrap around; up and down stay in the column. A folder of more than four Apps would scroll, with a bar on the right.

**An orange dot on an icon** says something is going on in that App: unread messages in IRC or Mesh, a Track being recorded in GNSS, a Capture running in the LoRa Scanner, a session open in SSH. A folder has the dot when one of its Apps has it.

If you prefer a list of names, **Settings → Display → Launcher** switches between **Grid** and **List**. In the list, a `*` on the right stands for the dot, and a `>` marks a folder.

## The Status Bar

A strip at the top of every screen: the name of the App on the left, and on the right, from the edge inwards:

| Shows | Means |
|---|---|
| the time | The clock, once Wi-Fi, a GNSS fix or the [MeshCore app](/guide/bluetooth/) has set it |
| `[3]` | Unread IRC messages that mention you, or private ones |
| `97%` | The battery (in the warning colour at 15% and under) |
| `SD` | A card is in; the warning colour at 80% full |
| bars and `W` | Wi-Fi connected, with its signal; `W?` is searching; `MON` is the Wi-Fi radio in its monitoring mode, which pauses IRC |
| `SSH` | An [SSH session](/guide/ssh/) is open, whatever App is in front |
| `VPN` | The [WireGuard tunnel](/guide/vpn/) is wanted; brighter once the server has answered |
| `B` | [Bluetooth](/guide/bluetooth/) is on, waiting for the phone; bright while the MeshCore app is connected |
| `DBG` | The Debug Console is switched on (Settings → System → Debug Console); brighter while a PC is connected to it |
| `REC` | A GNSS Track is being recorded |
| `CAP` | A LoRa capture is being recorded |
| `PLAY` or `PAUS` | The [Player](/guide/player/) is playing, or paused |
| `MUTE` | The Volume is at 0 |
| `N3` | Notifications that came since you last opened the [Notifications](/guide/notifications/) |
| `L` | The radio is listening, for the [mesh](/guide/mesh/) or the LoRa Scanner; it lights up for a moment on each packet. A dot after it: a mesh channel or conversation has new messages. `SW` while a Sweep runs |
| `G` or `G12` | The GNSS receiver is searching (`G`, dim), has a 2D fix (`G`), or has a 3D fix with that many satellites (`G12`) |

## Toasts

News from a background service (an IRC mention, a Storage warning, an update that is out) shows as a short message over whatever App is open, and can beep and flash the LED; the screen is at full brightness for the flash, which the LED needs ([LED](/guide/led/)). **Sound & LED** in Settings turns that off. A Toast lasts three seconds; the [Notifications](/guide/notifications/) (<kbd>Fn</kbd> + <kbd>n</kbd>) keep them all until a restart.

## The first start

On a new device a short Setup asks three things, then never appears again. It also tells you about <kbd>Fn</kbd> + <kbd>h</kbd>, twice, and it is the only part of the firmware that names keys on the screen:

1. **Name**, up to 39 bytes: what other mesh users see.
2. **Radio region.** Nothing will transmit until you confirm yours. EU868 is the supported region.
3. **Timezone.**

## The SD card

Put a microSD card in the Cardputer. Without one the radio, GNSS, Wi-Fi and IRC still work, but nothing can be saved: no notes, IRC logs, Wi-Fi scan logs, GPX tracks, LoRa captures, screenshots or saved Gemini pages. The [Storage App](/guide/storage/) shows what is on the card.

The firmware keeps its own folders at the top of the card (`captures`, `gemini`, `gnss`, `irc`, `mesh`, `notes`, `screenshots`, `ssh`, `system`, `updates`, `wifi`). You can use the card in a computer too, but those names are the firmware's.

## Volume

**Volume** is how loud every sound of the device is, from 0 (Muted) to 10: Toasts, the games, the [Player](/guide/player/), every other. <kbd>Fn</kbd> + <kbd>-</kbd> and <kbd>Fn</kbd> + <kbd>=</kbd> turn it down and up on any screen, showing it for a moment with a click at the new level; with the screen off they work as well and leave it off. At 0 the status bar says **MUTE**. It is also in **Settings → This device**, beside **Sound & LED**, which still decides whether a Toast beeps at all.

## The keys, as the device lists them

What <kbd>Fn</kbd> + <kbd>h</kbd> shows on these screens. These tables are generated from the firmware's own lists, so they are always the current ones.

{{ keys(scopes=["launcher", "everywhere", "dialog", "text"]) }}
