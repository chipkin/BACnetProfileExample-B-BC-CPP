# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Changed

- Updated to CAS BACnet Stack 6.x `1cafa459` (6.4.0, 2026-12-25); no example code
  changed. The PICS Firmware Revision is now 6.4.0.0.
- **VeriBACnet project** refreshed on stack 6.4.0: 253 tests selected, was 241. The run on 2026-12-25 (VeriBACnet 0.22.0, unattended): 107 PASS, 146 SKIP, 0 FAIL.
  `tests/veribacnet/RESULTS.md` still describes an earlier run.
- **BACnet/SC issuer certificates (Files 3 and 4) checked over BACnet** on
  stack 6.3.0: a bad issuer set is refused at ACTIVATE_CHANGES with nothing
  changed, and a second CA, swapped issuers and the originals are accepted with
  the device reconnecting each time. TODO.md records the check;
  `docs/objects.json` and the PICS now list File_Size as writable on Files 2-4.
- TODO.md names stack 6.3.0.
- **VeriBACnet project** re-selected under VeriBACnet 0.21.0: 241 tests, was 239.
  `tests/veribacnet/RESULTS.md` still describes the 239-test run.

## [1.4.0] - 2026-12-09

### Added

- **`--dcc-password <text>`** sets the DeviceCommunicationControl and
  ReinitializeDevice password at start-up (default "", none required; it was
  the `DCC_PASSWORD` constant in `main.cpp`). `--help` lists it; the device says
  at start-up that a password is required, never what it is, and still warns
  while there is none. New Wire Test `tests/dcc_test.py` covers it end to end;
  `configuration_test.py` now checks `--help` lists it.
