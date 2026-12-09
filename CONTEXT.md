# roro9stack

A multi-app handheld operating environment for the M5Stack Cardputer ADV with the Cap LoRa-1262, whose first job is to be a mesh messenger speaking MeshCore (ADR 0011).

## Language

**App**:
A foreground, user-facing program chosen from the Launcher. Only one App is on screen at a time; Apps show and act on what Services hold.
_Avoid_: program, tool, screen

**Launcher**:
The App that lists every other App and starts them. It's the home screen.
_Avoid_: menu, home

**Service**:
A long-lived background capability that keeps running whichever App is in the foreground (e.g. Mesh Service, GNSS Service).
_Avoid_: daemon, task, driver

**Mesh Service**:
The Service that keeps the device participating in a mesh network at all times: receiving, relaying, and sending on behalf of Apps.
_Avoid_: radio, LoRa app

**Radio Service**:
The Service that owns the LoRa radio on the Cap: it configures it, shares the SPI bus with the SD card, and receives in the background. The LoRa Scanner uses it directly; the Mesh Service sits on top of it.
_Avoid_: LoRa driver, modem

**Mesh Protocol**:
One on-air language the Mesh Service can speak: MeshCore (ADR 0011, which replaced Meshtastic). Meshtastic's packets are only read, by the LoRa Scanner. The Mesh Service speaks Mesh Protocols; Apps don't.
_Avoid_: stack, mode

**Node**:
Any device participating in the mesh, including this one. It's identified by its public key (shown by its first bytes) and has a name, which its adverts carry.
_Avoid_: peer, device, station

**Channel**:
A named mesh conversation space defined by a name and a shared key. Every Node on the same Channel can read its traffic.
_Avoid_: group, room (a **Room** is a Node you log in to)

**Direct Message**:
A text message addressed to a single Node instead of a Channel.
_Avoid_: DM (in docs), private message

**Room**:
A MeshCore room server: a Node that keeps the messages posted to it for the Nodes that log in with its password, and sends each one what was posted while it was away. The device is a member of Rooms, not a server (M7). In the Mesh App a Room is a conversation of its own, each post read as "author: text"; the device keeps each Room's password, and logs in when the Room is opened.
_Avoid_: chat room, group

**Repeater**:
A MeshCore Node that passes the mesh's packets on, and takes no messages. Its owner administers it from afar, with an **Admin login**, from **Repeater Admin** or the MeshCore app through the device (M7).
_Avoid_: relay, router, node (alone, when the kind matters)

**Admin login**:
Logging in to a **Repeater** with its admin password, which lets the device read and change its settings. The repeater answers a wrong password with nothing at all. The password that worked is kept on the device with the **Rooms**' (12 in all), and nothing is sent to a Repeater until the device has the real time, since it would drop it as a replay. An admin login makes the Repeater a favourite of the node list. A guest login (the guest password, often none) gets its status, neighbours, owner and base telemetry only.
_Avoid_: session, connection, sign-in

