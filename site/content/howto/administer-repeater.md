+++
title = "Administer your repeater"
description = "Log in to your MeshCore repeater from the device, see how it is doing, and change a setting safely, without a cable or a phone."
weight = 15
[extra]
tag = "Repeater Admin"
+++

You need a **MeshCore repeater** whose **admin password** you know (repeater-v1.19.0 or close to it), heard by the device, and the device on **Mesh: Sending** with the **real time** (Wi-Fi, a GNSS fix, or the MeshCore app connected).

1. **Hear it.** The repeater shows in the [Mesh App](/guide/mesh/)'s nodes once its advert is heard, marked `repeater`. A quiet repeater advertises every few hours: if it has a button, a press sends one.
2. **Open Repeater Admin** (Launcher → Radio), or press <kbd>r</kbd> on the repeater's node page in the Mesh App.
3. **Log in.** <kbd>Enter</kbd> on the repeater, type its admin password, <kbd>Enter</kbd>. *Logging in…*, then **Logged in as admin**, and the groups. The password is kept: next time <kbd>Enter</kbd> is enough. *No answer* means a wrong password, or the repeater out of range: a repeater says nothing to a wrong password.
4. **See how it is doing.** Open **Status**, then its first row: battery, uptime, packets, airtime, noise floor. **Neighbours** lists the repeaters it hears.
5. **Change a setting.** Say the advert hop limit: **Forwarding → Advert hops**, <kbd>Enter</kbd>. Choose **Default**, a preset, or **Other...** and type a number from 0 to 64; a number out of range is refused on the device, and nothing is sent. The reply shows at the foot of the screen, and the row the new value.
6. **Before you change it, read about it:** <kbd>i</kbd> on any row says what it does, its range and default, and whether it applies at once or after a restart.

**Careful with the radio, the power and `Repeat`.** Repeater Admin asks before each of these, and says what happens: a repeater on other radio settings than the device's, or too quiet, is out of your reach until someone goes to it with a cable.

**Changing the admin password:** **Name and passwords → Admin password**, **Other...**, type it. It asks first; once the repeater answers, the device keeps the new one for the next login, and the history shows `****`.

Everything you send and every reply is in the repeater's conversation in the Mesh App, and on the card. See [Repeater Admin](/guide/repeater-admin/) for every group.
