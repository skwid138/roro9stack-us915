# Code review, 2026-11-24: findings and the plan to fix them

The whole codebase as of v0.34.0 (`main` at `369149f`): `src`, `lib`, `test`, `scripts` and `site/tools`, about 81,000 lines. Vendored code is left out: `idf/third_party`, `idf/managed_components` and `lib/meshcore_upstream`.

The review ran on two separate axes, by two reviewers that didn't see each other's work:
- **Standards:** does the code follow the repo's documented rules? The rules are the ADRs, the glossary's `_Avoid_` terms in `CONTEXT.md` and the README's conventions, plus a baseline of code smells, which are always judgement calls.
- **Spec:** does it do what was asked? The asks are the milestone plans and their decisions, the glossary's relationships, and the guide.

At this size both read selectively, so this is a list of the findings with the most signal, not every one. The four most serious (S1, P6, P7, P8) were checked again in the code before this was written. Every finding has an id that the plan below refers to.

## Findings

### Standards

#### Breaches of a documented rule

| Id | Finding | Rule | Where |
|---|---|---|---|
| S1 | The console's `cat` opens and reads the card on the main loop | ADR 0004: card access stays on the storage task; the comment on the same `switch` says so | `src/main.cpp:1413-1423` |
| S2 | A screen names a key: "aim at the sun and press s" | U1 (Q199) and the glossary's Help panel: no screen names keys, Fn+h does | `src/apps/gnss_app.cpp:501` |
| S3 | The hidden widget demo names keys, twice | Same as S2. Low stakes: the demo isn't in the Launcher | `src/apps/demo_app.cpp:16`, `:110` |

#### Judgement calls

| Id | Smell | Finding | Where |
|---|---|---|---|
| S4 | Duplicated Code | `NoteEditor`'s `readWhole()` is a copy of `card::readText()` | `src/apps/note_editor.cpp:118`, `src/platform/card_text.h:10` |
| S5 | Duplicated Code | "Make the folder if it's missing" (`if (!card::exists(x)) card::mkdir(x)`) is written out six times. Gemini's `makeParents()` redoes what `card::open(path, mode, true)` already does | `main.cpp:878`, `reminder_service.cpp:43`, `gnss_app.cpp:211`, `ssh_app.cpp:118`, `todo_app.cpp:110`, `gemini_service.cpp:46` |
| S6 | Duplicated Code | Two copies of the loop that finds a Node's name from its key | `src/services/mesh_service.cpp:595`, `:679` |
| S7 | Primitive Obsession | MeshCore public keys are bare `uint8_t[32]` (about 70 declarations), compared with `memcmp(..., 32)` | `mesh_service.cpp:546`, `:552`, `:595`, `:679`, and the headers in `lib/mesh`, `lib/companion` |
| S8 | Repeated Switches | The Games App switches on which game is running in five places | `src/apps/games_app.cpp:98-110`, `189`, `314-359`, `400`, `748` |
| S9 | Divergent Change | `main.cpp` is 2,127 lines and changes for many unrelated reasons: about 50 file-level globals, 95 console command cases, the upload state machine, the file-command queue, and the PIN and update dialogs | `src/main.cpp` |
| S10 | Two sources of truth | Memory figures outside `memory_room.h`. `memory::cost::kGemini` is never used; Gemini's floors come from its own numbers. `HttpsGet` has bare 80 KB and 64 KB beside a constant built from `memory_room` | `lib/core/src/memory_room.h:23`, `lib/gemini/src/fetch_rules.h:21-22`, `src/platform/https_get.h:23`, `:32` |
| S11 | Middle Man | `DebugConsole::onStorage` only forwards to `StorageService::runAndWait` | `src/services/debug_console.cpp:273` |

#### The glossary

