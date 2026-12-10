+++
title = "Repeater Admin"
description = "Administer a MeshCore repeater from the keyboard: log in, read its status, neighbours, access list and telemetry, change any setting with its default, presets or a value typed, trace the path to it, and send any command."
weight = 3
[extra]
group = "Radio"
tag = "Repeater Admin"
screens = ["repeater-admin.png", "rptadm-choice.png", "rptadm-help.png", "rptadm-danger.png"]
+++

Repeater Admin administers a **MeshCore repeater**, yours most likely, from the device, over the mesh: it logs in with the repeater's admin password, reads what the repeater says about itself, and changes its settings. Each setting the repeater takes from afar has a row, with its value, its default, a few presets and a short explanation, the **RptAdmHelp**. What a row can't do, the **Console** sends as typed.

It speaks to **repeater-v1.19.0**, the latest MeshCore repeater; an older one answers most of it, and says `Unknown command` to what it doesn't know. The [MeshCore app](/guide/bluetooth/#a-repeater-from-the-app) on a phone can administer a repeater through the device too.

## Before you start

- **Mesh on Sending** (Settings → GNSS and radio → Mesh), as for any message: see the [Mesh App](/guide/mesh/).
- **The real time.** A repeater drops any login, request or command stamped earlier than the last one it saw from the device, so until the device has the real time (Wi-Fi, a GNSS fix, or the [phone](/guide/bluetooth/)), Repeater Admin sends nothing and says **No real time yet**.
- **The repeater on the node list.** It shows once its advert is heard (the Mesh App's nodes).
- **Its admin password.** A guest password, or none, logs in too, but a repeater answers commands only to an admin.

## Logging in

The first screen lists the repeaters of the node list, **favourites first** (marked `*`), with how far away they are (`direct` or in hops) and `saved` once their password is kept.

1. <kbd>Enter</kbd> on one logs in with the password kept for it, or asks for it (shown as stars). <kbd>p</kbd> asks for a password even when one is kept.
2. **Logging in to …** waits for the answer. A password that works is **kept on the device**, as a room's: at most 15 characters (a longer one is cut to 15, as upstream sends it and the repeater keeps it), never shown again, for 12 rooms and repeaters in all.
3. **A wrong password gets no answer at all**: after the time the answer would take, plus 2 seconds, it says **No answer**. Try another with <kbd>p</kbd>.

Logged in as admin, the repeater becomes a **favourite** of the node list, so a full list never drops it; unmark it in the [MeshCore app](/guide/bluetooth/) if you wish. The header says **admin** or **guest**.

A repeater is also opened from the [Mesh App](/guide/mesh/#a-repeater): <kbd>r</kbd> on its node page, or <kbd>Ctrl</kbd> + <kbd>a</kbd> in its conversation.

## The groups

| Group | Has |
|---|---|
| **Status** | The repeater's status page (below), its firmware, board, role and public key |
| **Neighbours** | The repeaters it hears directly; **Discover** asks them to answer |
| **Access list** | Who may log in with more than a guest's rights; **Set permissions** |
| **Owner** | Its firmware, name and owner text; **Owner info** to change it |
| **Telemetry** | Its battery and temperature, and its sensors' settings |
| **Radio** | Radio settings, TX power, RX boost, and a radio tried for some minutes |
| **Forwarding** | Repeat on or off, hop limits, loop detection, delays, airtime factor, duty cycle, busy threshold, listen first (CAD) |
| **Adverts** | An advert now, zero-hop or not, the intervals, its position in its adverts |
| **Name and passwords** | Its name, its admin, guest and read-only passwords, and its identity key |
| **Clock** | Its clock, synced from the device's or a time typed, and a reset of its clock with a restart |
| **GPS and position** | Its GPS, and the position it gives |
| **Regions** | Its flood regions |
| **Power and log** | Power saving, its packet log, clearing its counts, restarting it |
| **Console** | Any command, as typed (below) |
| **Trace** | The path to it and back (below) |

**Opening a group reads its values**, one command after another, each waiting for its reply before the next goes: a row shows `...` until its value comes. What was read is kept until you leave the App; <kbd>r</kbd> reads the group again. A value too long for its row is cut short (`..`), and a reply of several lines, as `neighbors` gives, shows as **3 lines, i**: <kbd>i</kbd> shows it whole. Each command is a packet there and one back, direct once a path is known, within the [10% airtime limit](/guide/mesh/#rules-it-keeps).

A row that gets no reply in time says **no answer**: nothing is sent again by itself. <kbd>Enter</kbd> sends it again, with a new time stamp, since the repeater ignores the same one twice.

## Changing a setting

<kbd>Enter</kbd> on a row lists its values:

1. **Default:** the value of a new repeater (none where its board sets it, as for the radio or the power);
2. the **presets**: a few useful values;
3. **Other...**: a value typed. It is **checked on the device** against what the repeater takes (a range, a list of words, a length), and one it would refuse is never sent: the device says why.

The value now is marked `*`. The repeater's reply shows at the foot of the screen, and the row takes the new value.

A row without values (**Discover**, **Advert now**, **Restart**…) runs at <kbd>Enter</kbd>; a row that only reads, reads again.

## RptAdmHelp

<kbd>i</kbd> on a row, or on its list of values, opens its **RptAdmHelp**: the command it sends, the values it takes and its default, what it does, and what it changes: saved on the repeater, after its next restart, until its next restart, for a while, or a restart itself. Under it, **Read:** gives the value the repeater last answered, in full (never a password's). <kbd>i</kbd> or <kbd>Enter</kbd> closes it.

## Danger commands

Some commands can cut you off from the repeater, or change who may administer it. Before sending one, the device **asks, and says what it does**, with **Cancel** first:

- the radio settings and a radio tried for some minutes (on settings other than the device's, the repeater is out of reach), the TX power;
- **Repeat off** (it stops forwarding anything);
- the admin and guest passwords, and **Set permissions**;
- **Switch off**, **Reset clock, restart**, and its **Identity key**.

The rows that put a position in its adverts or read its GPS fix say so in their RptAdmHelp: the device doesn't ask, but think who hears its adverts.

Two commands aren't offered as rows at all, only typed in the Console, which then asks the same way: `start ota`, which opens a Wi-Fi access point with **no password** through which anyone in range can flash the repeater, and `region load`, after which every line is read as a region until a blank one.

**`setperm` with the device's own key and 0 is refused**: it would take the device off the access list, and with it every later command.

## Passwords

A command that sets a password, and the repeater's reply to it (which repeats the password), are written `****` in the history and on the card. Once the repeater confirms a **new admin password**, the device keeps it for the next login.

## The pages

The first row of **Status**, **Neighbours**, **Access list**, **Owner** and **Telemetry** opens a page, asked of the repeater when the group opens. <kbd>r</kbd> asks again.

| Page | Shows |
|---|---|
| **Status** | Its battery, how long since its start, the packets it received and sent (flood and direct), its airtime, the noise floor, the last signal, the duplicates, and errors |
| **Neighbours** | The repeaters it hears directly: their key's start, their SNR, and how long ago. Ten at a time: <kbd>m</kbd> asks for more |
| **Access list** | The nodes with rights there, their key's start and role (admin, read-only); guests aren't kept. This device is marked |
| **Owner** | Its firmware, its name and its owner text |
| **Telemetry** | Its battery and chip temperature, and what other sensors it reads |

A guest gets the status, the neighbours, the owner and base telemetry; the access list and every command need an admin.

## Trace

**Trace** sends a trace packet to the repeater **by the route known to it, and back** the same way (to a direct neighbour: there and back). Each repeater on the way adds the SNR it heard it at; <kbd>Enter</kbd> sends one, and the page lists each hop and its SNR, then the device's own. No answer in time says so: <kbd>Enter</kbd> sends another. A route is learnt when a login or a message goes by flood.

## The Console

The **Console** sends any command as typed, `ver`, `get radio`, `neighbors`, a board's own command, and lists what was sent and each reply. <kbd>Fn</kbd> + <kbd>;</kbd> and <kbd>.</kbd> bring back what you typed (passwords as `****`); <kbd>Alt</kbd> + <kbd>;</kbd> and <kbd>.</kbd> scroll. A command that a row also has is checked as that row's value would be, and a Danger one asks first. A read or a change typed there fills its row too.

## Where the exchanges go

Every command sent and every reply is written in **the repeater's conversation in the [Mesh App](/guide/mesh/)**, the command as yours (`$ get tx`), the reply as the repeater's, and on the card with it: not unread, and **no Notification**. The status, neighbours and access list are shown here only.

## Memory

Repeater Admin takes about 20 KB when it opens and gives it back when you leave it: what it read, its Console and its login are forgotten then. With too little memory free, it says **Not enough memory** and what to close; see [Not enough memory](/howto/not-enough-memory/).

## The keys, as the device lists them

What <kbd>Fn</kbd> + <kbd>h</kbd> shows on these screens. These tables are generated from the firmware's own lists, so they are always the current ones.

{{ keys(scopes=["rptadm", "rptadm-password", "rptadm-groups", "rptadm-rows", "rptadm-choice", "rptadm-value", "rptadm-page", "rptadm-trace", "rptadm-console", "rptadm-help"]) }}
