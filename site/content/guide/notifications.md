+++
title = "Notifications"
description = "Every Notification of this session, newest first, with when it came: for the Toast you missed."
weight = 17
[extra]
group = "System"
tag = "Notifications"
screens = ["notifications.png", "launcher-system.png"]
+++

A **Notification** shows for three seconds as a Toast, over whatever App is open: an IRC mention, a mesh message, an update that is out, a card nearly full. The **Notifications** App keeps them, so one you missed is still there.

**<kbd>Fn</kbd> + <kbd>n</kbd> opens it from any screen**, while typing too, and with the screen off, which it lights. <kbd>Fn</kbd> + <kbd>n</kbd> again, or Back, returns to the screen you were on. It is also in the **System** folder.

## The list

The newest is at the top. Each shows its text, in the colour of its Toast (a warning in the warning colour, a message in the message colour), and on the right **when it came**: the time (`14:32`), with the date on another day (`11-23 23:05`). Before the clock is set (no Wi-Fi, GNSS fix or phone yet), it says how long ago (`12 min ago`); once the clock is set, those show their time too.

- **Enter** opens the App it came from: an IRC mention opens IRC, a mesh message the Mesh App, a reminder Reminders, an update or the VPN Settings, a card warning Storage.
- **Del** removes one; **c** clears them all, after a question.

It keeps the last 50, in memory: a restart empties it.

## Not seen yet

The status bar counts the Notifications that came since you last opened the list: **`N3`**, in the message colour. The Notifications icon has its dot meanwhile. Opening the list clears both. Opening the list doesn't mark anything as read in IRC or the Mesh App: those keep their own counts.

## The keys, as the device lists them

{{ keys(scopes=["notifications"]) }}