| Id | Finding | Where |
|---|---|---|
| S12 | The Mesh App says "room" (a MeshCore room server), but "room" is on the avoid lists for Channel and Buffer, and room servers have no entry of their own | `src/apps/mesh_app.cpp:96`, `:299`, `:300`; `CONTEXT.md` |
| S13 | Identifiers say "peer" for a Node (about 80 uses), against Node's `_Avoid_: peer` | `lib/mesh/src/conversations.h:17`, `:31`, `mesh_log.h:90`, `src/apps/mesh_app.*`, `src/services/mesh_service.*` |
| S14 | The glossary contradicts itself: Text Entry says to avoid "edit mode", which the Note and ToDo list entries now define | `CONTEXT.md:168-170` |

### Spec

These were checked and hold:
- **Airtime cap:** the 10% limit is fixed at build time and enforced over a rolling hour.
- **Transmit gate:** sending needs the region confirmed, Mesh on Sending, and the clock set for the Mesh Service.
- **Updates:** the signature is checked before a slot is touched, and probation and rollback are in place.
- **Card rules:** Logs stop at 90%, the 80% warning comes once, and Clean-up never offers Notes.
- **Recent features:** the Player's 10-minute pause stop, the screen-off pocket keys, and ToDo's toggle and its clear question.

#### Missing or partial

| Id | Finding | Spec | Where |
|---|---|---|---|
| P1 | `/todo` and `/reminders` aren't protected: Storage can rename or delete them, though ToDo and the Reminder Service write there | `CONTEXT.md`, Storage App: "The top-level folders the firmware uses are read-only." | `lib/files/src/file_names.cpp:7-8` |
| P2 | With no card, Reminders don't fire; once the card is back they fire as missed. This was agreed (Q9: "without a card … nothing fires"), but the glossary doesn't say it | `CONTEXT.md`, Reminder Service: "fires Reminders, whatever App is in front and with the screen off" | `src/services/reminder_service.cpp:62` |

#### Built without a written plan

| Id | Finding | Where |
|---|---|---|
| P3 | Player, Volume, Notifications, Gemtext, ToDo and Reminders have no milestone plan with numbered decisions. Their spec is the glossary, the guide, the commit messages and the questions asked in the session | `docs/milestones/` |
| P4 | H1 still lists "the Audio App (#14)" as not started, though the Player shipped in v0.32.0 | `docs/milestones/H1.md:3` |
| P5 | The Bluetooth PIN never starts with 0. M6 Q322 asks for "a random 6-digit PIN". Harmless, but a tenth of PINs can never come up | `src/platform/ble_link.cpp:88` |

#### Implemented, but wrong

| Id | Finding | Spec | Where |
|---|---|---|---|
| P6 | The console's `lora tx` checks that Mesh is Sending but not that the clock is set, then transmits directly. A raw packet can go out with no valid clock | M5 Q308: "No transmitting without a valid clock" | `src/main.cpp:1533-1539` |
| P7 | A reminder added while the book is still loading (just after start, or after a card goes back in) is replaced when the load lands. The next save drops it from the file too | `CONTEXT.md`: Reminders are "Kept on the card" | `src/apps/reminders_app.cpp:105-108`, `src/services/reminder_service.cpp:57` |
| P8 | A line of `reminders.md` the parser can't read is left out, and the next save rewrites the file without it. A hand-edited line disappears without a word | `CONTEXT.md`, the guide: the file is meant to be read and written on a computer too | `lib/reminders/src/reminder_book.cpp:86-88` |

### The compiler: warnings and the C++ standard

**How it was measured:**
- **Firmware:** our two components (`main`, `roro_lib`) rebuilt from nothing, with ESP-IDF's flags: `-Wall -Wextra`, but without unused parameters and sign comparison. Compiler: GCC 15.2.
- **Host:** the whole host suite built with `-Wall -Wextra` added, which `platformio.ini` doesn't set. Compiler: GCC 14.2.

| Build | Our code | Vendored code |
|---|---|---|
| Firmware | **41** | 17 in upstream MeshCore (`-Wreorder`, an unused variable), 1 from libssh at link time ("kill is not implemented") |
| Host tests, `-Wall -Wextra` | **8** | 118 in upstream MeshCore (100 unused parameters, 11 `-Wreorder`) |