**Access list**:
The Nodes a **Repeater** keeps with their rights there: admin, read-only, or guest (guests aren't saved). Only a Node in it can be heard by the Repeater; an **Admin login** puts the device in it, and an admin's `setperm` changes it. Not the device's own **Permissions**.
_Avoid_: ACL (in docs), contacts, allow list

**Repeater Admin**:
The App that administers a **Repeater** from the device: it lists the Repeaters of the node list, logs in, and shows the Repeater's settings in groups, each row with its value, its default, presets and a value typed, its **RptAdmHelp**, and a confirmation for a Danger command; pages for its status, neighbours, **Access list**, owner and telemetry, a trace, and a Console for any command. Its exchanges are written in the Repeater's conversation in the Mesh App.
_Avoid_: remote admin (the MeshCore app's name for the same), repeater settings, CLI app

**RptAdmHelp**:
The popup that `i` opens on a row of **Repeater Admin** (the owner's name for it): the command the row sends, the values it takes and its default, what it does, and what it changes on the **Repeater** (saved, after a restart, for a while, Danger).
_Avoid_: tooltip, help panel (the **Help panel** lists keys)

**Permissions**:
What a Node may ask of this device (M7): its telemetry (the battery's voltage and the chip's temperature), its position too (only while the GNSS has a Fix), and a few read-only commands (CLI: `ver`, `status`...). None at first; given per Node from the MeshCore app, and kept with the Node on the SD card. A Node without them gets no answer.
_Avoid_: rights, ACL, admin

**Relaying**:
Rebroadcasting another Node's packet so it travels further across the mesh.
_Avoid_: forwarding, repeating

**Capsule**:
A Gemini site: everything served by one host on Geminispace.
_Avoid_: site, server (when the content is meant)

**Saved Page**:
A Gemini page kept on the SD card to read offline, with the URL it came from and when it was saved. Kept until the user deletes it; Storage Clean-up never offers it.
_Avoid_: cache, download (a download is a non-text file saved from Gemini)

**GNSS Service**:
The Service that owns the GNSS receiver on the Cap: it reads its NMEA sentences in the background and holds the current Fix, position, time and satellites.
_Avoid_: GPS (GPS is one constellation among several)

**Fix**:
What the receiver currently knows: none, 2D (position without altitude) or 3D (with altitude), from how many satellites, at what HDOP.
_Avoid_: lock, signal

**Track**:
A route recorded from GNSS positions to a GPX file on the SD card, started and stopped by the user.
_Avoid_: trace, log (a Log is recorded on its own)

**Compass**:
The third view of the GNSS App: a rose turned by the Heading, and the way to the target Place.

**Heading**:
Where the top of the device points, in degrees from true north. It is given by the course over ground while walking or by aiming at the sun, and held by the gyroscope in between.
_Avoid_: course (the course is the direction of travel, from the receiver), bearing (a bearing is the direction to somewhere else)

**Place**:
A named position the user marked, kept as a GPX waypoint on the SD card, that the Compass can lead back to.
_Avoid_: waypoint, POI

**Wi-Fi Service**:
The Service that owns the Wi-Fi radio. It's always in exactly one mode: *Off*, *Connected* (joined to a Saved Network) or *Monitoring* (passively observing). When Wi-Fi is enabled in Settings, it stays Connected whenever a Saved Network is in range. It goes Monitoring only while Wi-Fi Tools needs it, then reconnects.
_Avoid_: network manager

**Saved Network**:
A Wi-Fi network the device may join on its own: its name, its password, and how it gets its address, *Automatic* (DHCP) or *Fixed* (an address, a prefix and an optional gateway typed in Settings). When several are in range, the strongest wins.
_Avoid_: profile, known network

**IRC Service**:
The Service that keeps the IRC connection alive in the background once the IRC App has started it, until the user stops it (`/quit`, or `irc stop` on the console). Once stopped by hand, opening the App again doesn't reconnect; typing a line does. It reconnects after drops, and pauses while the Wi-Fi Service is Monitoring. It does not start by itself after a reboot.
_Avoid_: IRC client (that's the App)

**Buffer**:
One IRC conversation shown in the IRC App: the server, a channel, or a private chat with one nick. Each Buffer counts its unread messages.
_Avoid_: window, tab, room (a **Room** is MeshCore's)

**Mention**:
An IRC message containing the user's nick, or any private message. Mentions raise Notifications; other traffic only counts as unread.
_Avoid_: highlight, ping

**Status Bar**:
The strip shown on every screen with system state at a glance: battery, GNSS fix, mesh activity, Wi-Fi mode and unread count.
_Avoid_: header, top bar

**Notification**:
News from a Service that reaches the user while another App is in the foreground. It shows as a brief Toast and may beep or flash, and stays in the Notifications until a restart.
_Avoid_: alert, popup

**Notifications**:
The App that lists the Notifications of this session, newest first, each with when it came, and opens the App one came from. Fn+n opens it from any screen and goes back there.
_Avoid_: inbox, history, notification centre

**Sniffer**:
The LoRa Scanner mode that passively listens. On the Mesh Service's own radio settings both hear the same packets; on any other settings the Sniffer has the radio and the mesh is paused, visibly, until it is done (M4, Q291).
_Avoid_: monitor (that word belongs to Wi-Fi)

**Sweep**:
The LoRa Scanner mode that takes over the radio to survey frequencies. It pauses the Mesh Service while active.
_Avoid_: scan (ambiguous with Wi-Fi scanning)

**Region**:
The regulatory band plan the device transmits under (here EU868). It sets the allowed frequencies, power and duty cycle. Nothing transmits until it has been confirmed.

**Duty Cycle Budget**:
The share of airtime the Region allows this device to transmit. When it's used up, outgoing traffic waits.

**Shell**:
The App that runs the console's commands on the device itself, and shows what the console prints. Trusted like the USB port, not like the network.
_Avoid_: terminal, command line, REPL

**Tunnel**:
The WireGuard connection to one server, over whatever Wi-Fi the device is on. It carries either everything or the one subnet the device's address in it belongs to. Wanted or not is the user's switch; up or not depends on Wi-Fi, the clock and the server.
_Avoid_: VPN connection, link, session

**Session**:
The one SSH connection to a shell on another machine, from login until either side ends it. It belongs to the SSH Service, not to the SSH App: it goes on while another App is in front.
_Avoid_: connection, tunnel, terminal (the terminal is what draws it)

**Device Key**:
The Ed25519 key pair the device makes for itself to log in over SSH. The private half never leaves the device and is never shown; the public half is meant to be copied to servers.
_Avoid_: identity, SSH key file, certificate

**Sharing**:
Serving the SD card as a web page to a browser on the same network, for as long as the Storage App's Share screen is open, to whoever typed the code that screen shows.
_Avoid_: file server, web server, FTP, upload mode

**USB Drive**:
The SD card offered to a computer over the USB cable, as a drive, for as long as the Storage App's USB Drive screen is open. Meanwhile the card is out for the firmware; USB serial is off from then until the next restart.
_Avoid_: mass storage, MSC, USB mode, Sharing (that is the card served to a browser)

**Screenshot**:
The screen as a PNG in `/screenshots`, taken with Fn+p on any screen or the Shell's `screenshot`. Not the Debug Console's `screenshot`, which sends the screen to a PC.
_Avoid_: capture (a **Capture** is radio packets), screen grab

**Sound File**:
A WAV, MP3 or FLAC file on the card, which the Player plays. Kept in `/music` and its folders, or anywhere else and opened from the Storage App.
_Avoid_: track (a **Track** is a GNSS route), song, audio

**Player**:
The App that plays Sound Files: a folder from the chosen file onwards, shuffled or repeated if asked, and again from where it stopped.
_Avoid_: music app, media player

**Player Service**:
The Service that plays, so that playing goes on after the user leaves the Player, and with the screen off.
_Avoid_: audio service

**Volume**:
How loud every sound of the device is, 0 (silent) to 10: notifications, the Games, the Player, every other. Set in Settings > This device or with Fn+`-` and Fn+`=` on any screen. Whether a notification sounds at all is Sound & LED's.
_Avoid_: level, gain, loudness

**Help panel**:
The list of the keys that work on the screen you are on, opened with Fn+h anywhere (or `?` outside Text Entry). Each App answers for its current state; no screen names keys any other way, except the first-start Setup.
_Avoid_: hints, cheat sheet, shortcuts bar

**Text Entry**:
When an App is editing text. During Text Entry, `;` `.` `,` `/` type their characters and Fn makes them arrows. Otherwise they are arrows on their own.
_Avoid_: insert mode, typing mode (edit mode is a Note's and a ToDo list's)

**Compose Key**:
The `opt` key used as a dead key. Pressing it and then a base letter types an accented character (e.g. `opt` `'` `e` → é).
_Avoid_: modifier, alt

**Log**:
History the device records automatically in the background: mesh message history, IRC logs, Wi-Fi scan logs.
_Avoid_: history file, dump

**Capture**:
Data the user explicitly starts recording, such as Wi-Fi packet captures and LoRa Sniffer captures.
_Avoid_: dump, log

**Storage Warning**:
The Notification raised once per boot when the SD card passes 80% full. It points at the Storage App, where Maintenance holds Storage Clean-up.

**Storage Clean-up**:
The screen where the user deletes old Logs and Captures by category and age, with a preview of the space freed. Notes are never offered for deletion. It lives in the Storage App, under Maintenance.

**Note**:
A text file in `/notes`, written on the device in the Notes App: Gemtext (`.gmi`), or plain text (`.txt`). Listed by its first line. Opened in **view mode**, drawn as a page (Gemtext) or as it is (plain text), and changed in **edit mode**, as raw text. Saved without being asked; never offered by Storage Clean-up.
_Avoid_: memo, document

**ToDo list**:
A Markdown task list in `/todo`, made in the ToDo App: its first line the title, then an **Item** a line, `- [ ]` or `- [x]`. Opened in **check mode**, where an Item is checked or unchecked with a key, and changed in edit mode, as raw text. Lines that aren't Items (a `##` heading, text) are kept and shown, with nothing to check.
_Avoid_: checklist, task

**Item**:
One line of a ToDo list that can be checked: `- [ ] milk`. Checked, it stays in its place until the checked Items are cleared.
_Avoid_: task, entry

**Reminder**:
A name, an optional description, a date and time, and a repeat (once, daily, weekly), made in the Reminders App. When its time comes it raises a Notification; a one-off is then done, a repeating one moves to its next time. Kept on the card, in `/reminders/reminders.md`, its time in local time.
_Avoid_: alarm, event, appointment

**Reminder Service**:
The Service that fires Reminders, whatever App is in front and with the screen off. Nothing fires before the clock is set, nor while the SD card is out; what came due meanwhile fires once both are there, as missed.
_Avoid_: scheduler

**Gemtext**:
The text format of Gemini pages, in `.gmi` files: one kind of line per line, text, a link, a heading of three levels, a list item, a quote, and blocks kept as they are. The Gemini App, Notes and Storage draw it the same way, as a page.
_Avoid_: markdown, gemini file, `.gemtext`

**Storage App**:
The App that browses the SD card: folders and files, a clipboard for one item at a time (copy, cut, paste), rename, delete, new folder, and a viewer for each kind of file the firmware writes. The top-level folders, `/gemini/cache` and files being written are read-only.
_Avoid_: file manager, Files, explorer

**Maintenance**:
The part of the Storage App that deletes in bulk: the card's usage, Storage Clean-up and erasing the card. Reached through a warning.
_Avoid_: Settings > Storage

**Firmware Update**:
Installing a new firmware image without a USB cable: pushed over Wi-Fi from the developer's PC, read from the SD card, or downloaded from the project's Gitea **Release**.

**Release**:
A tag `v*` on the project's Gitea with a signed **Update File**, a factory image for USB, the ELF to decode crashes and checksums, built and published by CI. The device reads them to look for updates.
_Avoid_: flash, upgrade (alone)

**Game**:
Something played inside the Games App: Pong, Snake, Tetris, Minesweeper, 2048 or Asteroids. A Game is not an App: it has no tile in the Launcher, and is found again paused when the Games App is left in the middle of one.
_Avoid_: mini-app, toy

**Update File**:
One signed file (`.ota`) that carries a firmware version, its image and a signature. The same file works over Wi-Fi and from the SD card. Anything not signed with the project's key is refused.
_Avoid_: binary, bin

**Probation**:
The state of newly installed firmware until it proves healthy: booted, UI drawn, Services started, 30 s without a crash, and Wi-Fi connected if it's configured. Then it's confirmed for good.
_Avoid_: trial, test mode

**Rollback**:
Returning automatically to the previous firmware when new firmware resets or crashes during Probation.
_Avoid_: revert, downgrade (a downgrade is installing an older version on purpose)

**Safe Mode**:
What the firmware starts instead of everything else after 3 crash restarts in a row: Wi-Fi and Firmware Updates (and the Debug Console if it's switched on), so it can be fixed without a cable. A normal restart leaves it.
_Avoid_: recovery mode, failsafe

**Debug Console**:
The console over Wi-Fi, in every firmware but off until switched on in Settings: live log lines and the serial commands, for whoever holds the device's token.
_Avoid_: telnet, remote shell, Debug Build (there is one firmware)

## Relationships

- The **Launcher** starts **Apps**. Exactly one **App** is in the foreground.
- **Services** keep running underneath, regardless of which **App** is in the foreground.
- The **Mesh Service** speaks one or more **Mesh Protocols** and tracks the known **Nodes**.
- The **Wi-Fi Service** is either Connected or Monitoring, never both. Monitoring pauses the **IRC Service**, which reconnects and rejoins its **Buffers** afterwards.
- The SSH App draws the one **Session**; the **Session** and the **IRC Service**'s connection don't fit in memory together, so each waits for the other.
- **Services** raise **Notifications**; the **Status Bar** summarises **Service** state, and counts the **Notifications** not seen yet.
- The **Radio Service** owns the radio; the **Mesh Service** and the LoRa Scanner use it.
- A **Sweep** pauses the **Mesh Service**; a **Sniffer** does not.
- Every transmission is bounded by the **Region** and its **Duty Cycle Budget**.
- Past 90% SD usage, **Logs** stop being written; the remaining space is kept for **Captures**. Nothing is deleted without the user's confirmation.
- The **Player Service** goes on playing after the user leaves the **Player**; meanwhile the Player has its **Badge**, and notifications still sound over it. **Volume** governs both.
- A **Firmware Update** installs an **Update File**; the new firmware runs on **Probation**, and fails back by **Rollback**.
- **Rollback** covers new firmware; **Safe Mode** covers confirmed firmware that keeps crashing.
- A **Tunnel** rides on the **Wi-Fi Service**'s connection and ends with it; the next connection starts it afresh.
- **Sharing** lasts as long as its screen: leaving the **Storage App** ends it.
- A **Node** may be in several **Channels**. A **Direct Message** targets exactly one **Node**. A **Room** is a **Node** too: its posts reach only those logged in to it.
- A **Repeater** is a **Node**; **Repeater Admin** administers one at a time, after an **Admin login** that puts the device in its **Access list**. **Rooms** and **Repeaters** share one store of passwords.
- **Permissions** are what other **Nodes** may ask of this device; a **Repeater**'s **Access list** is what the device may ask of it.

## Flagged ambiguities

- "LoRa" was used both for the radio and for the mesh. Resolved: say **Mesh Service** for the always-on participation and **Mesh Protocol** for the on-air format. The LoRa Scanner **App** uses the radio directly and doesn't speak a **Mesh Protocol**.
- "Channel" has three meanings here. Resolved: an unqualified **Channel** is the mesh one. The others are always qualified as "IRC channel" (a kind of **Buffer**) and "Wi-Fi channel" (radio frequency, 1–13).
