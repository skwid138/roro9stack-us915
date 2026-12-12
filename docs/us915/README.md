# US915 on roro9stack: an experimental proof of concept

A guide for anyone continuing this work.

**This is not the official roro9stack project.** The official project is <https://git.twis.la/twisla/roro9stack> by Clément Martin, which supports EU868 only. See [US915-EXPERIMENTAL.md](../../US915-EXPERIMENTAL.md) for the notice and licence.

**Status, in four separate states:**

| State | |
|---|---|
| Implemented | yes |
| Automatically validated | yes: upstream's own host tests and targeted mutants |
| Built as firmware | **no** |
| Hardware-validated | **no** |

Don't flash it or transmit with it.

Labels: **[V]** verified against the cited source at `7f418b1`, or measured; **[I]** inference; **[HW]** needs a device; **[?]** unresolved.

## Where things are

- `main`: upstream exactly, at `7f418b1e54cbee82e38c4df5dfdf63f9e08dea2b` (tag `v0.38.0`, 2026-12-10). It stays a fast-forward-only mirror of upstream, with no commits of its own.
- `experimental/us915-v0.38.0`: that base, then:
  - two US915 commits, `lora: …` and `settings: …`;
  - a macOS host-test fix, `test: …`, independent of US915;
  - this documentation.

  The branch is named after its base. Moving to a newer upstream means a new branch, never a force push.
- `tools/us915/mutate_region.py`: the targeted mutation check.
- `docs/us915/results/`: the recorded test and mutation output (2026-12-10).

## Why roro9stack is EU868-only

The findings below are [V] at `7f418b1` unless marked.

- **It is a deliberate, constant-based design, not a hardware limit.** There is one fixed MeshCore EU/UK Narrow preset: 869.618 MHz, 62.5 kHz, SF8, CR 4/8.
- **Settings accept only `EU868`.**
- **The 10% airtime cap and +22 dBm are tied to the EU h1.7 sub-band.**
- **The Cap LoRa-1262's front end covers 862–928 MHz,** so US915 is an unimplemented feature, not a hardware gap.
- **MeshCore keeps running in the background** while an App or Game is in front. It pauses only for the Scanner or a Sweep [V source; not observed on hardware].
- **The node key lives in NVS, and NVS is erased when full or written by a newer format** (`src/platform/startup.cpp:44-49`, `nvs_store.h:17-22`). That erase also deletes the node identity.

## What the proof of concept does

1. **A Region table** (`lib/lora/src/region_plan.*`):
   - EU868 is unchanged.
   - US915 is MeshCore's published "USA" preset: 910.525 MHz, 62.5 kHz, SF7, CR 4/5. Its source is `https://api.meshcore.nz/api/v1/config`, `suggested_radio_settings`, fetched 2026-12-10, cross-checked against MeshCore's `docs/faq.md`.
   - A band check keeps each Region's channel, including half its bandwidth, inside its band (902–928 MHz for US915).
2. **Settings and the setup wizard offer US915.** The Region takes effect at the next start. The airtime cap and transmit power are kept as upstream has them.
3. **The rollback and downgrade fail-safe.** This was found while building the PoC, and it matters for any second-Region design.
   - **The hazard:** an EU-only build reads a stored `US915` as `EU868` with `region_ok` still true, and would transmit at 869.618 MHz in the US.
   - **The fix:** the PoC stores US915's confirmation in a new `region_conf` key, which EU-only builds never read, and sets `region_ok` only for EU868. It also orders its writes so that the store is safe after any single write.
   - **The evidence:** a host model of v0.38.0's rule, and a replay of every write prefix [V host; HW untested].
4. **Not covered:**
   - the LoRa Scanner's Meshtastic presets and its Sweep stay EU868's (receive only);
   - no US timezones are offered;
   - a Region chosen at run time takes effect only at the next start.

## Verification so far, and its limits

Upstream's own Unity suites (`pio test -e native`) ran on macOS 26.7.3 (arm64) with Apple clang 21.0.0 and PlatformIO 6.2.0, on 2026-12-10:

| Tree | Suites | Cases |
|---|---|---|
| upstream `7f418b1` | 82 passed, 28 errored (macOS only: `sha256.h` and `SHA256.h` collide on a case-insensitive filesystem) | 826 |
| upstream + macOS fix | 110 passed | 1,247 |
| this branch's code (tree `08c4570f`) | **111 passed** | **1,267 of 1,267** |

- **The new tests:**
  - 20 new cases: a new `test_region_plan` suite (12) and 8 in existing suites;
  - one existing assertion was inverted, because US915 used to be refused.