Our warnings, by kind:

| Id | Kind | What | Where |
|---|---|---|---|
| W1 | `-Wformat` (10) | `%u` given a `uint32_t`, which is `long unsigned` on the Xtensa: wrong on a target where they differ | `src/main.cpp` (6), `src/apps/settings_app.cpp` (2), `src/platform/system_info.cpp` (2) |
| W2 | `-Wformat-truncation` (9) | `snprintf` into a buffer the compiler can't prove is big enough (dates with `%02d`, a file name with `.pcap`, a `%.3f`) | `lib/files/src/file_list.cpp:120`, `lib/gnss/src/track.cpp:44`, `lib/lora/src/loratap.cpp:26`, `lib/mesh/src/mesh_view.cpp`, `lib/services/src/clock_model.cpp`, `src/apps/lora_scanner_app.cpp`, `src/apps/note_editor.cpp`, `src/main.cpp`, `src/services/mesh_service.cpp` |
| W3 | `-Wdeprecated-declarations` (18) | libssh 0.12 deprecates its SCP API (`ssh_scp_new`, `_init`, `_read`, `_write`, `_close`, and so on) and `ssh_pki_generate` | `src/services/scp_service.cpp` (17), `src/services/ssh_service.cpp` (1) |
| W4 | `-Wunused-result` | `sodium_init()`'s result ignored: a libsodium that failed to start would sign with it all the same | `src/platform/sodium_random.cpp:21` |
| W5 | `-Wswitch` | `FileViewer::draw`'s switch has no `Image` case (it returns before, so harmless, but the next mode added would go unnoticed) | `src/apps/file_viewer.cpp:482` |
| W6 | `-Woverloaded-virtual` | `LoraCaptureService::start(uint32_t)` hides `Service::start()` | `src/services/lora_capture_service.h:25`, `lib/core/src/service.h:14` |
| W7 | `-Wclass-memaccess` (host) | `memset` over a `ContactInfo`, which has a constructor | `lib/mesh/src/mesh_node.cpp:400`, `test/test_mesh_messages/test_mesh_messages.cpp:296` |
| W8 | `-Wsign-compare` (host) | `int` against `size_t` in a test | `test/test_irc_session/test_irc_session.cpp:479` |
| W9 | Flags | Nothing keeps the count at zero: no `-Werror`, the host build has no warning flags, and the firmware build has unused parameters and sign comparison off | `idf/CMakeLists.txt:93`, `platformio.ini:19-23` |

**The standard.** C++20 (`-std=gnu++2a`) in both builds: `idf/CMakeLists.txt:93` for our code and the libraries built from source, and `platformio.ini:20` for the host tests.
- The firmware's command line has ESP-IDF 6.1.1's own `-std=gnu++26` first, overridden by ours.
- The comment beside it still says "where ESP-IDF 5.5 takes gnu++2b".
- **C++23 is a drop-in change. Tried on 2026-11-24:**
  - the firmware built with `-std=gnu++23` with no errors and exactly the same warnings;
  - the host suite built with `-std=gnu++23 -Wall -Wextra` and all 1036 tests passed, with the same 8 warnings.
- **C++26 isn't, yet:** GCC 15 has much of it, but the host's GCC 14 less, and the two builds have to accept the same code.

| Id | Finding | Where |
|---|---|---|
| C1 | C++20, where both compilers support C++23 in full; the comment is out of date | `idf/CMakeLists.txt:91-93`, `platformio.ini:20` |

## The plan

Five pull requests and four refactors, in order of risk: what is wrong first, then the compiler, the documents, the small tidy-ups, and the larger refactors. Each PR is host-tested, built, flashed and checked on the device before it's opened, as usual. A user-visible change also updates the guide.

### PR 1: Correctness (S1, P1, P5, P6, P7, P8)

