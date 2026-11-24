+++
title = "Player"
description = "WAV, MP3 and FLAC from the card, a folder at a time, on after you leave the App and with the screen off."
weight = 14
[extra]
group = "Local"
tag = "Player"
screens = ["player.png", "player-now.png"]
+++

The Player plays **Sound Files** from the SD card: **WAV**, **MP3** and **FLAC**. Put them in **/music** on the card, in folders if you like (an album a folder); the Player opens there. A Sound File anywhere else plays too: choose it in the [Storage App](/guide/storage/).

The sound is mono: the device has one speaker. A stereo file plays with its two sides mixed. How loud it plays is the **Volume** ([Basics](/guide/basics/)): <kbd>Fn</kbd> + <kbd>-</kbd> and <kbd>Fn</kbd> + <kbd>=</kbd>.

## A folder

The folder lists its folders, then its Sound Files, by name. Each file shows its **title**, from its tags when it has some (an MP3's ID3 tags, a FLAC's Vorbis comments, a WAV's INFO), its name otherwise, and its **length**, as they are read. **Enter** on a file plays it, **then the rest of the folder after it**; at the end of the folder the Player stops, unless repeat is on. **Tab** shows what is playing, and Tab or Back there comes back to the folder.

While nothing plays, the first row offers to **Resume** the last file where it stopped. The Player keeps that place across restarts: for a long podcast or an audiobook.

## Now Playing

The title and the artist, a bar with the time played and the whole length, where the file is in the folder (`3/12`), its format, and whether **shuffle** and **repeat** are on.

**Playing goes on when you leave the App**, and with the screen off. Meanwhile the status bar says **PLAY** (or **PAUS**) and the Player's icon has its dot. Notifications still sound over the music.

<kbd>Fn</kbd> + <kbd>space</kbd> pauses and plays on **from any screen**, and also with the screen off, which then stays off; with nothing playing it resumes the last file. Paused for 10 minutes, the Player stops, to give its memory back; Resume finds the place again.

## What plays

| Format | Plays |
|---|---|
| **WAV** | uncompressed (PCM), 8 or 16 bits, mono or stereo, up to 48 kHz |
| **MP3** | MPEG 1, 2 and 2.5 Layer III, at any bitrate, constant or variable |
| **FLAC** | 8 to 24 bits, mono or stereo, up to 48 kHz |

A file over 48 kHz, or with more than two channels, is refused, and so is one that isn't what its name says. **Moving in a file**: exact in a WAV and a FLAC, within a second or so in an MP3.

**Memory.** A WAV takes about 42 KB, an MP3 65, a FLAC 87 to 99. With **Bluetooth on**, a FLAC usually doesn't fit: the Player says so and names what to close or switch off. In the middle of a folder, a file that doesn't play is skipped, with a short message.

## The keys, as the device lists them

{{ keys(scopes=["player", "player-now"]) }}
