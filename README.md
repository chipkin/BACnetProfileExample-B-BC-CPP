# BACnet B-BC (Building Controller) - C++ example

A tutorial example showing how to implement the **BACnet B-BC (Building
Controller)** device profile with the
[CAS BACnet Stack](https://store.chipkin.com/services/stacks/bacnet-stack), in
C++. The controller **reads a sensor in another device** (ReadProperty and
ReadPropertyMultiple), **alarms on and trends** that reading, **writes** the
other device's output from a Schedule, and **notices when the other device goes
silent** - see [The scenario](#the-scenario-the-controller-reads-a-peer-alarms-on-it-and-writes-it).
Around that it carries the rest of the profile: commandable outputs,
DeviceCommunicationControl, intrinsic alarming with a writable event-recipient
list, time synchronisation, ReinitializeDevice, Backup and Restore, and
trending (Trend Log, Trend Log Multiple, and ReadRange). It claims only B-BC.

**One executable, four data links**, chosen when you start it:
`--datalink ipv4` (BACnet/IP on UDP 47808, the default), `ipv6` (BACnet/IPv6),
`mstp` (MS/TP on an RS-485 adapter) or `sc` (a BACnet/SC node connecting to a
hub). Only one runs at a time - see [Data links](#data-links).

**[Download a prebuilt binary](https://github.com/chipkin/BACnetProfileExample-B-BC-CPP/releases)**
(Windows and Linux x64) - or build it yourself, see [Build](#build) below.

- **[TUTORIAL.md](TUTORIAL.md)** - how to extend this example and how to review
  it for conformance. Read it when you start turning this into your own device.
- **[docs/PICS.md](docs/PICS.md)** - the Protocol Implementation Conformance
  Statement: every object, every property, and who answers it.

> **Versions:** this document describes **example v1.3.1**, built and verified
> against **CAS BACnet Stack 6.0.23** (`6.x` @ `1e7dffe2b`), at
> **Protocol_Revision 30**, with the vendored `common/` helper at **v3.7.0**.
> Running the example prints all three - if what it prints disagrees with this
> line, trust the program and check `CHANGELOG.md`.

> **What is proven, and how.** The [Wire Tests](#wire-tests) drive
> [the scenario](#the-scenario-the-controller-reads-a-peer-alarms-on-it-and-writes-it)
> over BACnet/IP against a Python-simulated peer device: the controller reads it
> (DS-RP-A, DS-RPM-A), alarms on the reading, writes it (DS-WP-A, SCHED-E-B) and
> handles it going silent. They also cover time synchronisation, trend
> retrieval and File 1. Alarm acknowledgement, recipient-list redirection and a
> full backup/restore sequence are checked by hand ([Verify](#verify)). Every
> BIBB B-BC requires is implemented; what is left to do is in [TODO.md](TODO.md).

## What is the B-BC (Building Controller) profile?

A B-BC is the most complete BACnet controller profile: it serves and commands
data, **generates and acknowledges alarms**, runs a **Schedule** that can write
a **remote** device's object, **trends** values over time, **synchronises
time**, accepts **DeviceCommunicationControl** and **ReinitializeDevice**, and
supports **Backup and Restore**. Required BIBBs (135-2024 Annex L):
`DS-RP-A,B, DS-RPM-A,B, DS-WP-A,B, DS-WPM-B; AE-N-I-B, AE-ACK-B, AE-INFO-B,
AE-CRL-B; SCHED-E-B; T-VMT-I-B, T-ATR-B; DM-DDB-A,B, DM-DOB-B, DM-DCC-B,
DM-TS-B (or DM-UTC-B), DM-RD-B, DM-BR-B`. AE-ESUM-B (GetAlarmSummary) is
deliberately omitted - it is not required at or above Protocol_Revision 13.

135-2024 Annex L.4.1 states the job in one sentence: "A B-BC is a
general-purpose, field-programmable device capable of carrying out a variety of
building automation and control tasks." Its first data-sharing items are the
"Ability to retrieve the values of BACnet objects from other devices" and the
"Ability to modify some BACnet objects in other devices" - a controller acts
on, and for, the devices around it.

More: [the B-BC profile](https://bacnetstack.com/documentation/profiles/b-bc/) on
bacnetstack.com, and [all the profiles](https://bacnetstack.com/profiles/).

## The device this example creates

```
Device 389005            "Chipkin Example B-BC"     (instance configurable with --deviceID,
                                                     Object_Name with --deviceName)
Analog Input  1          "Bronze"      (REAL, degrees Celsius; read-only)
Binary Input  1          "Emerald"     (active / inactive; read-only)
Multi-state Input 1      "Hot Pink"    (state 1..3; read-only)
Analog Output 1          "Chartreuse"  (REAL setpoint; WRITABLE, commandable)
Binary Output 1          "Fuchsia"     (active / inactive; WRITABLE, commandable)
Multi-state Output 1     "Indigo"      (state 1..3; WRITABLE, commandable)
Analog Value 1           "Diamond"     (REAL, read from peer 389002's Analog Input 1; OutOfRange alarm; Reliability)
Notification Class 1     "Crimson"     (routes Diamond's alarms; Recipient_List WRITABLE)
Network Port 1           "Vermilion"   (BACnet/IP, --datalink ipv4 - the default)
  or Network Port 2      "Cerulean"    (BACnet/IPv6, --datalink ipv6)
  or Network Port 3      "Amber"       (MS/TP, --datalink mstp)
  or Network Port 4      "Teal"        (BACnet/SC, --datalink sc)
Schedule 1               "Saffron"     (drives Chartreuse locally AND a remote peer - SCHED-E-B)
Calendar 1               "Cream"       (stack-held Date_List, WRITABLE; drives Saffron's exception)
File 1                   "Ivory"       (backup/restore payload - DM-BR-B)
File 2..5                              (--datalink sc only: the BACnet/SC certificates)
Trend Log 1              "Lilac"       (polls Bronze)
Trend Log Multiple 1     "Magenta"     (polls Bronze/Diamond/Chartreuse)
```

## The scenario: the controller reads a peer, alarms on it and writes it

```
peer device 389002 (another vendor's sensor/actuator)        this controller, device 389005
  Analog Input 1  humidity, %   <-- ReadProperty / ReadPropertyMultiple, 1 s --  -> Analog Value 1 "Diamond"
  Analog Output 1               <-- WriteProperty @ 8 (Schedule 1 "Saffron") --      alarm 10..90 %, trended
```

1. The peer announces itself (I-Am). The controller learns its address
   (`BACnetStack_RegisterHookIAm`) and starts polling its **Analog Input 1**
   once a second, alternating **ReadProperty** (`Present_Value`) and
   **ReadPropertyMultiple** (`Present_Value` + `Status_Flags`).
2. The reading becomes **Analog Value 1 "Diamond"**'s `Present_Value`.
   Diamond's intrinsic **OutOfRange** algorithm (10..90 %) alarms on it to
   Notification Class 1 "Crimson"'s recipients, and Trend Log Multiple 1
   "Magenta" trends it. Diamond is read-only on the network: its value belongs
   to the peer.
3. **Schedule 1 "Saffron"** writes the peer's **Analog Output 1** (and the
   local Analog Output 1) at priority 8 - also when the peer turns up after
   the controller started (the write waits until the peer is bound).
4. **When it fails - the peer goes silent.** After 3 s with no answer, Diamond
   reports `Reliability` = `communication-failure` and the `FAULT` status
   flag, and keeps its last good value. The controller keeps probing; when the
   peer answers again, Diamond is `no-fault-detected` and follows the new
   reading. If the peer instead *answers* but flags its own sensor `FAULT`,
   Diamond reports `unreliable-other` and holds its last good value.

How the reply is read is the one non-obvious part: the stack has no callback
that hands an application a ReadProperty-ACK's value, so this example owns its
BACnet/IP socket and decodes the two ACKs it asked for in its receive callback
before passing every datagram to the stack (section 9 of
[`main.cpp`](main.cpp); [TUTORIAL.md](TUTORIAL.md#reading-another-device)).

More on bacnetstack.com: [acting as a client](https://bacnetstack.com/documentation/using-the-stack/acting-as-a-client/)
(reading and writing other devices), and [COV, alarms and trends](https://bacnetstack.com/documentation/using-the-stack/cov-alarms-trends/).

### What is simulated

Nothing in the scenario above is simulated: the reads, the alarm, the
schedule write and the comms-loss detection are all real BACnet traffic and
real stack behaviour. In the Wire Tests the peer is a **Python-simulated
device** (`tests/bc_setup.py`, `HumidityPeer`); on a site it is any BACnet
device with an Analog Input 1 at instance 389002.

What *is* simulated (code that stands in for hardware, not BACnet code): the
local sensor values (Analog Input 1 "Bronze" moves with the arrow keys; Binary
Input 1 and Multi-state Input 1 are constants) and the local outputs
(Analog/Binary/Multi-state Output 1 store their commands; nothing is driven).

## What this example supports

### BIBBs (BACnet Interoperability Building Blocks)

| BIBB | Description | Supported |
|------|-------------|:---------:|
| [DS-RP-A](https://bacnetstack.com/documentation/bibbs/ds-rp-a/) | Data Sharing - ReadProperty - A | ✅ (polls the peer's Analog Input 1 - Wire Test `controller_test.py`) |
| [DS-RP-B](https://bacnetstack.com/documentation/bibbs/ds-rp-b/) | Data Sharing - ReadProperty - B | ✅ |
| [DS-RPM-A](https://bacnetstack.com/documentation/bibbs/ds-rpm-a/) | Data Sharing - ReadPropertyMultiple - A | ✅ (`Present_Value` + `Status_Flags` of the peer's Analog Input 1; falls back to ReadProperty when the peer rejects ReadPropertyMultiple as an unrecognized service - Wire Tests) |
| [DS-RPM-B](https://bacnetstack.com/documentation/bibbs/ds-rpm-b/) | Data Sharing - ReadPropertyMultiple - B | ✅ |
| [DS-WP-A](https://bacnetstack.com/documentation/bibbs/ds-wp-a/) | Data Sharing - WriteProperty - A | ✅ (Schedule 1's remote write - the only WriteProperty it initiates; Wire Test) |
| [DS-WP-B](https://bacnetstack.com/documentation/bibbs/ds-wp-b/) | Data Sharing - WriteProperty - B | ✅ |
| [DS-WPM-B](https://bacnetstack.com/documentation/bibbs/ds-wpm-b/) | Data Sharing - WritePropertyMultiple - B | ✅ |
| [AE-N-I-B](https://bacnetstack.com/documentation/bibbs/ae-n-i-b/) | Alarm and Event - Notification Internal - B | ✅ |
| [AE-ACK-B](https://bacnetstack.com/documentation/bibbs/ae-ack-b/) | Alarm and Event - ACK - B | ✅ |
| [AE-INFO-B](https://bacnetstack.com/documentation/bibbs/ae-info-b/) | Alarm and Event - Information - B | ✅ |
| [AE-CRL-B](https://bacnetstack.com/documentation/bibbs/ae-crl-b/) | Alarm and Event - Recipient List - B | ✅ |
| [SCHED-E-B](https://bacnetstack.com/documentation/bibbs/sched-e-b/) | Scheduling - External - B | ✅ (local and remote writes: Wire Tests `sched_e_b_remote_peer.py` and `controller_test.py` - the latter with a peer that binds after start-up) |
| [T-VMT-I-B](https://bacnetstack.com/documentation/bibbs/t-vmt-i-b/) | Trending - Viewing and Modifying Trends - Internal - B | ✅ |
| [T-ATR-B](https://bacnetstack.com/documentation/bibbs/t-atr-b/) | Trending - Automated Trend Retrieval - B | ✅ (Trend Log 1 reports BUFFER_READY every 30 new records through Notification Class 1; ReadRange retrieves them - Wire Test) |
| [DM-DDB-A](https://bacnetstack.com/documentation/bibbs/dm-ddb-a/) | Device Management - Dynamic Device Binding - A | ✅ |
| [DM-DDB-B](https://bacnetstack.com/documentation/bibbs/dm-ddb-b/) | Device Management - Dynamic Device Binding - B | ✅ |
| [DM-DOB-B](https://bacnetstack.com/documentation/bibbs/dm-dob-b/) | Device Management - Dynamic Object Binding - B | ✅ |
| [DM-DCC-B](https://bacnetstack.com/documentation/bibbs/dm-dcc-b/) | Device Management - Device Communication Control - B | ✅ |
| [DM-TS-B](https://bacnetstack.com/documentation/bibbs/dm-ts-b/) / [DM-UTC-B](https://bacnetstack.com/documentation/bibbs/dm-utc-b/) | Device Management - Time Synchronization / UTC - B | ✅ |
| [DM-RD-B](https://bacnetstack.com/documentation/bibbs/dm-rd-b/) | Device Management - ReinitializeDevice - B | ✅ |
| [DM-BR-B](https://bacnetstack.com/documentation/bibbs/dm-br-b/) | Device Management - Backup and Restore - B | ✅ |

### Services (executed / B-side, unless noted)

| Service | Notes |
|---------|-------|
| ReadProperty / ReadPropertyMultiple | Responds to property reads (DS-RP-B / DS-RPM-B). |
| ReadProperty / ReadPropertyMultiple (initiate) | Polls peer device 389002's Analog Input 1 once a second, alternating the two (DS-RP-A / DS-RPM-A). A peer that rejects ReadPropertyMultiple (unrecognized-service) is polled with ReadProperty only. |
| WriteProperty / WritePropertyMultiple | Accepts writes to commandable outputs and Crimson's `Recipient_List` (DS-WP-B / DS-WPM-B). |
| WriteProperty (initiate) | Schedule 1 writes Chartreuse locally and a remote peer's Analog Output 1 (SCHED-E-B / DS-WP-A). |
| Who-Is / I-Am | Answers Who-Is with I-Am; broadcasts I-Am at start-up and on restart; also initiates Who-Is at start-up (DM-DDB-A,B). |
| Who-Has / I-Have | Answers Who-Has with I-Have (DM-DOB-B). |
| (Un)ConfirmedEventNotification | Sends alarm/event notifications for Diamond to Crimson's recipients (AE-N-I-B). |
| AcknowledgeAlarm | Accepts an acknowledgement for Diamond's alarm (AE-ACK-B). |
| GetEventInformation | Reports active events (AE-INFO-B). |
| DeviceCommunicationControl | Accepts `disable-initiation` / `enable`, optionally password-gated (DM-DCC-B). No password by default; `--dcc-password` sets one, and the device warns at start-up while there is none (Wire Test `dcc_test.py`). |
| ReinitializeDevice | Accepts COLDSTART/WARMSTART plus the five backup/restore states (DM-RD-B / DM-BR-B), and ACTIVATE_CHANGES (pending Network Port writes; on `--datalink sc`, newly written certificates). |
| TimeSynchronization / UTCTimeSynchronization | Accepts a time sync request (DM-TS-B / DM-UTC-B). |
| AtomicReadFile / AtomicWriteFile | Reads and writes File 1 "Ivory" (DM-BR-B). Its `File_Size` is writable: a smaller value truncates the file, 0 empties it, a larger one extends it with zero octets. |
| ReadRange | Retrieves `Log_Buffer` from a Trend Log / Trend Log Multiple (T-ATR-B). A plain ReadProperty of `Log_Buffer` is rejected. |

### Object types

| Object type | Instance | Name |
|-------------|:--------:|------|
| Device | 389005 | Chipkin Example B-BC |
| Analog Input | 1 | Bronze |
| Binary Input | 1 | Emerald |
| Multi-state Input | 1 | Hot Pink |
| Analog Output | 1 | Chartreuse |
| Binary Output | 1 | Fuchsia |
| Multi-state Output | 1 | Indigo |
| Analog Value | 1 | Diamond |
| Notification Class | 1 | Crimson |
| Network Port | 1, 2, 3 or 4 | Vermilion (BACnet/IP), Cerulean (BACnet/IPv6), Amber (MS/TP) or Teal (BACnet/SC) - the active data link's only |
| Schedule | 1 | Saffron |
| Calendar | 1 | Cream |
| File | 1 | Ivory |
| File | 2, 3, 4, 5 | `--datalink sc` only: Operational certificate, Issuer certificate 1 and 2, Certificate signing request |
| Trend Log | 1 | Lilac |
| Trend Log Multiple | 1 | Magenta |

Every required property of every object, and who answers it, is in
[docs/PICS.md](docs/PICS.md).

## Requires the CAS BACnet Stack (licensed product)

This example **builds against the CAS BACnet Stack, which is a commercial Chipkin
product** - it is not free or open source, and there is no public/trial build.
The stack is referenced here as the **private** git submodule
`submodules/cas-bacnet-stack`; you can only fetch and build it once you have a CAS
BACnet Stack license and access to that repository.

**To get the CAS BACnet Stack (and access to build this example), contact
Chipkin:** <https://store.chipkin.com/services/stacks/bacnet-stack> or
sales@chipkin.com.

You do not need a stack licence to *read* this example, or to run a
[prebuilt release binary](https://github.com/chipkin/BACnetProfileExample-B-BC-CPP/releases).
The licence is what lets you *build* it - that is the part the stack submodule
gates.

## What's in this repository

This is a **self-contained** project. It ships:

- `main.cpp` - the example device.
- `command_line.cpp` - `--datalink` and every other option, and `--help`.
- `ipv6/` - the host's IPv6 address for the IPv6 Network Port, and
  [ipv6/README.md](ipv6/README.md).
- `mstp/` - the stack's MS/TP engine on a serial port (`MstpDataLink`).
- `sc/` - the BACnet/SC node: the hub connection (libwebsockets), the
  certificate files and the CARI request/response.
- `common/` - the shared helper (UDP, IPv6 UDP, serial port, callbacks,
  keyboard) vendored in.
- `tools/sign_cari_request.py` - a TEST Certificate Authority step for trying
  BACnet/SC on a bench.
- `CMakeLists.txt` - the build, the same on Windows, Linux, and macOS.
- `docs/PICS.md` - the conformance statement.
- `tests/` - the Wire Tests (see [Wire Tests](#wire-tests)), and `wiretest/`, the
  series' shared Python harness the discovery test is written against
  (vendored, like `common/`).
- `submodules/cas-bacnet-stack/` - the **CAS BACnet Stack as a git submodule**
  (private; requires a license - see above). Its sources are compiled into the
  executable, so there is no library or DLL to build, ship, or install.

## Prerequisites

- A C++17 compiler (MSVC, GCC, or Clang).
- CMake >= 3.15.
- Git (to fetch the stack submodule).

### Windows

- **C++ compiler** - install
  [Visual Studio Community](https://visualstudio.microsoft.com/downloads/)
  (free) and select the **"Desktop development with C++"** workload.
- **CMake** - from <https://cmake.org/download/>, or `winget install Kitware.CMake`.

### Linux / macOS

- Debian/Ubuntu: `sudo apt install build-essential cmake git`
- macOS: `xcode-select --install` and `brew install cmake`

## Build

CMake only, and the same two commands on every platform:

```bash
git clone --recursive https://github.com/chipkin/BACnetProfileExample-B-BC-CPP.git
cd BACnetProfileExample-B-BC-CPP

cmake -B build -S .
cmake --build build --config Release
```

Already cloned without `--recursive`? Run `git submodule update --init --recursive`
first - the build needs the stack submodule.

> **The first build takes a few minutes** - it compiles the entire CAS BACnet
> Stack (~600 source files) into the executable. Rebuilds after that are
> incremental and take seconds.

If your CAS BACnet Stack lives somewhere other than the bundled submodule, point
CMake at it: `cmake -B build -S . -D CAS_STACK_DIR=/path/to/cas-bacnet-stack`.

More: [Building the examples](https://bacnetstack.com/documentation/getting-started/building-the-examples/)
and [stack presets](https://bacnetstack.com/documentation/configuration/presets/)
on bacnetstack.com. This example builds with the stack's default options. For a
smaller build, the `STACK_OPTION_PROFILE_B_BC` preset turns on the services this
example uses and the Notification Class, Schedule, File and Trend Log objects;
add the Calendar and Trend Log Multiple objects (`STACK_OPTION_OBJECT_TYPE_CALENDAR`,
`STACK_OPTION_OBJECT_TYPE_TREND_LOG_MULTIPLE`), and choose its other object types
(Analog, Binary and Multi-State Input and Output, Analog Value, Network Port)
and the data links you use yourself.

BACnet/IP, BACnet/IPv6 and MS/TP need nothing else. BACnet/SC is optional:
see the next section.

### Building with BACnet/SC

BACnet/SC needs three libraries: **libwebsockets** (the TLS WebSocket to the
hub), **OpenSSL** and **zlib** (the certificate tools). CMake looks for them
and builds `--datalink sc` when it finds all three; when it does not, it says
so and builds the other three data links, and `--datalink sc` then tells you
how to rebuild. The configure step prints which one happened:

```
-- B-BC: BACnet/SC is built (libwebsockets, OpenSSL, zlib found)
```

- **Windows** - with vcpkg. Visual Studio ships one: run the same two commands
  from a *Developer PowerShell for VS* (which sets `VCPKG_ROOT`), and CMake
  installs [`vcpkg.json`](vcpkg.json)'s libraries into the build folder on the
  first configure (a few minutes, once). They are linked statically
  (`x64-windows-static`), so the executable needs no DLLs.
- **Linux** - `sudo apt install libwebsockets-dev libssl-dev zlib1g-dev`, then
  the same two commands.

`-D BBC_SC=OFF` leaves BACnet/SC out on purpose, even when the libraries are
there.

## Run

```bash
# Linux / macOS
./build/BACnetExampleBBC

# Windows
.\build\Release\BACnetExampleBBC.exe
```

Expected output:

```
BACnet B-BC (Building Controller) Example - C++ v1.3.1
CAS BACnet Stack version: 6.0.23.0
Common helper (common/) version: 3.7.0
FYI: Data link: BACnet/IP (Network Port 1). Run with --help for the others.
FYI: Listening for BACnet/IP on UDP port 47808 (Network Port 1).
TX 21 bytes to 192.168.3.255:47808 (broadcast) (Network Port 1) - Unconfirmed: I-Am
TX 8 bytes to 192.168.3.255:47808 (broadcast) (Network Port 1) - Unconfirmed: Who-Is
FYI: Device 389005 ("Chipkin Example B-BC") ready. Vendor ID 389. Press 'h' for help.
```

The `TX` lines are the start-up I-Am the device broadcasts to announce itself, and
its Who-Is, to
the **local subnet broadcast** address (computed from the Network Port's
interface). As clients talk to the device you'll see `RX ... bytes from ...`
and `TX ... bytes to ...` lines showing the traffic.

The device listens on UDP **47808** (BACnet/IP). Allow that port through your
firewall. To use a different port, pass `--port` (see below). For the other
data links see [Data links](#data-links).

> **A few red `Error:` lines at start-up are expected and are not your bug** -
> it is the stack's own debug logging of the device hearing its own broadcast
> I-Am. [TUTORIAL.md](TUTORIAL.md#troubleshooting) explains it. More: [Troubleshooting](https://bacnetstack.com/documentation/getting-started/troubleshooting/)
> and [debug logging](https://bacnetstack.com/documentation/using-the-stack/debug-logging/)
> on bacnetstack.com.

### Command-line options

| Option | Default | Meaning |
|--------|---------|---------|
| `--datalink <name>` | `ipv4` | `ipv4` (BACnet/IP), `ipv6` (BACnet/IPv6), `mstp` (MS/TP) or `sc` (BACnet/SC). |
| `--deviceID <n>` | `389005` | The device's BACnet instance number (BACnet requires this to be configurable). |
| `--deviceName <text>` | `Chipkin Example B-BC` | The Device object's `Object_Name`, 1..255 bytes, no control characters. It must be unique across the BACnet internetwork, so give every unit its own (BACnet requires it to be configurable, like the instance). An invalid value prints a warning and keeps the default. |
| `--dcc-password <text>` | `""` (none) | The DeviceCommunicationControl and ReinitializeDevice password. With none, any client can silence or restart the device, and it warns at start-up. It crosses the wire in plaintext. |
| `--port <n>` | `47808` | `ipv4`, `ipv6`: the UDP port. |
| `--interface <index>` | every interface | `ipv6`: join the multicast group on this interface only, and take the IPv6 address from it. |
| `--mstp-port <name>` | (required) | `mstp`: the RS-485 adapter's serial port - `COM3`, `/dev/ttyUSB0`. |
| `--mstp-baud <n>` | `38400` | `mstp`: 9600, 19200, 38400, 57600, 76800 or 115200 (76800 only on Windows, or where termios has `B76800`). |
| `--mstp-mac <n>` | `1` | `mstp`: this station's address, 0..127, unique on the segment. |
| `--mstp-max-master <n>` | `127` | `mstp`: the highest station address polled for a new master. |
| `--mstp-max-info-frames <n>` | `1` | `mstp`: frames sent per token. |
| `--sc-hub <uri>` | (required) | `sc`: the primary hub, `wss://host:port`, at most 255 characters. |
| `--sc-failover-hub <uri>` | none | `sc`: the failover hub. |
| `--sc-cert-dir <dir>` | `./certs` | `sc`: this device's certificates and private key. |
| `--import-cari <zip>` | - | `sc`: install a Certificate Authority's CARI response into `--sc-cert-dir`, then exit. |
| `--xml` | off | Print every frame as XML instead of one line. |
| `--help`, `-h` | - | Show usage (every option) and exit. |
| `--version` | - | Print the example, stack, and `common/` helper versions, then exit. |

An option for a data link that is not the one chosen (say `--mstp-baud` with
`--datalink ipv4`) is an error, not silently ignored.

### Interactive commands

While the example runs, these keys are available:

| Key | Action |
|-----|--------|
| `h` | Show the version information and this command list. |
| `q` | Quit. |
| up arrow | Increase Analog Input 1 (`Bronze`) by 1.1. |
| down arrow | Decrease Analog Input 1 (`Bronze`) by 1.1. |
| `s` | Add a Weekly_Schedule transition for Schedule 1 (`Saffron`) right now, so it can be observed without waiting for the wall clock. |
| `m` | `--datalink mstp`: print the MS/TP counters (frames, tokens, errors, whether the station is in the token ring). |

### Data links

The device runs on **one data link at a time**, chosen with `--datalink`.
Everything above it - the objects, the services, the alarms, the schedule -
is the same on all four. Each data link has its **own** Network Port object
instance, and the device has only the active one's: a client that remembers
"Network Port 1 is the BACnet/IP port" never finds an MS/TP port there after
a restart. More: [Data links](https://bacnetstack.com/documentation/data-links/overview/)
on bacnetstack.com.

| `--datalink` | Network Port | Network_Type | Address the device uses |
|---|---|---|---|
| `ipv4` (default) | 1 "Vermilion" | ipv4 (5) | the host's IPv4 address and `--port` |
| `ipv6` | 2 "Cerulean" | ipv6 (9) | the host's IPv6 address and `--port`; the 3-octet VMAC is the device instance |
| `mstp` | 3 "Amber" | mstp (2) | `--mstp-mac` on the RS-485 segment |
| `sc` | 4 "Teal" | secure-connect (11) | a 6-octet VMAC the stack picks; every message goes through the hub |

Reading the peer device (section 9, DS-RP-A / DS-RPM-A) works on `ipv4` and
`ipv6` only: its replies are decoded on the UDP receive path, which MS/TP
and BACnet/SC do not go through here (see [TODO.md](TODO.md)). The rest of
the profile is the same on every data link.

#### BACnet/IP (`--datalink ipv4`)

The default. More: [BACnet/IP](https://bacnetstack.com/documentation/data-links/bacnet-ip/) on
bacnetstack.com.

A broadcast the stack sends without a destination address (the I-Am that
answers a Who-Is, an I-Have, a network layer message) goes to the local subnet
broadcast address, and also unicast to the last client heard from a
UDP port other than the example's own, so a tool on the same computer on
another port hears the answer. Other broadcasts, such as an alarm sent as an
UnconfirmedEventNotification, go to the subnet broadcast address only.

#### BACnet/IPv6 (`--datalink ipv6`)

```bash
BACnetExampleBBC --datalink ipv6                    # multicast group on every interface
BACnetExampleBBC --datalink ipv6 --interface 12     # one interface (ipconfig: the %12)
```

Network Port 2 reports the interface's address (`IPv6_Address`, a global one
when there is one; on Windows never a temporary or deprecated one - give
`--interface` when the host has virtual adapters such as Hyper-V or WSL), `IPv6_Prefix_Length`, `IPv6_Default_Gateway`,
`IPv6_DNS_Server` and `BACnet_IPv6_UDP_Port`; broadcasts go to the multicast
group FF02::BAC0 - the start-up I-Am and Who-Is too, as Original-Broadcast-NPDUs.
The example configures no BBMD or foreign-device registration; a client can, through
Network Port 2, but as a BBMD it would not pass its peers' broadcasts on.
[ipv6/README.md](ipv6/README.md) has the details and `tests/ipv6_probe.py`, a
BACnet/IPv6 client in plain Python to check it from outside. More:
[BACnet/IPv6](https://bacnetstack.com/documentation/data-links/bacnet-ipv6/) on bacnetstack.com.

#### MS/TP (`--datalink mstp`)

```bash
BACnetExampleBBC --datalink mstp --mstp-port COM3 --mstp-baud 38400 --mstp-mac 12
BACnetExampleBBC --datalink mstp --mstp-port /dev/ttyUSB0 --mstp-mac 12
```

The stack runs MS/TP itself - the token, Poll For Master, the frame timers -
and the example only moves bytes between it and the serial port
([`mstp/MstpDataLink.cpp`](mstp/MstpDataLink.cpp), on
[`common/SimpleSerial`](common/SimpleSerial.h)). A USB-to-RS-485 adapter that
switches its driver itself is all the hardware it needs. More:
[MS/TP wiring](https://bacnetstack.com/documentation/data-links/bacnet-mstp/wiring/) on bacnetstack.com.

- Every station on the segment must use the **same baud rate**, and a **MAC
  address no other station uses**. The device reports both on Network Port 3
  (`Link_Speed`, `MAC_Address`) with `Max_Master` and `Max_Info_Frames`.
  `Max_Master` and `Max_Info_Frames` are writable; like every Network Port
  setting the write is *pending* until ReinitializeDevice `ACTIVATE_CHANGES`.
- The start-up I-Am and Who-Is go out once the station has joined the token
  ring. The Who-Is is global, so devices behind an MS/TP to BACnet/IP router
  answer too.
- The `m` key prints the engine's counters. They are also printed when the
  station joins or leaves the token ring, a minute after it joins, and every
  10 s while it has not found the ring. Frames received but no token
  usually means a wrong baud rate; nothing received at all, wiring (swap A/B).
- The largest APDU on MS/TP is 480 octets, so the Device's
  `Max_APDU_Length_Accepted` reads 480 in this mode.
- On Linux, 76800 baud needs a serial driver and C library that define
  `B76800`; where they do not, `--mstp-baud 76800` is refused at start-up
  and `--help` leaves it out.
- The RS-485 driver is not switched by the example: USB-to-RS-485 adapters
  switch it themselves. An adapter that needs RTS to enable its driver needs
  a `TransmitEnable` callback (`BACnetStack_RegisterCallbackMSTPTransmitEnable`
  in the stack's header) that this example does not register.
- A write is "sent" when the serial driver says so. For a USB adapter that is
  when the USB transfer completes, which can be slightly before the last stop
  bit leaves the adapter (see [TODO.md](TODO.md)).

#### BACnet/SC (`--datalink sc`)

The device is a BACnet/SC **node**: it opens a TLS WebSocket to a **hub**
(`--sc-hub`, and optionally `--sc-failover-hub`) and every message goes
through it. It needs a certificate signed by a Certificate Authority the hub
trusts, which it gets the way the B-SCHUB example's hub does - a CARI
request and response (135-2024 Annex AA.2):

1. **First start** - no certificate yet. The device makes a private key and a
   certificate signing request, writes `certs/node-cari-request.zip`, prints
   what to do next and stops:

   ```bash
   BACnetExampleBBC --datalink sc --sc-hub wss://192.168.1.20:4443
   ```

2. **Sign it** - send the zip to your Certificate Authority (the Chipkin
   BACnet SC Certificate Authority, BACnet International's BACCARI, or your
   own). To try it on a bench, `tools/sign_cari_request.py` plays a TEST CA
   with the B-SCHUB example's demo CA (its key is public - test networks
   only):

   ```bash
   python tools/sign_cari_request.py certs/node-cari-request.zip \
       --ca-cert ../BACnetProfileExample-B-SCHUB-CPP/certs/ca/ca-cert.pem \
       --ca-key  ../BACnetProfileExample-B-SCHUB-CPP/certs/ca/ca-key.pem \
       --out node-cari-response.zip
   ```

3. **Import the response**, then start again:

   ```bash
   BACnetExampleBBC --datalink sc --import-cari node-cari-response.zip
   BACnetExampleBBC --datalink sc --sc-hub wss://192.168.1.20:4443
   ```

Network Port 4 then reports the connection: `SC_Primary_Hub_Connection_Status`
reads `connected` once the hub has accepted the device, and the I-Am and
Who-Is go out through the hub. The certificates are also File objects 2 to 5
(the operational certificate, two issuer certificates and the signing
request), so a client can replace them over BACnet: AtomicWriteFile the new
certificate, then ReinitializeDevice `ACTIVATE_CHANGES` - the example checks
the new set before using it and refuses one that would leave it unable to
connect. Network Port Command `GENERATE_CSR_FILE` makes a new key and request.

Keep `--sc-cert-dir` private: it holds the device's private key. The hub's
host name is not checked against its certificate (an IP-addressed hub on a
bench rarely has one that matches), but its certificate chain is. More:
[BACnet/SC certificates](https://bacnetstack.com/documentation/data-links/bacnet-sc/certificates/)
on bacnetstack.com.

## Verify

With the
[CAS BACnet Explorer](https://store.chipkin.com/products/tools/cas-bacnet-explorer)
or any BACnet client:

1. **Discover** - Who-Is -> I-Am from `389005` (vendor `389`). *Wire Test.*
2. **Object model** - fifteen objects incl. Analog Value "Diamond", Notification
   Class "Crimson", Schedule "Saffron", Calendar "Cream", File "Ivory", Trend Log
   "Lilac" and Trend Log Multiple "Magenta". `Object_List` lists them all;
   `Protocol_Revision` = 30. *Wire Test.*
3. **Command an output** - WriteProperty Analog Output 1 (Chartreuse)
   `Present_Value` at a priority; read it back and its `Priority_Array`; write
   NULL at the same priority and it returns to `Relinquish_Default`.
4. **Read a peer, and alarm on it** - run any BACnet device at instance
   389002 with an Analog Input 1 on the same subnet (or the Python peer in
   `tests/bc_setup.py`). Diamond follows its `Present_Value`; drive it above
   `90` and Diamond's `Event_State` goes `high-limit` and the EventNotification
   arrives; back to `50` returns it to `normal`. Stop the peer and Diamond's
   `Reliability` goes `communication-failure` within about 3 s. *Wire Test
   (`controller_test.py`, `failure_mode_test.py`), except the EventNotification
   itself.*
5. **Acknowledge / redirect (AE-ACK-B / AE-CRL-B)** - AcknowledgeAlarm for
   Diamond; GetEventInformation; WriteProperty Crimson's `Recipient_List` with
   a new destination and confirm the next alarm goes there.
6. **Trend (T-VMT-I-B / T-ATR-B)** - wait a few seconds, then ReadRange
   Magenta's `Log_Buffer`; confirm `Record_Count` climbs and records decode.
   Lilac's `Record_Count` climbs too. *Wire Test (`trend_retrieval_test.py`).*
7. **Backup and restore (DM-BR-B)** - ReinitializeDevice STARTBACKUP,
   AtomicReadFile of Ivory, ENDBACKUP; then STARTRESTORE, AtomicWriteFile,
   ENDRESTORE - each is acknowledged and Ivory reads back the restored content.
   Its `Modification_Date` is the time of the last write, and a WriteProperty of
   `File_Size` truncates or extends it. *Wire Test (`file_test.py`) for the
   file itself; the backup/restore sequence by hand.*
8. **Device management** - DeviceCommunicationControl `disable-initiation` /
   `enable`; ReinitializeDevice `WARMSTART`; TimeSynchronization - each
   accepted. *Wire Test (`time_sync_test.py`) for the time sync.*

For a property-by-property review against the conformance statement, see
[TUTORIAL.md](TUTORIAL.md).

## Wire Tests

The **Wire Tests** are the checks above, automated: Python scripts that start the
example and act as a BACnet client, talking to it over BACnet/IP (UDP) from
outside, as a real controller would. Several also play the peer device 389002.

- `tests/discovery_test.py` - steps 1 and 2 above, the way a client discovers a
  device: Who-Is, `Object_List`, then every object's `Property_List` and a
  ReadProperty of every listed property; every read must return a value (the
  Trend Logs' `Log_Buffer` must instead be refused - it is ReadRange only).
  Python 3 standard library only.
- `tests/configuration_test.py` - the Device's identity is configurable at
  start-up: with `--deviceID` and `--deviceName`, Who-Is, ReadProperty
  `Object_Name` and Who-Has by name all see the configured instance and name; a
  WriteProperty of `Object_Name` is refused; an empty or 256-byte name keeps the
  default with a warning, a 255-byte one is kept whole; `--help` lists exactly
  the options the example reads. Python 3 standard library only.
- `tests/dcc_test.py` - started with `--dcc-password`: DeviceCommunicationControl
  and ReinitializeDevice with a wrong or no password are refused (SECURITY /
  PASSWORD_FAILURE); `disable-initiation` with the right one is accepted and the
  device still answers; `enable` restores it. Without `--dcc-password`, no
  password is required. Python 3 standard library only.
- `tests/time_sync_test.py` - TimeSynchronization and UTCTimeSynchronization set
  the device clock: `Local_Date` / `Local_Time` follow, and with them Calendar 1
  and Schedule 1 (DM-TS-B, DM-UTC-B). Python 3 standard library only.
- `tests/trend_retrieval_test.py` - T-ATR-B: Trend Log 1 sends a BUFFER_READY
  event notification (notify type EVENT, Notification Class 1) after 30 new
  records, and `Last_Notify_Record` / `Records_Since_Notification` follow.
  Python 3 standard library only.
- `tests/trend_log_write_test.py` - which Trend Log properties a client can write:
  `Enable`, `Record_Count` (0 clears the buffer) and `Log_Interval` are accepted
  on Trend Log 1 and Trend Log Multiple 1; `Stop_When_Full`, `Buffer_Size` and
  `Total_Record_Count` are refused (write-access-denied) and unchanged. Python 3
  standard library only.
- `tests/file_test.py` - File 1 "Ivory": AtomicWriteFile changes its data,
  `File_Size` and `Modification_Date` (on the device clock); a WriteProperty of
  `File_Size` truncates it, extends it with zero octets, or (0) empties it, and
  is a modification too; more than the device holds is refused. Python 3
  standard library only.
- `tests/rpm_fallback_test.py` - DS-RPM-A: against a peer that rejects
  ReadPropertyMultiple as an unrecognized service, the controller polls with
  ReadProperty only and the reading stays reliable. Python 3 standard library
  only.
- `tests/controller_test.py` - **what a B-BC is for.** A Python peer
  (device 389002) has a humidity sensor; the test checks the controller reads
  it with ReadProperty and ReadPropertyMultiple, Diamond follows it, alarms on
  it, holds its last value while the peer flags its sensor faulty, and that
  Schedule 1 writes the peer's Analog Output 1 although the peer arrived after
  start-up. Python 3 standard library only.
- `tests/failure_mode_test.py` - **when it fails.** The peer goes silent:
  Diamond reports `communication-failure` and `FAULT`, keeps its last good
  value, the controller keeps trying, and it recovers when the peer answers
  again.
- `tests/sched_e_b_remote_peer.py` - plays peer device 389002 and checks that
  Schedule 1 writes its Analog Output 1 (SCHED-E-B, DS-WP-A).
- `tests/calendar_reference_check.py` - adds today to Calendar 1's `Date_List`
  and checks Cream -> Saffron -> Chartreuse, then restores it.

The last two use bacpypes3 (`pip install -r tests/requirements.txt`).
`tests/run_wire_tests.py` runs all twelve, starting a fresh device for each:

```bash
python3 tests/run_wire_tests.py --exe build/BACnetExampleBBC          # Linux/macOS
python tests\run_wire_tests.py --exe build\Release\BACnetExampleBBC.exe   # Windows
```

It ends with `ALL WIRE TESTS PASSED` (exit 0). CI runs it on Linux after the
smoke test. [tests/README.md](tests/README.md) says what each check proves.

## The BACnet profile example series

<!-- PROFILE-TABLE:BEGIN (the same table is in every example repository: change them all together) -->
There is one example repository per standardized device profile in ASHRAE 135-2024 Annex L. An example marked ⛔ is blocked: the stack cannot yet perform that profile's function through its public API, and the example's README says what it does today. Pick the profile your device claims, then the language you build in. "Ask" means the example hasn't been built yet for that language - [contact Chipkin](https://store.chipkin.com/contact-us) if you need one.

### Controllers (Annex L.4)

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-SS**](https://bacnetstack.com/documentation/profiles/b-ss/) Smart Sensor | [B-SS-CPP](https://github.com/chipkin/BACnetProfileExample-B-SS-CPP) | [B-SS-Node](https://github.com/chipkin/BACnetProfileExample-B-SS-Node) | [B-SS-CS](https://github.com/chipkin/BACnetProfileExample-B-SS-CS) | [B-SS-Rust](https://github.com/chipkin/BACnetProfileExample-B-SS-Rust) | [B-SS-Python](https://github.com/chipkin/BACnetProfileExample-B-SS-Python) | [B-SS-Go](https://github.com/chipkin/BACnetProfileExample-B-SS-Go) |
| [**B-SA**](https://bacnetstack.com/documentation/profiles/b-sa/) Smart Actuator | [B-SA-CPP](https://github.com/chipkin/BACnetProfileExample-B-SA-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-ASC**](https://bacnetstack.com/documentation/profiles/b-asc/) Application Specific Controller | [B-ASC-CPP](https://github.com/chipkin/BACnetProfileExample-B-ASC-CPP) | [B-ASC-Node](https://github.com/chipkin/BACnetProfileExample-B-ASC-Node) | Ask | Ask | Ask | Ask |
| [**B-AAC**](https://bacnetstack.com/documentation/profiles/b-aac/) Advanced Application Controller | [B-AAC-CPP](https://github.com/chipkin/BACnetProfileExample-B-AAC-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-BC**](https://bacnetstack.com/documentation/profiles/b-bc/) Building Controller | [B-BC-CPP](https://github.com/chipkin/BACnetProfileExample-B-BC-CPP) | Ask | Ask | Ask | Ask | Ask |

### Life safety controllers (Annex L.5)

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-LSC**](https://bacnetstack.com/documentation/profiles/b-lsc/) Life Safety Controller | [B-LSC-CPP](https://github.com/chipkin/BACnetProfileExample-B-LSC-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-ALSC**](https://bacnetstack.com/documentation/profiles/b-alsc/) Advanced Life Safety Controller | [B-ALSC-CPP](https://github.com/chipkin/BACnetProfileExample-B-ALSC-CPP) | Ask | Ask | Ask | Ask | Ask |

### Access control controllers (Annex L.6)

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-ACC**](https://bacnetstack.com/documentation/profiles/b-acc/) Access Control Controller | [B-ACC-CPP](https://github.com/chipkin/BACnetProfileExample-B-ACC-CPP) ⛔ blocked on stack #2150, #2044 | Ask | Ask | Ask | Ask | Ask |
| [**B-AACC**](https://bacnetstack.com/documentation/profiles/b-aacc/) Advanced Access Control Controller | [B-AACC-CPP](https://github.com/chipkin/BACnetProfileExample-B-AACC-CPP) ⛔ blocked on stack #2150, #2044 | Ask | Ask | Ask | Ask | Ask |

### Lighting controllers (Annex L.11)

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-LD**](https://bacnetstack.com/documentation/profiles/b-ld/) Lighting Device | [B-LD-CPP](https://github.com/chipkin/BACnetProfileExample-B-LD-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-LS**](https://bacnetstack.com/documentation/profiles/b-ls/) Lighting Supervisor | [B-LS-CPP](https://github.com/chipkin/BACnetProfileExample-B-LS-CPP) | Ask | Ask | Ask | Ask | Ask |

### Elevator controllers (Annex L.13)

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-EM**](https://bacnetstack.com/documentation/profiles/b-em/) Elevator Monitor | [B-EM-CPP](https://github.com/chipkin/BACnetProfileExample-B-EM-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-EC**](https://bacnetstack.com/documentation/profiles/b-ec/) Elevator Controller | [B-EC-CPP](https://github.com/chipkin/BACnetProfileExample-B-EC-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-AEC**](https://bacnetstack.com/documentation/profiles/b-aec/) Advanced Elevator Controller | [B-AEC-CPP](https://github.com/chipkin/BACnetProfileExample-B-AEC-CPP) | Ask | Ask | Ask | Ask | Ask |

### Authentication and authorization (Annex L.14)

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-AS**](https://bacnetstack.com/documentation/profiles/b-as/) Authorization Server | [B-AS-CPP](https://github.com/chipkin/BACnetProfileExample-B-AS-CPP) ⛔ blocked on stack #2043 | Ask | Ask | Ask | Ask | Ask |

### Miscellaneous (Annex L.7, combinable with any one family)

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-BBMD**](https://bacnetstack.com/documentation/profiles/b-bbmd/) Broadcast Management Device | [B-BBMD-CPP](https://github.com/chipkin/BACnetProfileExample-B-BBMD-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-ACDC**](https://bacnetstack.com/documentation/profiles/b-acdc/) Access Control Door Controller | [B-ACDC-CPP](https://github.com/chipkin/BACnetProfileExample-B-ACDC-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-ACCR**](https://bacnetstack.com/documentation/profiles/b-accr/) Access Control Credential Reader | [B-ACCR-CPP](https://github.com/chipkin/BACnetProfileExample-B-ACCR-CPP) ⛔ blocked on stack #3934 | Ask | Ask | Ask | Ask | Ask |
| [**B-RTR**](https://bacnetstack.com/documentation/profiles/b-rtr/) Router | [B-RTR-CPP](https://github.com/chipkin/BACnetProfileExample-B-RTR-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-GW**](https://bacnetstack.com/documentation/profiles/b-gw/) Gateway | [B-GW-CPP](https://github.com/chipkin/BACnetProfileExample-B-GW-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-DAP**](https://bacnetstack.com/documentation/profiles/b-dap/) Device Address Proxy | [B-DAP-CPP](https://github.com/chipkin/BACnetProfileExample-B-DAP-CPP) ⛔ blocked on stack #2032 | Ask | Ask | Ask | Ask | Ask |
| [**B-SCHUB**](https://bacnetstack.com/documentation/profiles/b-schub/) BACnet/SC Hub | [B-SCHUB-CPP](https://github.com/chipkin/BACnetProfileExample-B-SCHUB-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-GENERAL**](https://bacnetstack.com/documentation/profiles/b-general/) General device (Annex L.8) | *(satisfied by every example above)* | — | — | — | — | — |

### Operator interfaces and workstations (Annex L.1–L.3, L.9–L.10, L.12)

Client-side profiles.

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-OD**](https://bacnetstack.com/documentation/profiles/b-od/) Operator Display | [B-OD-CPP](https://github.com/chipkin/BACnetProfileExample-B-OD-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-OWS**](https://bacnetstack.com/documentation/profiles/b-ows/) Operator Workstation | planned | — | — | — | — | — |
| [**B-AWS**](https://bacnetstack.com/documentation/profiles/b-aws/) Advanced Operator Workstation | planned | — | — | — | — | — |
| [**B-XAWS**](https://bacnetstack.com/documentation/profiles/b-xaws/) Extended Advanced Operator Workstation | planned | — | — | — | — | — |
| [**B-LSAP**](https://bacnetstack.com/documentation/profiles/b-lsap/) Life Safety Annunciator Panel | planned | — | — | — | — | — |
| [**B-LSWS**](https://bacnetstack.com/documentation/profiles/b-lsws/) Life Safety Workstation | planned | — | — | — | — | — |
| [**B-ALSWS**](https://bacnetstack.com/documentation/profiles/b-alsws/) Advanced Life Safety Workstation | planned | — | — | — | — | — |
| [**B-ACSD**](https://bacnetstack.com/documentation/profiles/b-acsd/) Access Control Security Display | planned | — | — | — | — | — |
| [**B-ACWS**](https://bacnetstack.com/documentation/profiles/b-acws/) Access Control Workstation | planned | — | — | — | — | — |
| [**B-AACWS**](https://bacnetstack.com/documentation/profiles/b-aacws/) Advanced Access Control Workstation | planned | — | — | — | — | — |
| [**B-LOD**](https://bacnetstack.com/documentation/profiles/b-lod/) Lighting Operator Display | planned | — | — | — | — | — |
| [**B-ALWS**](https://bacnetstack.com/documentation/profiles/b-alws/) Advanced Lighting Workstation | planned | — | — | — | — | — |
| [**B-LCS**](https://bacnetstack.com/documentation/profiles/b-lcs/) Lighting Control Station | planned | — | — | — | — | — |
| [**B-ALCS**](https://bacnetstack.com/documentation/profiles/b-alcs/) Advanced Lighting Control Station | planned | — | — | — | — | — |
| [**B-ED**](https://bacnetstack.com/documentation/profiles/b-ed/) Elevator Display | planned | — | — | — | — | — |
| [**B-EWS**](https://bacnetstack.com/documentation/profiles/b-ews/) Elevator Workstation | planned | — | — | — | — | — |
| [**B-AEWS**](https://bacnetstack.com/documentation/profiles/b-aews/) Advanced Elevator Workstation | planned | — | — | — | — | — |

⛔ = Blocked Example (blocked on the named stack gap). "Ask" = not yet built for that language; contact Chipkin if you need it. Profile definitions: ANSI/ASHRAE 135-2024 Annex L, and each profile's page on <https://bacnetstack.com/profiles/>. BIBB definitions: Annex K. Get the stack: <https://store.chipkin.com/services/stacks/bacnet-stack>.
<!-- PROFILE-TABLE:END -->

## References

- **ANSI/ASHRAE Standard 135** (BACnet) - the protocol standard. Object model
  (Clause 12), alarming/events (Clause 13), trending (Clause 12.25/12.29),
  services (Clause 15/16), device profiles (Annex L).
- **What is BACnet?** - the BACnet primer:
  <https://bacnetstack.com/documentation/getting-started/bacnet-primer/>.
- **CAS BACnet Stack documentation** - <https://bacnetstack.com/documentation/>.
- **CAS BACnet Stack** - product page:
  <https://store.chipkin.com/services/stacks/bacnet-stack>.
- **CAS BACnet Explorer** - client for testing this device:
  <https://store.chipkin.com/products/tools/cas-bacnet-explorer>.
- **Shared helper used by this example** - [`common/README.md`](common/README.md).

See also [TUTORIAL.md](TUTORIAL.md), [docs/PICS.md](docs/PICS.md),
[CHANGELOG.md](CHANGELOG.md) and [TODO.md](TODO.md) (known gaps).