Small and contained. Each gets a host test where the logic is in `lib`.

1. **P7, a reminder lost while loading.** The Reminder Service refuses changes until its book is loaded:
   - `add`, `update`, `remove` and `clearDone` return "not yet", and the App says "Reading the reminders…" and keeps the form open.
   - A load that lands after a change is merged, never a replacement: changes made since the load started are applied again on top.
   - The simplest form: while `load_` is pending, changes go to a short queue that is replayed after the book is read.
   - Test: a host test of the merge in `lib/reminders`, a load arriving after an add.
2. **P8, lines lost from the file.** `ReminderBook` keeps the lines it can't read, as they are, and writes them back at the end of the file under a `# Not read:` comment. The console reports them, as it does now.
   - Test: a file with a bad line, read, saved, read again: the line is still there.
3. **P6, `lora tx` without a clock.** The console's `lora tx` refuses when the clock isn't set, with the Mesh App's words. Better still, the clock check moves from `MeshService::send` into `RadioService::transmit`, the one way out, so nothing at all can transmit without it.
   - The Radio Service doesn't know the clock. It gets a `std::function<bool()> clockKnown` from `main`, as other services get theirs.
   - Test: `TxResult::NoClock`, from a host test if the gate's rule is in `lib/lora`, as the airtime cap is.
4. **P1, unprotected folders.** Add `/todo` and `/reminders` to `kFirmwareFolders`.
   - Test: `test_file_names` gets a case for each.
5. **S1, `cat` on the main loop.** Read the file inside `storageService->runAndWait`, as `ls` and `du` do, and print after.
6. **P5, the PIN never starting with 0.** Use `esp_random() % 1000000`, shown and passed as six digits (`%06u`). First check that the phone's pairing prompt takes a leading zero; it does for BLE passkeys, which are a number from 0 to 999999.

### PR 2: The compiler: C++23 and no warnings (W1–W9, C1)

1. **W1, `%u` for `uint32_t`.** `PRIu32` from `<cinttypes>`, or a cast to `unsigned` where the value is small. The project's other `printf`s already cast.
2. **W2, possible truncation.** Each buffer sized for the worst its format can write (a year has 11 digits as far as GCC knows), or the value clamped first. Where a cut is intended, `snprintf`'s result is checked, which tells GCC so.
3. **W3, the deprecated SCP calls: the copy moves to SFTP** (decided 2026-11-24). libssh 0.12 deprecates its SCP API in favour of SFTP, and OpenSSH's own `scp` has used SFTP since 9.0.
   - The Shell's `scp` command keeps its name and syntax (`scp <from> <to>`, one file, either way). Underneath, the SCP Service opens the server's `sftp` subsystem: `sftp_new`, `sftp_init`, `sftp_open`, then `sftp_read` or `sftp_write` in pieces, and `sftp_close`. Progress and cancel work as now.
   - **Memory, measured again:** SFTP has its own buffers, so the SCP figures in `memory_room` (88 KB, 105 with IRC; 78 for a download) are measured on the device and changed to what SFTP takes. 4 KB packets are kept, as #171 made them for SCP.
   - **Servers:** one without the `sftp` subsystem (rare; OpenSSH has it by default) gets a plain refusal: "this server has no SFTP".
   - **The words:** the guide's "Copying a file: scp" says it goes over SFTP. The glossary's SCP entry, if there is one, follows. The Service may be renamed (`FileCopyService`) or keep its name, with a comment on why.
   - `ssh_pki_generate` becomes `ssh_pki_generate_key`, libssh 0.12's replacement.
   - **Check:** copies both ways on the device, to the test SSH server (a temporary container), with a 200 KB file each way and a cancel. Then the device's key still logs in.
