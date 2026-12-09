+++
title = "User guide"
description = "How to use each App on the Cardputer: the keys, what the screens show, and what is written to the SD card."
template = "guide-index.html"
sort_by = "weight"
page_template = "guide-page.html"

[extra]
# The pages under these headings, in this order: the Launcher's folders (docs/milestones/U2.md).
groups = ["Start here", "Radio", "Network", "Local", "System"]
+++

This guide says what the firmware does **today** and nothing else. Start with the basics (the keys, the Launcher, the first start), then read the page of any App. **On the device itself, <kbd>Fn</kbd> + <kbd>h</kbd> lists the keys of whatever screen you are on:** nothing else on a screen names them. It describes the latest release; the numbers and key names come from the firmware's own source.

**The mesh listens by default, and sends once you choose.** The [Mesh App](/guide/mesh/) follows MeshCore channels and lists the nodes around, in the background; with **Settings → GNSS and radio → Mesh** on Sending, it also sends messages, private ones with a receipt, and its own advert, within 10% of the air.

**Three things work on every screen:** <kbd>Fn</kbd> + <kbd>h</kbd> for the keys, <kbd>Fn</kbd> + <kbd>p</kbd> for a screenshot, and <kbd>Fn</kbd> + <kbd>`</kbd> to go back to the Launcher.

**The MeshCore app on a phone can drive the mesh too**, over [Bluetooth](/guide/bluetooth/): the same node, its nodes, channels and messages, on the phone, and the administration of a repeater.

**A MeshCore repeater is administered from the keyboard** with [Repeater Admin](/guide/repeater-admin/): its status and neighbours, every setting it takes with its default and presets, a trace to it, and a Console.

**Three things keep running when you leave their App:** IRC stays connected, an [SSH](/guide/ssh/) session stays open, and the [mesh](/guide/mesh/) keeps listening.

Looking for a recipe or a quick answer? There are [how-tos](/howto/) and a [FAQ](/faq/).

Something missing or wrong? Write to the [issue tracker](https://git.twis.la/twisla/roro9stack/issues) or to contact@roro9stack.net.