- `tests/time_sync_test.py` checks the Trend Log side of a time sync: a
  TimeSynchronization two minutes ahead (inside Trend Log 1's logging window)
  makes it log a time-change record of about +120 s and stamp the records after
  it with the synchronised time.

### Changed

- `common/` updated to 3.7.0 (shared password check, `--help` hook).
- `tests/discovery_test.py` describes its three named Network Port checks
  instead of citing tracker issue numbers.
- Updated to CAS BACnet Stack 6.x `343774c8` (6.3.0, 2026-12-09). The PICS
  Firmware Revision is now 6.3.0.0, and the VeriBACnet project (device snapshot,
  EPICS and IUT description) is re-captured from the 6.3.0 build.
- The tests now need `bacpypes3` 0.1.1 or later (was 0.0.100), the version CI already installs; `sched_e_b_remote_peer.py` and `calendar_reference_check.py` pass on it.
- **README in the series order** (#25): "What is the B-BC profile?", the
  device, the scenario (with what is simulated), what the example supports, the
  rest; the data links are a part of Run. It no longer says the example
  implements "most of" B-BC: every required BIBB is implemented.
- **Links to the stack documentation on bacnetstack.com** (#25): the B-BC
  profile page, every BIBB in the table, building the examples and presets
  (with what `STACK_OPTION_PROFILE_B_BC` leaves out), troubleshooting and debug
  logging, the new-device checklist, serving property values, the property
  callbacks, the Network Port, the `BACnetStack_Tick()` lifecycle, the data
  links, DeviceCommunicationControl, ReinitializeDevice, COV, alarms and
  trends, acting as a client, XML/JSON payloads and the device clock. The
  README's "What is BACnet?" points to the BACnet primer, and the profile table
  links each profile to its bacnetstack.com page and no longer links private
  stack issues.
- **`main.cpp`** (#25): sections are numbered 1 to 11 by what they do (the old
  1, 1b, 2, 2b-2e and 3), named after what they do in this profile, not the
  example they came from. main() is about 150 lines (was about 1000): the setup
  steps are named functions in section 10 (`OpenDataLink()`,
  `RegisterCallbacks()`, `EnableServices()`, `AddSensorObjects()`,
  `ConfigureAlarming()`, `AddScheduleAndCalendar()`, `AddTrendLogs()`, ...) and
  the main loop's work is `ServiceDataLink()`, `RestartIfDue()` and
  `HandleKey()`. The stack calls and their order are unchanged. The property
  callback section is a short summary with a link.
- **One password check** (chipkin/BACnetProfileExample-B-SS-CPP#24):
  DeviceCommunicationControl and ReinitializeDevice both use
  `CASExampleHelper::PasswordMatches()` (common/ 3.7.0; the local
  `PasswordAccepted()` is gone), and the comment on an unset `errorCode` describes 6.1.2 (DCC answers
  SECURITY / password-failure).
- **Plain words, no internal material** (#25): feature tags, copy notes, history
  notes, internal stack file names, private stack issue links and undefined
  terms ("Peer", "Failure Mode", "Profile Function", "BACnet Surface",
  "Simulation", "at the pin") are gone from the code, README, TUTORIAL, PICS,
  `docs/objects.json`, TODO and the Wire Tests. Where the code came from is in
  AGENTS.md. TODO.md lists only open items. `docs/plan.md` is removed.
- `wiretest/` (the series' shared test harness) updated from 0.6.0 to 0.7.0. It
  only adds helpers; the Wire Tests are unchanged.
- Each service is enabled with its own `BACnetStack_SetServiceEnabled` call and
  error message, as in the series template (B-SS-CPP), instead of a table and a
  loop.
- CI: the checkout no longer leaves the access token in `.git/config`
  (`persist-credentials: false`).
- docs/PICS.md gives Firmware Revision 6.1.2.0, the stack this example is built
  on.
- TODO.md records the BACnet/SC bench check of 2026-12-09 on stack 6.1.2,
  against the B-SCHUB example as primary and failover hub: the CARI request,
  signing and import, the connection, reads through the hub, replacing the
  operational certificate over BACnet (and refusing a bad one),
  GENERATE_CSR_FILE and failover all work. Writing the issuer certificates
  (Files 3 and 4) is still unchecked.

### Fixed

- **File 1 `Modification_Date` follows the file** (#24, 135-2024 cl. 12.13.7).
  It read a fixed 2026-01-01 00:00 whatever was written; it is now set when the
  object is created and on every AtomicWriteFile (a restore too) and `File_Size`
  write, from the device clock that `Local_Date` / `Local_Time` report.
- **File 1 `File_Size` is writable** (#23, 135-2024 cl. 12.13.6). A WriteProperty
  was refused with write-access-denied; a smaller value now truncates the file,
  0 empties it, and a larger one extends it with zero octets up to 4096 octets
  (more is refused with value-out-of-range). New Wire Test `tests/file_test.py`.
- Schedule 1 was labelled SCHED-I-B in `main.cpp`; it is SCHED-E-B, as the
  README and PICS say (#25). The File object was called "the B-ACC addition";
  backup and restore is B-BC's own DM-BR-B (#25).
- TUTORIAL's troubleshooting said a remote Schedule write made before the peer
  is bound is dropped; it is kept and sent once the peer binds (#25).
- The dead Network Port `APDU_Length` branch is removed: the stack answers it
  for a BACnet/IP port (chipkin/BACnetProfileExample-B-SS-CPP#24). The stale
  "undefined" Object_Name text now says a declined Object_Name reads back as
  "Object <type>,<instance>".
- `trend_log_write_test.py` checked that a refused write left
  `Total_Record_Count` equal to the value read just before it; the count climbs
  once a second, so the check failed when a record landed in between. It now
  checks the count was not reset (it only climbs).
- `trend_log_write_test.py` checked that a refused write left `Total_Record_Count`
  equal to the value read just before it; the count climbs once a second, so the
  check failed when a record landed in between. It now checks the count was not
  reset (it only climbs).
- **A time sync now moves the clock the stack reads.** `SetSystemTime` sets
  common/'s device clock (`CASExampleHelper::SetClockOffsetSeconds`), which
  common/ hands the stack as its system time, and Local_Date / Local_Time are
  served from it (`GetDeviceTime()`). The example kept an offset of its own that
  only Local_Date / Local_Time used, so after a sync the stack's own time stamps
  and COV subscription lifetimes stayed on the host clock. (Schedules and
  Calendars already followed the sync: they read Local_Date / Local_Time.) For
  the Trend Logs this means their records are stamped with the synchronised
  time, and a sync now writes the time-change record (cl. 12.25.14) it did not
  write before.
- **The VeriBACnet project matches this build again**, so its 7.1.1 and 7.1.3
  pass (they failed). The device snapshot is re-captured; the EPICS and IUT
  description give Firmware_Revision 6.1.2.0 (they had 6.0.23.0), and the EPICS
  lists the Network Port's BBMD_Accept_FD_Registrations,
  BBMD_Broadcast_Distribution_Table and BBMD_Foreign_Device_Table, which stack
  6.1.2 lists on every BACnet/IP port it can make a BBMD (Table 12-71.3,
  footnote 4).
- The Device's Description reads "profile. Demonstrates" again; the 2026-12-03
  fixes had left "profile, Demonstrates". The VeriBACnet EPICS has it, and gives
  File 1's Modification_Date as "?": the example sets it from the device clock
  at start-up.

## [1.3.1] - 2026-11-02

Built on CAS BACnet Stack 6.x (`1e7dffe2b`).

### Changed

- **CAS BACnet Stack updated** to 6.x `1e7dffe2b` (still version 6.0.23), from
  `d9f39406`.
- **On BACnet/IP, an I-Am also reaches a client on another UDP port.** At this
  stack version, a broadcast the stack sends without a destination address, such
  as the I-Am that answers a Who-Is, an I-Have or a network layer message, is
  addressed by the example. On `--datalink ipv4` the example's own socket code
  still sends it to the local subnet broadcast address, and now also sends it
  unicast to the last client heard from a UDP port other than the example's own,
  so a tool on the same computer on another port hears the answer. Only those
  messages are copied: a BBMD Forwarded-NPDU or a broadcast
  UnconfirmedEventNotification (an alarm, a BUFFER_READY) is not duplicated.
- Vendored `common/` updated to 3.6.1, which applies the same rule in its own
  socket helper; see `common/CHANGELOG.md`.
- **README**: names the new stack version and describes the copy above under
  BACnet/IP; the profile example table is the same in every example, with the
  blocked examples marked with their open stack issue.

### Fixed

- **VeriBACnet project** (`tests/veribacnet/`): the project files declare the
  example's own Application_Software_Version (at 1.3.0 they still said 1.2.0),
  so test 7.1.1 compares against the version the example reports.
- **Wire Tests no longer fail on a Monday after 08:00.** `controller_test.py` and
  `sched_e_b_remote_peer.py` expected Schedule 1 to write its Schedule_Default to the
  Peer, but from Monday 08:00 to midnight the weekly transition is in force (75.0), and
  on December 25 the Calendar exception (5.0). Both now expect the value the schedule
  takes at the time they run (`bc_setup.scheduled_value()`). The release workflow runs
  these tests, so a release built on a Monday would have failed.

## [1.3.0] - 2026-10-28

Built on CAS BACnet Stack 6.x (`d9f39406`, 6.0.23). One executable now runs on any
one of four BACnet data links, chosen at start-up with `--datalink`. The default,
`ipv4`, is the same device as 1.2.0.

### Added

- **`--datalink ipv4|ipv6|mstp|sc`**, with each data link's own options. Every
  option is checked, and an option for a data link other than the chosen one is
  an error rather than silently ignored. `--help` lists them all.
- **One Network Port object per data link**, only the active one's: 1 "Vermilion"
  (BACnet/IP), 2 "Cerulean" (BACnet/IPv6), 3 "Amber" (MS/TP), 4 "Teal" (BACnet/SC).
- **BACnet/IPv6** (`--datalink ipv6`, `--port`, `--interface`). Network Port 2
  serves the host's IPv6 address, prefix length, default gateway, DNS server and
  link speed, and the stack serves the VMAC. The start-up I-Am and Who-Is go to the
  multicast group FF02::BAC0. `tests/ipv6_probe.py` checks it from outside.
- **MS/TP** (`--datalink mstp`, `--mstp-port`, `--mstp-baud`, `--mstp-mac`,
  `--mstp-max-master`, `--mstp-max-info-frames`) on a USB-to-RS-485 adapter. The
  CAS BACnet Stack runs the MS/TP state machines; the example only moves bytes on
  and off the serial port. Network Port 3's Max_Master and Max_Info_Frames are
  writable as pending changes. The start-up I-Am and Who-Is wait until the station
  has joined the token ring. The `m` key prints the MS/TP counters. The Device's
  Max_APDU_Length_Accepted is 480 on MS/TP.
- **BACnet/SC node** (`--datalink sc`, `--sc-hub`, `--sc-failover-hub`,
  `--sc-cert-dir`, `--import-cari`), built when libwebsockets, OpenSSL and zlib are
  found (`-D BBC_SC=OFF` leaves it out). The certificates follow the B-SCHUB
  example's CARI flow: the first start writes a certificate request and stops, and
  `--import-cari` installs the Certificate Authority's response, printing each CA's
  SHA-256 fingerprint to check out of band. Files 2-5 expose the certificates over
  BACnet; ReinitializeDevice ACTIVATE_CHANGES installs new ones only if the device
  could still connect with them, and the Network Port Command GENERATE_CSR_FILE
  makes a new key and request. `tools/sign_cari_request.py` signs a request with a
  test CA.
- ReinitializeDevice ACTIVATE_CHANGES on every data link, and the Network Port
  Command DISCARD_CHANGES.
- A start-up warning while `DCC_PASSWORD` is empty: any BACnet client can then
  silence or restart the device, and on BACnet/SC replace its certificates.
- `common/`: `SimpleUDP6` (a BACnet/IPv6 socket) and `SimpleSerial` (a serial port
  for MS/TP), see `common/CHANGELOG.md`.

### Changed

- Reading the peer device (DS-RP-A, DS-RPM-A) runs on `ipv4` and `ipv6` only: on
  MS/TP and BACnet/SC the CAS BACnet Stack does not hand the application the
  answers. See `TODO.md`.
- The Notification Class recipient is preset on `ipv4` only; on the other data
  links a client writes Recipient_List.
- `--deviceName` sets the name in the BACnet/SC certificate request as well.

### Fixed

- **Linux: BACnet/SC is built with the distribution's libwebsockets.** CMake now
  finds Ubuntu's `LibwebsocketsConfig.cmake` as well as `libwebsockets-config.cmake`,
  and the hub connector builds against libwebsockets 4.0 (Ubuntu 22.04), which
  lacks `LWS_PROTOCOL_LIST_TERM`.
- `tools/sign_cari_request.py` says it needs `cryptography` 42 or later.

### Known limitations

- MS/TP was run on a live bus at 38400 baud only. 76800 baud is refused on Linux,
  where termios has no such rate.
- The BACnet/SC failover hub, the certificate procedures over BACnet and writing
  Max_Master / Max_Info_Frames have not been exercised against this example.
- As a BACnet/IPv6 BBMD this example would not pass its peers' broadcasts on: it
  gives the stack no destination address.

## [1.2.0] - 2026-10-27

Built on CAS BACnet Stack 6.x (`69b6249f`).

### Added

- **`--deviceName <text>`** sets the Device's Object_Name at start-up, like
  `--deviceID` sets its instance, so two units can be installed together (BACnet
  requires both to be configurable, cl. 12.1.1.3 and 12.1.1.4). The default is
  unchanged (`Chipkin Example B-BC`). A name must be 1 to 255 bytes with no control
  characters, otherwise the example warns and keeps the default. The name is not
  writable over the network.
- **Trend Log 1 notifies a client when it has new records** (T-ATR-B, 135-2024
  K.4.5). It reports BUFFER_READY intrinsically (cl. 13.3.7) through Notification
  Class 1 every 30 new records, and carries the event-reporting properties.
- **A time synchronization now sets the device clock** (DM-TS-B, DM-UTC-B).
  `Local_Date` and `Local_Time` follow it, as do the Schedule and Calendar. Before,
  TimeSynchronization was acknowledged but changed nothing.
- Automated self-tests under `tests/` for the new behaviour.

### Changed

- Vendored `common/` updated to 3.5.0 (adds an optional `--deviceName` help line).
- The self-tests' default `--port` is 47838, this example's own port in the series.

### Fixed

- **DS-RPM-A: the controller falls back to ReadProperty.** When a peer rejects
  ReadPropertyMultiple as an unrecognized service, the controller now polls it with
  ReadProperty only, and its reading stays reliable. Before, it kept sending
  ReadPropertyMultiple forever.
- **Requests no longer go unanswered on Windows**: a request arriving just as the UDP
  receive timed out was silently dropped.
- **PICS corrections**: the Trend Logs' writable properties (`Enable`,
  `Record_Count`, `Log_Interval`) are listed; `Database_Revision` is documented as
  14; ConfirmedEventNotification is listed as initiated (AE-N-I-B); the Trend Log
  Multiple's required properties are listed.
- **`--help` lists only the options the example reads.** It no longer lists
  `--dcc-password`; `--xml` is documented in the README.

## [1.1.0] - 2026-10-16

Built on CAS BACnet Stack 6.x (`64b2cfac5`, 6.0.23), Protocol_Revision 30. Includes
the changes first developed as 1.0.1 to 1.0.8.

The example now performs the B-BC Profile Function against a peer, and shows a
failure mode.

### Added

- **DS-RP-A and DS-RPM-A: the controller reads another device.** It learns peer
  device 389002 from its I-Am and polls its Analog Input 1 (humidity) once a second,
  alternating ReadProperty and ReadPropertyMultiple. The reading becomes Analog Value
  1 "Diamond"'s `Present_Value`, so Diamond's OutOfRange alarm and Trend Log Multiple
  1 act on a value from another device.
- **Failure mode: the peer goes silent.** After 3 s without an answer, Diamond
  reports `Reliability` = `communication-failure` (and the FAULT status flag),
  keeps its last good value and keeps probing; it recovers when the peer answers. A
  peer that flags its own sensor FAULT makes Diamond `unreliable-other`.
- **Stack-held Calendar**: Calendar 1 "Cream" is writable and holds December 25 of
  every year; Schedule 1 "Saffron"'s exception references it.
- **Segmentation is supported** (`segmented-both`, `Max_Segments_Accepted` 16).
- **`--xml`** prints every frame as a full XML block; RX/TX log lines name the
  service, object and property, and any routing destination.
- Automated self-tests under `tests/` (`run_wire_tests.py`), which also run in CI.
- New documents: `TUTORIAL.md` (extending and reviewing the example) and
  `docs/PICS.md` (the conformance statement).

### Changed

- **Analog Value 1 "Diamond" is read-only** and has the optional `Reliability`
  property: its value belongs to the peer. To fire its alarm, drive the peer's
  Analog Input 1 above 90 or below 10.
- **The Device is now named "Chipkin Example B-BC"** (was "Rainbow") so examples on
  one network can be told apart.
- **Protocol_Revision is 30** (was 26 in the README).
- The example owns its BACnet/IP socket; console output is unchanged.
- Build documentation uses the adapter's default source mode:
  `cmake -B build -S .` then `cmake --build build --config Release`, on every
  platform. If you have an older build tree, run `cmake -B build` again.
- `common/` updated to 3.4.0: a broadcast addressed to the socket's own address is
  sent to the subnet broadcast.
- The Device `Description` is shorter, and the example warns if a served string is
  too long.

### Fixed

- **Reading the Device's `Description` aborted** the request because the string was
  over the stack's 256-character buffer. ReadPropertyMultiple of the whole Device
  now works.
- **`Local_Date` and `Local_Time` read back `read-access-denied`**; they now return
  the device's local date and time.
- **`Application_Software_Version` and `Firmware_Revision` were hardcoded** to
  "1.0.0"; they now report the build's version and the CAS BACnet Stack version.
- **Trend Log 1 `Record_Count` never incremented** on hosts not in UTC. The logging
  window was built from the local clock instead of UTC.
- The Notification Class object is named "Crimson", not "Jade".

## [1.0.0] - 2026-09-15

### Added

- Initial implementation of the **B-BC (Building Controller)** profile: baseline
  objects, commandable outputs, intrinsic alarming with a writable event recipient
  list, internal scheduling, time synchronization, DeviceCommunicationControl and
  ReinitializeDevice.
- **Backup and restore (DM-BR-B)**: File 1 "Ivory", AtomicReadFile/AtomicWriteFile and
  the five backup/restore ReinitializeDevice states.
- **SCHED-E-B**: Schedule 1 "Saffron" also writes a remote peer's Analog Output 1.
- **Trending (T-VMT-I-B / T-ATR-B)**: Trend Log 1 "Lilac" and Trend Log Multiple 1
  "Magenta", retrieved with ReadRange.
- `TODO.md` lists the known gaps.