4. **W4, `sodium_init()`'s result.** Checked. A failure (-1) is a start-up error: crash report, Safe Mode. A second call returns 1, which is fine.
5. **W5, the switch without `Image`.** An `Image` case that does nothing, with a comment.
6. **W6, the hidden `start()`.** `LoraCaptureService::start(uint32_t)` becomes `begin(uint32_t)`.
7. **W7, `memset` over `ContactInfo`.** `= ContactInfo{}` or value-initialisation, in `mesh_node.cpp` and the test.
8. **W8, the test's comparison.** Cast in the test.
9. **C1, the standard.** `-std=gnu++23` in `idf/CMakeLists.txt` and `platformio.ini`, and the comment says why not 26: the host's GCC 14.
10. **W9, keeping it at zero:**
    - The host build gets `-Wall -Wextra`.
    - Both builds get `-Werror` for our code only.
    - Upstream MeshCore is included as a system library (`-isystem`), so its warnings stop showing but its code isn't changed.
    - The firmware also gets `-Wsign-compare` back for our code, after the few it turns up are fixed.

    This step comes last, once the count is zero, and CI then refuses a new warning.

### PR 3: The documents (P2, P3, P4, S12, S13 in the glossary, S14)

No firmware change, except S12's word choices if the glossary settles them. (PR 4's S13 rename follows the glossary settled here.)

1. **P3, no written plan.** A milestone plan, `docs/milestones/L1.md` ("Local Apps and sound"), with the decisions as numbered Qs, as the other milestones have. Each area gets its rounds of questions and the answers given:
   - Volume (Q1–Q6);
   - the Player (Q7–Q22);
   - the Notifications (9 Qs);
   - Gemtext (9 Qs, plus the heading levels);
   - ToDo and Reminders (13 Qs).

   Their status is released: v0.31.0 to v0.34.0.
2. **P4, H1 out of date.** H1 marks the Audio App as done by the Player (v0.32.0), with a link to L1, and notes that recording is parked until the microphone works.
3. **P2, Reminders with no card.** The Reminder Service entry says nothing fires without the card, and what came due fires as missed when it's back.
4. **S14, the contradiction.** Text Entry's avoid list becomes "insert mode, typing mode". "Edit mode" now belongs to Notes and ToDo.
5. **S12, "room".** A glossary entry, **Room**: a MeshCore room server, a Node that keeps messages for those who log in. Channel's and Buffer's avoid lines keep "room" for their own meanings. The Mesh App's words stay as they are.
6. **S13, "peer".** The glossary decides it. Node's `_Avoid_: peer` stands, and S13's identifiers are renamed in PR 4.

### PR 4: Small tidy-ups (S2, S3, S4, S5, S6, S11, S13)

Behaviour doesn't change, except the reworded screens.

1. **S2, the compass names a key.** Its line becomes a state: "North is not known: walk, or aim at the sun". U1 already reworded such hints, and Fn+h has `s`.
2. **S3, the demo names keys.** The demo's text names no keys. It is hidden, but it is the model other Apps are written from.
3. **S4, two copies of `readWhole`.** `NoteEditor` uses `card::readText`, and `readWhole` goes.
4. **S5, six copies of "make the folder".** A `card::ensureFolder(path)` (in `card_text.h`, or `card.h`) replaces the six. Gemini's `makeParents` goes, and its caller opens with `createFolders` set.
5. **S6, two copies of the Node-name loop.** One `MeshService::nameOf(key)` serves both.
6. **S11, the pass-through.** `DebugConsole` calls `storage_.runAndWait` itself, and `onStorage` goes. If it was meant as a seam for tests, check the debug tests first; if one uses it, keep it and say so in a comment.
7. **S13, "peer".** Rename `peer`, `peer_`, `peerKey` and the like to `node`, `nodeKey` and the like, about 80 places in `lib/mesh`, `mesh_app` and `mesh_service`. The rename is mechanical, and the mesh host tests cover it.

### PR 5 and after: The larger refactors (S7, S8, S9, S10)

Each is its own PR, because each touches a lot of code. None changes behaviour, and each has to come out of review the same as it went in: host tests, a build, and the device checked on the features it touches.

