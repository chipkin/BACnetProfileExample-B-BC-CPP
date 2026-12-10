# AGENTS.md

Guidance for AI coding agents working in this repository. See
<https://agents.md/> for the format. Human contributors should read
[README.md](README.md) first, then [TUTORIAL.md](TUTORIAL.md).

## What this project is

A **tutorial** C++ example that implements the BACnet **B-BC (Building
Controller)** profile with the standard CAS BACnet Stack. It is the series'
largest single example - combining commandable outputs,
DeviceCommunicationControl, intrinsic alarming, a writable event-recipient
list, time synchronisation, ReinitializeDevice, Backup and Restore, external-
write scheduling (SCHED-E-B), and trending (Trend Log, Trend Log Multiple,
ReadRange). What B-BC requires but the stack cannot yet do, or a defect the
stack has, is documented in [TODO.md](TODO.md) and [TUTORIAL.md](TUTORIAL.md)
- keep both honest and current. The top priority is that the code reads like
a tutorial a customer can learn from and copy-paste. Favour clarity over
cleverness.

Where the code came from (for keeping the series in step - not for the code or
the README): the commandable outputs follow B-SA-CPP, DeviceCommunicationControl
B-ASC-CPP, the alarming, scheduling, time synchronisation and ReinitializeDevice
B-AAC-CPP, and the external-write scheduling B-LS-CPP. Reading another device
(section 9) uses the same own-socket pattern as B-OD-CPP. Trending and Backup and
Restore were written here first.

## Layout

This repository is self-contained:

- `main.cpp` - the example device.
- `common/` - the shared helper (vendored).
- `README.md` - what this example is. Keep it short and about THIS example
  only.
- `TUTORIAL.md` - how to extend and review the example, including every
  known silent-failure trap and this example's filed stack gaps. Long-form
  material that would bloat the README belongs here.
- `docs/PICS.md` - the Protocol Implementation Conformance Statement. Its
  objects-and-properties section is GENERATED from `docs/objects.json`; do
  not hand-edit between the `OBJECTS-PROPERTIES` markers.
- `docs/objects.json` - the input to that generator. Update it in the same
  change as any `main.cpp` change that adds an object or a `GetProperty*`
  branch. The Device object's entry must stay first.
- `submodules/cas-bacnet-stack/` - the **CAS BACnet Stack** as a git submodule
  (private; compiled from source). After cloning, run
  `git submodule update --init --recursive`.

The `PROFILE-TABLE` block in README.md is also generated, from the
example-series repository's `docs/profile-table.md`. Edit it there, not here,
and re-sync with `./tools/sync-profile-table.sh BACnetProfileExample-B-BC-CPP`
(always with the repo argument - omitting it rewrites every sibling repo).

## Build

Plain CMake, identical on every platform, in the adapter's default SOURCE mode
(the stack's sources are compiled into the executable - no prebuilt library, no
DLL, no per-platform pre-step):

```bash
git submodule update --init --recursive   # once, if not cloned with --recursive
cmake -B build -S .
cmake --build build --config Release
```

The first build compiles the whole stack (~600 files) and takes a few minutes;
rebuilds after that are incremental and fast. Use `-D CAS_STACK_DIR=...` only if
your stack lives outside the bundled submodule. Do not reintroduce a link-mode
flag, `tools/build-stack-static.sh`, or a series-root build script into the
documented build: a customer downloads this repository on its own and must be
able to build it with the two commands above.

## Run

```bash
./build/BACnetExampleBBC [--port 47808] [--deviceID 389005] [--deviceName "Chipkin Example B-BC"] [--dcc-password <text>] [--xml]   # Linux/macOS
.\build\Release\BACnetExampleBBC.exe [--port 47808] [--deviceID 389005] [--deviceName "Chipkin Example B-BC"] [--dcc-password <text>] [--xml]   # Windows
```