- **Mutation:** 25 targeted mutants of the Region logic (`tools/us915/mutate_region.py`), all killed. One earlier survivor led to a new test. The output is in `results/mutation.json`.
- **Limits:**
  - The `src/` changes have **never been compiled**: `main.cpp` (selects the Region at start-up), `console_commands.cpp` and `companion_service.cpp`. They need ESP-IDF headers and have no host tests upstream.
  - Upstream's CI runs Linux gcc containers, which this branch hasn't been tested in.
  - The "older firmware" in the fail-safe tests is a model of v0.38.0's rule (`lib/services/src/settings.cpp:96-110,136-141`). It is not the old firmware running.
  - No independent review has been done.

## Reproduce the tests

You need `git`, `uv`, a C++23 compiler and libsodium. On macOS, the paths below assume Homebrew on Apple silicon. Nothing here touches a device.

```sh
git clone --branch experimental/us915-v0.38.0 https://github.com/skwid138/roro9stack-us915.git roro9stack-us915
cd roro9stack-us915
git log --format='%h %T %s' 7f418b1e54cbee82e38c4df5dfdf63f9e08dea2b..HEAD
uv venv --python 3.12 .venv-pio
uv pip install --python .venv-pio/bin/python platformio==6.2.0
PLATFORMIO_BUILD_FLAGS="-I/opt/homebrew/include -L/opt/homebrew/lib" .venv-pio/bin/pio test -e native
```

- **Expect:** the commit `test: build the host tests on case-insensitive filesystems (macOS)` with the tree `08c4570f7e0af838a9e70af685148c7c842916e5` (the code before this documentation), and 111 suites passing.
- **On Linux:** drop `PLATFORMIO_BUILD_FLAGS`. The macOS fix is harmless there.
- **The mutation check** needs a clean, disposable checkout, because it restores files with `git checkout -- .`:

  ```sh
  python3 -I tools/us915/mutate_region.py --tree "$PWD" --pio "$PWD/.venv-pio/bin/pio" > /tmp/mutation.json
  ```

  Exit 0 means every mutant was killed.

## Building firmware (not done)

- **How:** upstream builds with `idf/build.sh` in the `espressif/idf:v6.1.1` Docker image, about 13 GB.
- **A side effect:** upstream's `scripts/_docker.sh` creates `~/.config/roro9stack/debug-token` on the host the first time it runs (`scripts/_docker.sh:17-21` at `7f418b1`). Use an isolated `HOME`.
- **Upstream builds aren't reproducible by design.**

## Hazards before anyone flashes this

- **Regulatory [?]:** whether a narrow, fixed-channel LoRa preset at +22 dBm meets US 47 CFR Part 15 is unresolved. Answer it before any transmission. This is not legal advice.
- **Updates [I]:** an image built from this branch keeps upstream's update key. It therefore accepts the maintainer's signed EU-only releases, which drop US915. The fail-safe above then stops transmission until a Region is confirmed again.
- **Persistent state:**
  - The Region confirmation is stored in NVS.
  - Moving between this branch and upstream builds is the scenario the fail-safe exists for, but it is untested on hardware [HW].
  - Because NVS can be erased (above), **back up the node identity before flashing** any build. Never copy one device's identity onto another device.
- **Launcher:** roro9stack is not a safe Launcher guest, because its signed OTA writes the next app slot. Flash it standalone.
- **Never validated on hardware:**
  - every behaviour of the PoC, especially the downgrade fail-safe;
  - the TCXO at 1.8 V;
  - the frequency error at 910.525 MHz;
  - receiving and transmitting with US MeshCore nodes.

## Open questions

The [issues](https://github.com/skwid138/roro9stack-us915/issues) track these:
- reproducible build and toolchain setup;
- review of the US915 configuration (preset, band edges, power, airtime);
- the persistent-state and rollback hazards;
- remaining test coverage (the `src/` integration, Linux CI);
- a hardware validation plan, approved separately;
- whether and how to contribute upstream. Upstream is on Gitea at git.twis.la, so contact the maintainer first.

## Provenance

- **The research:** done 2026-12-10 for the owner's Cardputer lab (cardputer-lab issue #74), as a software-only proof of concept. It is parked there.
- **The commits:** recorded as patch files. Applied to `7f418b1` with `git am`, they reproduce the trees `b5900031…` (US915) and `08c4570f…` (US915 + macOS) exactly. This was rechecked on 2026-12-11 before publication.
- **Upstream:** `main` was still `7f418b1` on 2026-12-11.