1. **S10, memory figures in two places.** `memory_room.h` becomes the one place for them.
   - Gemini's floors (`fetch_rules.h`) are built from `memory::cost::kGemini` and `memory::kMargin`, or `kGemini` is deleted if it is wrong; its comment gives three figures.
   - `HttpsGet::kNeedFree` and `kNeedFreeToCarryOn` get `memory::cost` entries.
   - The values stay as measured. A test checks that the old numbers come out of the new expressions.
2. **S7, keys as bare bytes.** A `meshcore::PublicKey`: 32 bytes with `==`, a hash prefix, a hex form and a `fromBytes`. It replaces the `uint8_t[32]` parameters and the `memcmp`s in `lib/mesh`, `lib/companion` and `mesh_service`.
   - The wire formats and the files on the card don't change: the type is the same 32 bytes.
   - The biggest of the four, so it is done in steps: the type, then each library, then the Service.
3. **S8, the game switches.** A `Game` interface with `start`, `tick`, `onKey`, `draw`, `best` and `help`. Each of the six games' state machines in `lib/games` gets an adapter, and the Games App holds one at a time. The five switches become calls.
4. **S9, `main.cpp`.** Split by what changes together, without changing what happens or in what order:
   - `src/console_commands.cpp`: the 95 `case Cmd::` handlers, with what they need passed in a struct of the services;
   - `src/uploads.cpp`: the upload state machine;
   - `src/file_queue.cpp`: the queue of file commands;
   - `src/system_dialogs.cpp`: the PIN and automatic-update questions.

   `main.cpp` keeps start-up and the loop. The globals become members of a `Device` struct in `main.cpp`, handed to each part.

### Decisions

Decided, 2026-11-24:
- **C++23 is the project's standard,** in both builds. C++26 waits for the host image's GCC 15.
- **The file copy moves to SFTP** (W3). The `scp` command stays as it is.
- **Warnings are errors** for our code in both builds, once the count is zero (W9).

Still to confirm, and assumed by the plan:
- **The four large refactors (PR 5 and after).** The plan does all of them, as asked. Each is a judgement call, not a defect, and each could be left for later without risk. PR 5 to 8 are larger than PR 1 to 4 together.
- **P6:** the clock check moves into the Radio Service (every packet), not only into `lora tx`.
- **P8:** unreadable lines are kept at the end of the file, not refused at load.

## Status

Every finding is fixed, all merged on 2026-11-24 and 25. Each PR was host-tested and built, and the combined change was checked on the device.

| PR | Fixed |
|---|---|
| #191 | P2, P3 (`docs/milestones/L1.md`), P4, S12, S14, and the glossary side of S13 |
| #192 | S10 |
| #193 | P7, P8 |
| #194 | P1, P5, P6, S1 |
| #195 | S2, S3, S4, S5, S11 |
| #196 | C1 (C++23), W1, W2, W4, W5, W6, W8 |
| #197 | S8 |
| #198 | S6, S7, S13, and W2 and W7 in the mesh files |
| #199 | W3: the copy over SFTP |
| #200 | S9, and the last of S13 (`Thread::node`) |
| #201 | W9: warnings are errors in our code, in both builds |

**Found while checking:**
- **Three more screens named keys:** the GNSS Places line and the Mesh App's two list headers. They were fixed with S2 in #195 and #198.
- **SFTP takes more memory than SCP:** 89 KB at its peak, against 78. A copy now needs 99 KB free, or 116 KB while IRC is connected, and the guide says so (#199).

**Not checked on the device, with the reason:**
- **The clock gate (P6):** Mesh was on Sending, so a test packet could have gone out on the public mesh. It is host-tested.
- **The protected folders (P1):** testing them meant trying to delete a real folder on the card. They are host-tested.
- **The Bluetooth PIN (P5)** and **the phone companion app (S7):** neither was tried on the device.
- **The PIN and automatic-update dialogs (S9):** not tried on the device after the split.