`--dcc-password` (default "", none required) is the DeviceCommunicationControl
and ReinitializeDevice password. `--datalink` and each data link's own options
are in `--help` (`command_line.cpp`, which must list every option it reads).

Interactive keys while running: `h` help, `q` quit, up/down nudge Analog
Input 1, `s` advance Schedule 1 (Saffron) to a transition right now.

## Conventions

- Device is named "Chipkin Example B-BC"; objects use the series' colour names; vendor id 389.
- Implement the B-BC services the stack supports; expose **every required
  property** of each object for Protocol_Revision 30. Anything B-BC requires
  that is NOT implemented must be listed in [TODO.md](TODO.md) and
  [TUTORIAL.md](TUTORIAL.md).
- **Trending:** `BACnetStack_AddTrendLogObject` / `AddTrendLogMultipleObject`
  + `AddLoggedObjectToTrendLogMultiple` + `SetTrendLogTypeToPolled` create and
  drive a Trend Log; the stack stores and serves almost everything (`Enable`,
  `Buffer_Size`, `Log_Buffer`, `Record_Count`, etc.) - only `Object_Name`
  needs an app callback. `Log_Buffer` is **ReadRange-only** (a plain
  ReadProperty is rejected). `SetTrendLogStartStopTime`'s Start_Time/Stop_Time
  window MUST be built from the same clock the stack compares its own "now"
  against (UTC, via `gmtime`/`gmtime_s`) - not `localtime`/`localtime_s`,
  which silently blocks `Record_Count` from ever incrementing on any host not
  in UTC. Both Trend Logs list and serve the required `Total_Record_Count`.
- **SCHED-E-B:** `BACnetStack_AddScheduleObjectPropertyReference` APPENDS
  every call - pass a `refDeviceInstance` other than this device's own to add
  a REMOTE target (this starts the stack's Device Address Binding for that
  instance). Two local instances on different ports can't discover each
  other by broadcast. To wire-test the remote write on one host, run
  `tests/sched_e_b_remote_peer.py`: it plays device 389002 and sends a
  unicast I-Am so the DAB resolves it. A write made before the peer is bound
  is kept until it binds.
- **DS-RP-A / DS-RPM-A (section 9):** the example polls peer 389002's
  Analog Input 1 into Analog Value 1 "Diamond" and decodes the ACKs in its own
  receive callback - the stack has no callback that delivers a
  ReadProperty-ACK's value. That is why `main.cpp` owns its `SimpleUDP`
  socket and registers its own transport callbacks after
  `RegisterCommonCallbacks()`; do not switch it back to
  `CASExampleHelper::SetupUDP()`. Diamond is read-only and its `Reliability`
  reports comms loss (3 s without an answer) - `tests/failure_mode_test.py`.
- **Calendar 1 (Cream) is stack-held** (`BACnetStack_AddCalendarObject`,
  stack IFC-045): the stack stores `Date_List` and derives `Present_Value`.
  Don't serve either from a callback, because the stack answers first.
  Saffron's exception is a calendar reference to Cream
  (`AddScheduleExceptionEventWithCalendarReference`), which only matches a
  stack-held Calendar. `tests/calendar_reference_check.py` adds today to
  `Date_List` and checks Cream -> Saffron -> Chartreuse.
- Outputs are **commandable**: store the 16-slot `Priority_Array` +
  `Relinquish_Default` in the app (the `Commandable` struct); let the stack
  resolve `Present_Value`. Writes land via the `SetProperty*` callbacks (value)
  and `SetPropertyNull` (relinquish).
- Backup and Restore (DM-BR-B): `BACnetStack_SetBackupAndRestoreEnabled` +
  the four Prepare/Complete Backup/Restore callbacks + `ReadFile`/`WriteFile`
  callbacks on File 1 (Ivory); `ReinitializeDevice` must accept states 2-6
  (STARTBACKUP..ABORTRESTORE) as well as COLDSTART/WARMSTART.
