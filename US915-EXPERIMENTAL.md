# Experimental US915 branch (unofficial)

This branch is an unofficial, modified copy of **roro9stack** by Clément Martin. The original is at <https://git.twis.la/twisla/roro9stack>. This copy is not affiliated with or endorsed by the roro9stack project. Please don't report problems with this branch to that project.

- **Based on:** upstream `main` = tag `v0.38.0` = `7f418b1e54cbee82e38c4df5dfdf63f9e08dea2b`.
- **Modified on 2026-12-10** by the three commits after that base:
  1. `lora: the Regions the radio is made for, EU868 and US915`: a Region table. EU868 is unchanged. US915 uses MeshCore's published "USA" preset (910.525 MHz, 62.5 kHz, SF7, CR 4/5).
  2. `settings: US915 can be chosen; the radio takes it at the next start`: Settings and the setup wizard offer US915. Its confirmation is stored where EU-only builds never read it, so a rollback or downgrade to one of them doesn't transmit at 869.618 MHz.
  3. `test: build the host tests on case-insensitive filesystems (macOS)`: a separate host-test portability fix.
- **Licence:** GPL-3.0, like the original (see `LICENSE`). The modifications are released under the same licence.
- **Status:** host tests only. Upstream's own suites passed on macOS: 111 suites, 1,267 cases. **The firmware has not been built, and nothing has been tested on a device.** Don't flash it or transmit with it.
- **Regulatory:** whether a narrow, fixed-channel LoRa preset at +22 dBm meets US 47 CFR Part 15 is unresolved. This is not legal advice.
- **Updates:** an image built from this branch keeps upstream's update key, so it will accept the maintainer's signed EU-only releases. Those releases drop US915. The device then fails safe: it doesn't transmit until a Region is confirmed again.

**For contributors:** what was done and why, how to reproduce the tests, the open questions and the hazards are in [docs/us915/README.md](docs/us915/README.md).
