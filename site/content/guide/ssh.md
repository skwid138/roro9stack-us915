+++
title = "SSH"
description = "A terminal on another machine: log in to a server with a password or with the device's own key, and run a shell, vim or top on the Cardputer's screen."
weight = 8
[extra]
group = "Network"
tag = "SSH"
screens = ["ssh.png", "ssh-trust.png", "ssh-terminal.png", "ssh-key.png", "ssh-changed.png"]
+++

The SSH App opens a **terminal on another machine**: a server, a Raspberry Pi, a router. What you type goes there, and what its programs print is drawn here: a shell, `less`, `top`, `nano`, `vim`.

It is a client and nothing more: one session at a time, to a shell. No port forwarding, no jump hosts. Files go one at a time with [`scp` from the Shell](#copying-a-file-scp).

## Connecting

The App opens on the hosts it has connected to before, the last one first, then **New connection** and **This device's key**.

1. Choose **New connection** (or press <kbd>n</kbd>) and type **`user@host`**, or `user@host:port` when the port isn't 22. The host is a name or an address.
2. **The first time, it shows the server's fingerprint** and asks whether that is the right server. Compare it with what the server's owner gives you (`ssh-keygen -lf /etc/ssh/ssh_host_ed25519_key.pub` on the server prints it), and choose **Trust it**. It is remembered, and not asked again.
3. **Type the password** when it asks. It is used for this login and kept nowhere: not in the device, not on the card.

A host you logged in to is kept in the list: <kbd>Enter</kbd> connects to it again, <kbd>d</kbd> forgets it, and its fingerprint with it. Up to eight are kept.

From the [Shell](/guide/shell/), `ssh user@host` does the same and opens this App.

## If the server has changed

A server that shows **a different key than the one remembered** gets a warning instead of a question: **THE SERVER'S KEY CHANGED**. Either the server was reinstalled, or something between you and it is answering in its place. The safe answer, **Cancel**, is the one selected. Choose **Replace** only when you know why the key changed.

## Without a password: this device's key

**This device's key** makes a key pair for the device (Ed25519). The private half stays inside the device and is never shown. The public half is one line of text:

- it is shown on that page,
- written to the card as **`/ssh/id_ed25519.pub`**,
- and printed by `ssh status` in the Shell.

Add that line to `~/.ssh/authorized_keys` on a server, and the device logs in there with no password. See [Log in to a server without a password](/howto/ssh-key/).

Making a **new key** replaces the old one: servers that knew the old one ask for a password again.

The key has no passphrase, so **whoever holds the device can log in wherever its key is accepted**. Keys made elsewhere can't be imported.

## In the terminal

Every key goes to the other machine, with these differences:

| Key | Does |
|---|---|
| <kbd>`</kbd> | **Esc** (the key is printed "esc") |
| <kbd>Alt</kbd> + <kbd>`</kbd> | types a backtick |
| <kbd>Fn</kbd> + <kbd>;</kbd> <kbd>.</kbd> <kbd>,</kbd> <kbd>/</kbd> | the arrows |
| <kbd>Fn</kbd> + <kbd>Shift</kbd> + <kbd>;</kbd> <kbd>.</kbd> | Page Up, Page Down |
| <kbd>Ctrl</kbd> + a letter | Ctrl+C, Ctrl+D, Ctrl+Z and the rest |
| <kbd>Alt</kbd> + a key | that key with Alt (Esc first) |
| <kbd>Alt</kbd> + <kbd>;</kbd> <kbd>.</kbd> | scroll back and forward through the last 100 lines |
| <kbd>Ctrl</kbd> + <kbd>+</kbd> <kbd>-</kbd> | larger and smaller text |
| <kbd>Ctrl</kbd> + <kbd>Alt</kbd> + <kbd>q</kbd> | disconnect |
| <kbd>Fn</kbd> + <kbd>`</kbd> | back to the Launcher, **leaving the session running** |

**Leaving doesn't disconnect.** Go to the Launcher or to another App and the session goes on; `SSH` shows in the [Status Bar](/guide/basics/#the-status-bar) for as long as it does. Open the SSH App again and you are back in it. `exit` on the other machine, or <kbd>Ctrl</kbd> + <kbd>Alt</kbd> + <kbd>q</kbd> here, ends it.

### The size of the text

Five sizes, changed with <kbd>Ctrl</kbd> + <kbd>+</kbd> and <kbd>Ctrl</kbd> + <kbd>-</kbd>; the other machine is told the new size at once, and the choice is kept.

| Text | Columns × rows |
|---|---|
| tiny | 60 × 20 |
| small (to start with) | 48 × 15 |
| medium | 40 × 12 |
| normal | 40 × 9 |
| large | 26 × 8 |

A terminal is usually 80 columns wide, and this screen isn't: long lines wrap, and programs that want 80 columns look cramped. `top`, `vim` and `less` adapt.

### What it shows, and what it doesn't

- Sixteen colours, bold as a brighter colour, reverse video.
- Western European letters (é, ñ, ü). Other characters show as `?`, and box-drawing lines as `+`, `-` and `|`.
- No mouse.

## Memory

A session takes about **50 KB** of the device's 100 KB while it is open, and gives it back when it ends. That is too much to share with a secure connection:

- **It doesn't start with less than 71 KB free, or 88 KB while IRC is connected:** a session peaks at about 61 KB, and IRC must still have room for the next message its server sends. Short of that, it says how much is free and what to close: "close IRC first" when IRC is all that is in the way, otherwise what is open and holds the memory, Bluetooth first. `scp` needs more: 99 KB, 116 while IRC is connected, since a copy takes 89.
- **While a session is open, IRC doesn't connect:** it says so in its buffer and tries again later.

See [When a connection says "not enough memory"](/howto/not-enough-memory/).

## Copying a file: scp

From the [Shell](/guide/shell/), `scp` copies **one file** between the SD card and a server, over the same SSH. The file goes over the server's SFTP, as with OpenSSH's own `scp` since 9.0:

```
scp /notes/a.txt user@host:docs/a.txt     the card to the server
scp user@host:/var/log/syslog /logs/      the server to the card, keeping its name
scp -P 2222 /notes/a.txt user@host:       another port (-P first); a path is needed after the colon
scp -f user@host:x.txt /notes/x.txt       replace a file that is on the card already
```

Paths on the card start with a slash. A path on the server is the server's own, and starts in the user's home folder when it has no slash. Only a file: no folders, no `*`.

- **The server has to be one you have already trusted** in this App (the fingerprint question above). `scp` can't ask that question, and refuses a server it doesn't know, or one whose key changed.
- **The server needs SFTP.** OpenSSH has it unless its `Subsystem sftp` line was removed; a server without it gets "this server has no SFTP".
- **A path on the server that is a folder** gets the file under its own name. A file already on the server is replaced.
- **It logs in with the device's key, and asks for the password** if the server doesn't accept the key: the Shell shows the question and what you type is masked (<kbd>Back</kbd> cancels). The password is asked only in the Shell, not from a PC on the USB port or the Debug Console.
- **A download arrives under a temporary name** and takes its real one when it is all there (the card's copy is measured first), so a cut connection never leaves half a file. If the card refuses the new name, the file stays under the temporary one, and `scp` says where. A file already there is not replaced without `-f`.
- It prints how long it took. `cancel` stops it. It needs 99 KB free (116 KB while IRC is connected), more than a session, and **not while a session is open**.

See [Copy a file to or from a server](/howto/scp/).

## From the Shell

```
ssh user@host        connect, in the SSH App
ssh user@host:2222   on another port
ssh status           the session, and this device's public key
ssh stop             end the session
scp ...              copy one file, see above
```

## Keys

What <kbd>Fn</kbd> + <kbd>h</kbd> shows on these screens. These tables are generated from the firmware's own lists, so they are always the current ones.

{{ keys(scopes=["ssh", "ssh-terminal", "ssh-key"]) }}