- An OPTIONAL property needs `BACnetStack_SetPropertyEnabled`, not just a
  `GetProperty*` callback branch - the stack checks whether a property is
  enabled before it ever calls your callback (the Device's `Description` is
  the example). See TUTORIAL.md.
- Match the surrounding code style: `const`-correct parameters, check every
  stack return value, keep `main.cpp` linear and well-commented.
- **Never edit `common/` in this repo alone** - it is a vendored copy shared by
  every example in the series, with its own version (`COMMON_VERSION`) and
  changelog (`common/CHANGELOG.md`). To change it: edit, bump the version, add
  a changelog entry, then re-copy `common/` into every example repository.
  `SimpleUDP6` (`--datalink ipv6`) and `SimpleSerial` (`--datalink mstp`),
  written here first, are part of the series' `common/` since 3.7.0.

## How to verify a change

The Wire Tests in `tests/` automate steps 2-3, what a B-BC is for
(`controller_test.py`: reading the peer, the alarm on its value, the remote
Schedule write), what happens when it fails (`failure_mode_test.py`), File 1
(`file_test.py`), the `--dcc-password` (`dcc_test.py`) and the SCHED-E-B
and Calendar checks (README "Wire Tests"): `python3 tests/run_wire_tests.py --exe
build/BACnetExampleBBC` (bacpypes3 needed: `pip install -r tests/requirements.txt`).
Run them after any change. Beyond them, verification is behavioural:

1. Build, then run one instance on a clear UDP port.
2. With a BACnet client (`bacpypes3`, `BAC0`, or the CAS BACnet Explorer),
   send **Who-Is** and confirm **I-Am** from the device instance.
3. **ReadProperty** every required property of every object and confirm the
   values; confirm `Protocol_Revision` is 30 and `Object_List` lists all
   objects.
4. **WriteProperty** a commandable output's `Present_Value` at a priority, re-read
   it (and its `Priority_Array`), then write NULL to relinquish and confirm it
   falls back to `Relinquish_Default`. Confirm a write to a read-only input is
   rejected.
5. **Alarming**: drive the peer's Analog Input 1 (Diamond follows it; Diamond
   itself is read-only) above the high limit; confirm Diamond's `Event_State`
   goes to `high-limit`. AcknowledgeAlarm
   and GetEventInformation both respond.
6. **AE-CRL-B**: WriteProperty Notification Class 1 "Crimson" `Recipient_List`
   with a new destination; fire another alarm and confirm it reaches the new
   recipient.
7. **Trending**: wait a few seconds, then ReadRange Trend Log Multiple 1
   "Magenta"'s `Log_Buffer`; confirm `Record_Count` climbs and records
   decode. Trend Log 1 "Lilac"'s `Record_Count` should climb too.
8. **Backup**: AtomicWriteFile then AtomicReadFile against File 1 "Ivory";
   round-trip the bytes; drive ReinitializeDevice through
   STARTBACKUP/ENDBACKUP/STARTRESTORE/ENDRESTORE.
9. **Device management**: ReinitializeDevice WARMSTART SimpleACKs; DCC
   `disable-initiation`/`enable` SimpleACK; a wrong password (if set) is
   rejected.
10. If you changed the objects or their properties, regenerate
    `docs/PICS.md` (`python tools/gen-objects-properties.py
    BACnetProfileExample-B-BC-CPP` from the series root) and confirm no row
    comes out flagged with ⚠.

`tests/run_wire_tests.py` runs every Wire Test, starting a fresh device for each;
CI runs it on Linux.

## Releasing

Bump `APP_VERSION` in `main.cpp` and add an entry to [CHANGELOG.md](CHANGELOG.md),
then tag `vX.Y.Z`. The GitHub Actions workflow builds and publishes the release.

## License

See [LICENSE](LICENSE). The CAS BACnet Stack is a separate, commercially
licensed product and is not covered by it.
