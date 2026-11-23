+++
title = "LED"
description = "The LED in the colour and brightness you choose, and a try of a Notification's flash."
weight = 15
[extra]
group = "Local"
tag = "LED"
+++

The LED App lights the device's LED, the small light on its front, **while the App is open**, in the colour and brightness you choose. Leave the App and it goes out. What you chose is remembered for next time.

| Row | Does |
|---|---|
| **Light** | on or off |
| **Colour** | White, Red, Orange, Yellow, Green, Cyan, Blue, Purple, Pink; `custom` once you have changed red, green or blue |
| **Red**, **Green**, **Blue** | each from 0 to 255, in steps of 16 |
| **Brightness** | from 10% to 100% |
| **Try a Notification** | shows a Notification, with its beep and its flash |

<kbd>;</kbd> and <kbd>.</kbd> go from row to row, <kbd>,</kbd> and <kbd>/</kbd> change the value. The square on the right shows the colour.

**The screen is at full brightness while the LED is lit.** On the Cardputer ADV the LED takes its power through the same switch as the screen's backlight, and the screen is dimmed by turning that switch on and off very fast: the LED loses its colour each time. So while the LED is lit, here and for a Notification's flash, the backlight is at 100%, and the screen doesn't go off while the App is open.

A **Notification** flashes the LED for under a second: blue for news, green for a message, orange for a warning, unless **Settings → This device → Sound & LED** is off.

## The keys, as the device lists them

{{ keys(scopes=["led"]) }}
