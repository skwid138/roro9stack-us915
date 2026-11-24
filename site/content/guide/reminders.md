+++
title = "Reminders"
description = "A name, a time and a repeat: a Notification when it comes, whatever the device is doing."
weight = 13
[extra]
group = "Local"
tag = "Reminders"
screens = ["reminders.png", "reminder.png"]
+++

**Reminders** raises a [Notification](/guide/notifications/) at the time you set: a Toast, a beep and the LED if **Sound & LED** is on, and the screen lights up if it was off. The Notification stays in the Notifications (<kbd>Fn</kbd> + <kbd>n</kbd>), where <kbd>Enter</kbd> opens Reminders. Meanwhile the App's icon has its dot.

## The list

Upcoming reminders first, the soonest at the top, each with when it comes: `in 25 min`, `in 3 h`, `Thu 14:30`, `15 Dec 09:00`. Then the past ones, muted. The description of the one chosen is shown under the list.

<kbd>n</kbd> makes a new one, <kbd>Enter</kbd> changes one, <kbd>d</kbd> deletes one, and <kbd>c</kbd> clears the past ones, after asking.

## A reminder

- **Name**, and a **description** if you like.
- **When**: <kbd>,</kbd> and <kbd>/</kbd> move between the day, the month, the year, the hour and the minute, and <kbd>;</kbd> and <kbd>.</kbd> change it. The minutes go by five, or one at a time with <kbd>Aa</kbd>. A new reminder starts at the next full hour.
- **Repeat**: once, daily or weekly. A repeating reminder keeps its hour when the clocks change.

<kbd>Tab</kbd> goes from field to field, <kbd>Enter</kbd> keeps the reminder, and <kbd>`</kbd> leaves it as it was.

## The clock and the card

A reminder needs the clock, which Wi-Fi, a GNSS fix or the MeshCore app sets. **Until it is set nothing fires**, and the list says so. Reminders that came due meanwhile (the clock wasn't set, or the device was off) fire as soon as it is, marked **Missed**, with the time they were due. A daily one missed for days fires once.

Reminders are kept on the SD card, in `/reminders/reminders.md`, a reminder a line, which you can read on a computer:

```
- 2026-11-25 14:30 once | Dentist | Bring the insurance card
- 2026-11-26 08:00 daily | Pills |
x 2026-11-20 08:00 once | Call the bank |
```

`x`: done. The times are local: if you change the time zone, they stay at their hour. Up to 100.

A line it can't read (a typo made on the computer, say) isn't lost: it is kept as it is, at the end of the file under a `# Not read:` line, and read as soon as it is put right. The console says how many there were.

## The keys, as the device lists them

{{ keys(scopes=["reminders", "reminder-form"]) }}
