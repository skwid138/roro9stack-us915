+++
title = "When a connection says \"not enough memory\""
description = "The device has about 105 KB to share, 54 with Bluetooth on, and a secure connection takes 20 to 45 KB. How to free some, and why it happens."
weight = 8
[extra]
tag = "Memory"
+++

## What you see

Something refuses to start and says *Not enough memory*, with how much is free and how much it needs: *Not enough memory (45 KB free, 48 needed): switch Bluetooth off (Settings > Network; it takes a restart)*. After the numbers comes what to do about it: what is open now and holds the most, Bluetooth first. Or the Mesh App says *Waiting for memory*. With enough free in all, a connection may still say *the largest free block is 12 KB, 17 needed*: the memory is there, but in pieces. Or an update check or install makes IRC disconnect for a moment.

## What to do

1. **Do what it says.** It names only what is open: Bluetooth, an SSH session, IRC, the Gemini page, the LoRa Scanner or the mesh.
2. **Bluetooth** (`B` in the Status Bar) holds about 50 KB. Beside it, a Gemini page, an update check, Storage and Notes still work; IRC, SSH and SCP don't. Switch it off in **Settings → Network → Bluetooth**: switching it on again takes a restart.
3. **Stop IRC.** In the IRC App, type `/quit` and press <kbd>Enter</kbd>. IRC disconnects and **stays** disconnected until you type something again, so it does not take the memory back.
4. **Try again.** Start IRC again when you are done: type a line in the IRC App, and it reconnects and rejoins its channels.

## See it

The [System App](/guide/system/)'s **Memory** view shows free memory, the lowest since the device started, and the largest free block, drawn against Gemini's three memory floors (40, 30 and 20 KB). Watch it fall when a connection opens, and recover when it closes.

## What each thing costs

Measured on the device on 2026-11-23. "To start" is the free memory it waits for: what it took at the most, and 10 KB for everything else that moves meanwhile.

| | At the most | While it runs | To start |
|---|---|---|---|
| A Gemini page | 25 KB, about 43 for a large one | its text, up to 64 KB | 40 KB, and 30 left once the page is in |
| An update check, `tls` | 35 to 37 KB | | 38 and 35 KB, in their tasks |
| IRC connecting | 44 KB | 28 KB, and up to 12 KB of lines on screen | 48 KB |
| An [SSH](/guide/ssh/) session | 61 KB | 49 KB | 71 KB, 88 while IRC is connected (room for IRC's next message) |
| `scp`, whatever the file's size | 73 KB up, 78 KB down | | 88 KB, 105 while IRC is connected |
| The [mesh](/guide/mesh/) starting | 28 KB | 18 KB | 38 KB |
| A note open in the editor | 21 KB | 19 KB | one free block of about 16 KB |
| Storage or Notes opening | 3 KB | 1 KB | 16 KB |
| [Repeater Admin](/guide/repeater-admin/) open | 20 KB, logged in, reading a group or tracing | nothing once you leave it | 30 KB |
| [Bluetooth](/guide/bluetooth/), with or without the phone | | 50 KB | 60 KB, at the start (a restart) |
| A LoRa capture, or the LoRa Scanner open | | 7 KB, for its list of 32 packets | |
| The VPN tunnel | | under 2 KB | |
| Showing a PNG | up to 32 KB while it is decoded, in pieces of 4 KB | | |

## Why it happens

The Cardputer's chip has no extra memory (no PSRAM). A secure (TLS) connection costs 20 to 45 KB at its peak, and IRC's own connection holds about 28 KB of the 105 KB there is, more for a moment each time a message arrives: up to 16 KB, in one piece. So a connection also needs one free block of 17 KB. When either is short, the firmware refuses early instead of crashing. This is also why IRC steps aside during an update, and why the daily update check waits until IRC is not connected: see [Updates](/guide/updates/).
