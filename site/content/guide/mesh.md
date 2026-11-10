+++
title = "Mesh"
description = "Read the MeshCore mesh: the channels you follow, and the nodes around. It only listens, for now."
weight = 16
[extra]
tag = "Mesh"
screens = ["mesh-channels.png", "mesh-channel.png"]
+++

The Mesh App reads **MeshCore**, the mesh heard most around here, with the **Cap LoRa-1262**. It **never transmits** yet: it follows channels and lists nodes, but can't send, and nobody can write to it. Sending comes with the next version of the mesh.

It listens **in the background**, whatever App is open and with the screen off, while **Settings → GNSS and radio → Mesh** is on (the default). It uses MeshCore's European setting, "EU/UK (Narrow)": 869.618 MHz, 62.5 kHz wide, SF8, coding rate 4/8. The radio's `L` in the Status Bar shows it is listening, and flashes on each packet.

When the [LoRa Scanner](/guide/lora-scanner/) listens on another setting, or sweeps, it has the radio: the mesh is **paused**, and the Mesh App says so. On the MeshCore preset both hear the same packets.

## Channels

The first view lists the channels you follow, with how many new messages each has. <kbd>Enter</kbd> reads one, newest at the bottom.

| Kind | Is |
|---|---|
| **Public** | The channel every MeshCore node has. Its key is published: anyone can read it. Always there. |
| **Hashtag**, `#name` | A channel whose key is worked out from its name: anyone who knows or guesses the name reads it. Follow one by typing `#` and its name. |
| **Private** | A channel with a secret key, which whoever made it shares. Follow one by typing its name, a space, and the secret as 32 hex digits. |

Eight at most, Public included. The name a message shows before the `:` is what its sender wrote: it isn't signed, and anyone can use any name.

A message on a channel that isn't open adds to its count, puts a dot after the `L` in the Status Bar, and shows as a Notification, **silently**: **Settings → GNSS and radio → Mesh sound** makes it sound like any other.

## Nodes

<kbd>Tab</kbd> lists the nodes heard, most recent first: what kind each is (chat node, repeater, room server, sensor), how long ago it was heard and, when both it and the GNSS have a position, how far it is. <kbd>Enter</kbd> shows a node's page: its signal (RSSI and SNR), how many repeaters its advert came through, its position, and the distance and bearing to it.

A node is listed once its **advert** is heard and its signature checks out: a node sends one now and then, so a quiet mesh takes a while to fill the list. An advert older than the last one from the same node (a replay) and one whose signature fails (forged) are dropped. The device keeps the 24 most recently heard in memory, and all of them on the card.

## What is kept, and where

Everything heard goes to the SD card, in `/mesh/`, as **plain text**: `nodes.log` for the nodes, and a file per channel for its messages. Anyone holding the card can read them. Removing a channel stops following it; what it had stays on the card.

Without a card, or with a card over 90 % full, nothing is saved: the App says **not saved**, and keeps the newest messages in memory until the device restarts. The App shows the messages kept in memory, 50 a channel at most: older ones are on the card.

When memory is short (the VPN, IRC and an SSH session all open, say), the mesh waits to start, and the App says **Waiting for memory**.

## In the Shell

| Command | Does |
|---|---|
| `mesh status` | Listening or paused; packets heard; adverts verified, forged and replayed; messages read and on channels not followed; where the history goes |
| `mesh nodes` | The nodes, with their signal, hops and position |
| `mesh channels` | The channels followed, and their files |
| `mesh channel add #name` | Follows a hashtag channel |
| `mesh channel remove <name>` | Stops following a channel |
| `mesh rx on` / `mesh rx off` | Each node and message on the console as it is heard |
| `mesh on` / `mesh off` | The same as the Settings switch |

## The keys, as the device lists them

What <kbd>Fn</kbd> + <kbd>h</kbd> shows on these screens. These tables are generated from the firmware's own lists, so they are always the current ones.

{{ keys(scopes=["mesh", "mesh-channel", "mesh-nodes", "mesh-node", "mesh-add"]) }}
