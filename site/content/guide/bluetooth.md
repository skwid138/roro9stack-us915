+++
title = "Bluetooth"
description = "The official MeshCore app on an Android phone, over Bluetooth: the device's nodes, channels and messages on the phone, and sending through it."
weight = 6
[extra]
group = "Radio"
tag = "MeshCore app"
screens = ["bluetooth.png", "bluetooth-pin.png"]
+++

With **Bluetooth** on, the official **MeshCore app** on an Android phone drives the device: it shows the device's nodes as its contacts, its channels and messages, and sends through it. The device stays its own node, with its own key and its own screens: a message sent from the phone shows in the [Mesh App](/guide/mesh/), and the other way round. One phone at a time.

Bluetooth is **off** by default. Checked with MeshCore app v1.51.1.

## Switching it on

1. **Settings → Network → Bluetooth**, and switch it on.
2. Say yes to **Restart with Bluetooth?**: Bluetooth starts with the device. Its memory is given back to the rest of the firmware at every start while it is off, so switching it on takes a restart; switching it off doesn't.

`B` appears in the [Status Bar](/guide/basics/#the-status-bar), dim while the device waits for the phone, bright while the app is connected.

## Pairing the phone

1. In the MeshCore app, connect by Bluetooth and pick **MeshCore-** followed by the device's **Name** (Settings → This device).
2. The device shows **Pair with the phone** and a 6-digit PIN, in large figures. Type it on the phone, **within 30 seconds**.
3. The app reads the device: its name, its contacts and its channels.

The PIN is new each time; there is no fixed one. Once paired, the phone **reconnects by itself**, after a restart of either side too, with no PIN. One phone is paired at a time: pairing another forgets the first.

The app's **Configure your device** wizard fails at some steps (the device keeps its position and radio to its own Settings, see below): skip it.

**Forget the phone** on the same Settings page makes it ask for a PIN again. Forget the device on the phone too (Android: Settings → Connected devices → the gear beside it → Forget), or the phone will try the old pairing and fail.

## What the app can do

| In the app | On the device |
|---|---|
| **Contacts** | The node list: the 24 nodes most recently heard, as the [Mesh App](/guide/mesh/#nodes) shows them. Deleting a contact drops the node until its next advert |
| **Favourite** | Kept: a favourite stays on the list when it's full, and after a restart |
| **Telemetry and Remote admin** toggles | What that node may ask of the device: see [what the device answers](#what-the-device-answers-other-nodes). Kept with the node on the card, after a restart too. With the favourite, the only changes to a contact the device takes |
| **Channels** | The device's channel list, Public first: the app can add, change and leave channels |
| **Messages** | Channel and private messages, with **delivered** on private ones, as from the Mesh App |
| **Rooms** | Logs in to a room server and posts, as the [Mesh App](/guide/mesh/#rooms) does; a password that works is kept on the device |
| **Repeaters** | Logs in to a repeater as its admin and opens the app's admin screens: see [a repeater from the app](#a-repeater-from-the-app) |
| **Trace path**, **Discover path** | A trace along a path and back, with the SNR of each hop; a path discovery, by flood, which finds the way to a node and back |
| **RX log** | Every packet the device hears, as it hears it, while the app is connected |
| **Advert** | Sends the device's advert |
| **Time** | The phone's clock sets the device's when neither Wi-Fi nor a GNSS fix has, so the device can send with neither |
| **Remote admin** of another node | Commands (`ver`, `status`, a repeater's `neighbors`...) go to that node, if it allows the device. The command and the reply also show in that node's conversation in the [Mesh App](/guide/mesh/), the command as yours (`$ ver`), the reply as the node's: not unread, and no Notification |
| **Telemetry** of another node | Asks it for its battery, temperature and position, as much as it allows; a repeater's status and neighbours too |
| **The device's own telemetry** | Its battery, its temperature and, while the GNSS has a fix, its position |
| **Device console** | Commands run on the device itself: see below |
| **Statistics** | The device's radio and packet counts since the start |
| **Share**, **Export**, **Import** a contact | A node's last advert as the device received it, kept with the node on the card: **Export** gives it to the app (to publish a repeater on the [MeshCore map](#a-node-on-the-map), or as a link), **Share** sends it again to the nodes in range, **Import** adds a node from one. Exporting the device itself gives a fresh advert of its own. Only adverts heard since v0.38.0 are kept: a node heard before needs a new advert first |
| **Sign** | Signs up to 2 KB with the device's key, for a service that asks the device to prove who it is (the map does) |
| **Reboot** | Restarts the device |
| **Factory reset** | Asks on the device's screen first, **Cancel** chosen: see [factory reset](#factory-reset) |
| **Custom vars** | `gps`: the GNSS on (1) or off (0), as Settings switches it |
| **Raw data**, **raw packets**, **path hash mode** | Sent as given, within the [10% airtime limit](/guide/mesh/#rules-it-keeps); a raw packet must be one MeshCore can read. The path hash mode applies to the floods the device starts |

What it **can't** do: change the device's position or radio settings (Settings owns them: the app's radio, power and position are taken only when they are the ones the device already uses, and a position of 0, 0 stops the adverts carrying one), change its tuning (the receive delay and airtime factor, which the airtime limit relies on), set its PIN, or reach its key, which leaves the device by USB only (the app says the export is **disabled**). It can change the device's **Name** (1 to 31 bytes from the app), as Settings would: it goes out in the next advert. The device's rules hold for the app too: with **Mesh** on **Listening**, its messages are refused (the app says **Bad State**), and the [10% airtime limit](/guide/mesh/#rules-it-keeps) counts what it sends.

**Messages wait for the phone:** while it is away, the device keeps the last **16** messages it receives for it, and the app gets them when it connects again. A private message sent to the device while the phone is away is still marked delivered at once: the device received it.

## A repeater from the app

The app administers a MeshCore repeater through the device, as [Repeater Admin](/guide/repeater-admin/) does on the device itself:

1. In the app, open the repeater's contact and log in with its **admin password**. The app's admin screens open once the repeater says yes; the password is then **kept on the device**, as a room's, for [Repeater Admin](/guide/repeater-admin/) too. Only its first 15 characters are sent, as MeshCore's own firmware does: a repeater keeps no more.
2. **Status**, **Neighbours**, **Access list**, **Owner info** and **Telemetry** fill from the repeater's answers.
3. Its **command line** sends commands (`ver`, `get radio`...): each command and its reply also show in the repeater's conversation in the [Mesh App](/guide/mesh/#a-repeater), a password written `****`.

**A wrong password gets no answer at all**, as from MeshCore's own firmware: the app's wait ends on its own. **Without the real time**, the device refuses the login and every request to a repeater (the app says **Bad State**), since the repeater would drop them as replays: let Wi-Fi, a GNSS fix or the phone set the clock first. A successful admin login makes the repeater a **favourite**, so a full node list doesn't drop it.

**Trace path** goes along the path you give and comes back with the SNR each hop heard it at. **Discover path** asks a node by flood, within the [10% airtime limit](/guide/mesh/#rules-it-keeps), and shows the way there and back without changing the route the device keeps. The **RX log** lists every packet heard while the app is connected, and costs no airtime and under 1 KB of memory; when Bluetooth can't keep up, packets are left out of it, never the app's answers.

## A node on the map

The app's **publish on the map** works through the device: open the node's contact (a repeater you administer, say) and publish it. The app asks the device for the node's advert as it was received, then has the device sign its request. The node must have advertised since the device's update to v0.38.0: in [Repeater Admin](/guide/repeater-admin/), **Adverts** → **Zero-hop advert** makes your repeater send one now.

## Factory reset

The app's **factory reset** doesn't erase anything by itself: the device asks on its screen, over any App, **Factory reset? Cancel in 30 s**, with **Cancel** chosen. **Erase** removes the mesh's state only: the device's MeshCore key (a new one is made when it next sends), its channels, the passwords kept for rooms and repeaters, its position setting, and `/mesh/` on the card, so every node and conversation. Wi-Fi, Bluetooth, the name and the other Apps' settings stay. The device then restarts. **Cancel**, or no answer in 30 seconds, keeps everything, and the app is told it was refused.

## The device console

The app's **device console** runs commands on the device itself. As the owner's phone, paired with a PIN, it may run:

| Command | Answers |
|---|---|
| `ver` | The firmware's version and build date |
| `board` | The device's model |
| `get name`, `set name <name>` | The device's **Name**, as Settings has it: 1 to 39 bytes |
| `get radio`, `get freq`, `get tx` | The mesh's radio settings and power (read only) |
| `status` | The version, how long since the start, the battery, whether Mesh is Sending or Listening, and how much of the hour's airtime share is used |
| `get tz.offset` | How many hours the device's time zone is off UTC now, summer time included |
| `set tz.offset <h>` | Keeps the time zone if it is already that far off now; otherwise sets a fixed zone `h` hours off UTC, without summer time (Settings then shows **Custom**) |
| `reboot` | Restarts the device once the reply is sent |

The radio, Wi-Fi, the PIN and the key answer **Not allowed here**: Settings stays the place for them. Anything else is an **Unknown command**. Each command run is written on the device's console.

## What the device answers other nodes

Each node has **permissions**: what it may ask of the device. None at first; the app's **Telemetry** and **Remote admin** toggles on that contact give them.

| Permission | What the node gets |
|---|---|
| **Telemetry** (base) | The battery's voltage and the chip's temperature |
| **Location**, with base | The exact position too, **only while the GNSS has a fix**: never the Mesh position from Settings, never an old fix |
| **Environment** | Nothing: the device has no such sensor |
| **Remote admin** | A few commands, read only: `ver`, `board`, `get name`, `get radio`, `get freq`, `get tx` and `status` |

A node without the permission gets no answer at all. Any other command, `set` ones included, answers **Not allowed here** or **Unknown command**: a node can't change anything on the device, and `status` never tells a position or other nodes. The same command sent again (the same time stamp) runs once. Each command run, each telemetry given and each command refused is written on the device's console, never shown in the Mesh App; a command from a node without **Remote admin** reaches the phone's app, as the MeshCore firmware does.

## Bluetooth and Wi-Fi together

Wi-Fi stays on beside Bluetooth, with the [VPN](/guide/vpn/) and the mesh. Bluetooth takes about 50 KB of memory; what is left, about 84 KB with the phone connected, is enough for **Gemini, IRC, [SSH](/guide/ssh/) and update checks**, one at a time. **SCP** needs more than that: it says "not enough memory" while Bluetooth is on, and names Bluetooth. Switch Bluetooth off for it.

**Updates** need Bluetooth off too, whether checked and downloaded from the server or pushed over Wi-Fi: switch it off, update, and switch it on again after the restart.

## In the Shell

| Command | What it does |
|---|---|
| `ble status` | The state, the connected and the paired phone, and what went through |
| `ble on` | Bluetooth on, and a restart |
| `ble off` | Bluetooth off, at once |
| `ble forget` | Forget the paired phone |

## The keys, as the device lists them

What <kbd>Fn</kbd> + <kbd>h</kbd> shows on this screen. This table is generated from the firmware's own lists, so it is always the current one.

{{ keys(scopes=["bluetooth"]) }}
