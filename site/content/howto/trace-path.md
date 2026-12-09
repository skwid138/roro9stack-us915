+++
title = "Trace a path"
description = "Send a trace to a repeater and back, and read how well each hop on the way heard it."
weight = 16
[extra]
tag = "Repeater Admin"
+++

A **trace** goes from the device along a list of repeaters and comes back; each repeater adds the SNR it heard it at. It shows which hop of a path is the weak one.

**From the device**, to a repeater you can log in to:

1. Open [Repeater Admin](/guide/repeater-admin/) and log in to the repeater.
2. Choose **Trace**, the last group, and press <kbd>Enter</kbd>. The trace goes out by the route the device knows to the repeater, through the repeater, and back the same way; to a repeater the device hears directly, there and back.
3. The page lists each hop: the start of the repeater's key and the SNR it heard the trace at, then the SNR the device heard it back at. Above 0 dB is comfortable; below about -10 dB a hop is about to fail.

*No answer* means a hop didn't pass it on: try again, or log in again (a login by flood teaches the device a new route).

**From the MeshCore app**, connected over [Bluetooth](/guide/bluetooth/): **Trace path** on a contact, along the path the app shows. **Discover path** finds the way to a node and back, by flood, without changing the route the device keeps.

A trace needs **Mesh: Sending**, and counts against the 10% airtime limit as any packet does.
