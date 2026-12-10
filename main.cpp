// SPDX-License-Identifier: CC0-1.0
// Public-domain example code (CC0) - see LICENSE. The CAS BACnet Stack itself is
// a separate, commercially licensed product and is not covered by CC0.
// =============================================================================
// BACnet Profile Example - B-BC (BACnet Building Controller) - C++
//
// This example implements the BACnet "B-BC" (Building Controller, ANSI/ASHRAE
// 135, Annex L.4.1) device profile: a controller that reads other devices,
// acts on what it reads, and writes to them. It has commandable outputs,
// DeviceCommunicationControl, intrinsic alarming with a writable recipient
// list, time synchronisation, ReinitializeDevice, backup and restore, a
// Schedule that also writes to another device, and trending (Trend Log, Trend
// Log Multiple and ReadRange).
//
// A B-BC must support:
//
//     DS-RP-A,B, DS-RPM-A,B - ReadProperty (+ initiate) + ReadPropertyMultiple
//                             (+ initiate) - the A sides poll a peer device's
//                             humidity sensor into Analog Value 1 (section 9),
//     DS-WP-A,B, DS-WPM-B   - WriteProperty (+ initiate) + WritePropertyMultiple,
//     AE-N-I-B              - generate intrinsic alarm/event notifications,
//     AE-ACK-B              - accept AcknowledgeAlarm,
//     AE-INFO-B             - answer GetEventInformation,
//     AE-CRL-B              - configurable, writable event-recipient list,
//     SCHED-E-B             - a Schedule that drives a write, including to a
//                             remote device's object (external scheduling),
//     T-VMT-I-B, T-ATR-B    - Trend Log + Trend Log Multiple, polled logging,
//                             and ReadRange to retrieve the logged records,
//     DM-DDB-A,B, DM-DOB-B  - Who-Is/I-Am (answer + initiate), Who-Has/I-Have,
//     DM-DCC-B              - DeviceCommunicationControl,
//     DM-TS-B / DM-UTC-B    - TimeSynchronization / UTCTimeSynchronization,
//     DM-RD-B               - ReinitializeDevice,
//     DM-BR-B               - Backup and Restore (AtomicReadFile/WriteFile
//                             against a File object, driven by ReinitializeDevice).
//
// Deliberately OMITTED: AE-ESUM-B (GetAlarmSummary) is not required at or above
// Protocol_Revision 13, so it is not implemented here.
//
// Known stack gaps this example works around are listed in TODO.md.
//
// The device has three read-only inputs, three commandable outputs, the
// alarm-capable Analog Value and its Notification Class, a Schedule and a
// Calendar, a Network Port, a File object (backup/restore), a Trend Log and a
// Trend Log Multiple. Each object has a colour name (the convention shared
// across this example series):
//
//     Device 389005            "Chipkin Example B-BC"     (instance configurable with --deviceID,
//                                                          Object_Name with --deviceName)
//     Analog Input  1          "Bronze"      (REAL, degrees Celsius; read-only)
//     Binary Input  1          "Emerald"     (active / inactive; read-only)
//     Multi-State Input 1      "Hot Pink"    (state 1..3; read-only)
//     Analog Output 1          "Chartreuse"  (REAL setpoint; WRITABLE, commandable)
//     Binary Output 1          "Fuchsia"     (active / inactive; WRITABLE, commandable)
//     Multi-State Output 1     "Indigo"      (state 1..3; WRITABLE, commandable)
//     Analog Value 1           "Diamond"     (REAL, read from the peer's Analog Input 1;
//                                              intrinsic OutOfRange alarm; Reliability)
//     Notification Class 1     "Crimson"     (routes Diamond's alarms; Recipient_List WRITABLE)
//     Network Port 1           "Vermilion"   (the BACnet/IP port - required; --datalink ipv4)
//       or Network Port 2      "Cerulean"    (BACnet/IPv6, --datalink ipv6)
//       or Network Port 3      "Amber"       (MS/TP, --datalink mstp)
//       or Network Port 4      "Teal"        (BACnet/SC, --datalink sc; plus the
//                                              certificate Files 2-5)
//          ONE data link runs at a time - see section 2.
//     Schedule 1               "Saffron"     (drives Chartreuse on a weekly + exception basis,
//                                              and a remote peer object - SCHED-E-B)
//     Calendar 1               "Cream"       (stack-held Date_List: every December 25;
//                                              Date_List WRITABLE; drives Saffron's exception)
//     File 1                   "Ivory"       (backup/restore payload - DM-BR-B)
//     Trend Log 1              "Lilac"       (polled log of Analog Input 1 "Bronze")
//     Trend Log Multiple 1     "Magenta"     (polled log of several points)
//
// Output objects are COMMANDABLE: their Present_Value is driven by a 16-slot
// BACnet Priority_Array. A WriteProperty(Present_Value, value, priority) sets a
// slot; writing NULL relinquishes it; the stack reports the highest-priority
// non-null slot (or Relinquish_Default) as the effective Present_Value.
//
// ALARMING: Analog Value 1 ("Diamond") has an intrinsic OutOfRange event algorithm
// with a low/high limit. When its Present_Value crosses a limit, the stack sends an
// UnconfirmedEventNotification to the recipients of Notification Class 1 ("Crimson")
// (unconfirmed + broadcast by default - see the recipient note in main).
// Diamond's value is READ from another device (peer 389002's Analog Input 1, see
// section 9), so the alarm fires when the PEER's reading leaves the limits; if
// the peer goes silent, Diamond's Reliability says so (communication-failure).
//
// To be a conformant BACnet device (Protocol_Revision 30) each object must
// expose its full set of REQUIRED properties. Most are generated by the stack
// (Object_Identifier, Object_Type, Status_Flags, Object_List, Protocol_*).
// Event_State is subtle here: for the objects with NO alarming it just reads its
// datatype default of normal(0) (correct by coincidence, not computed). But this
// example ARMS an intrinsic OutOfRange algorithm on the Analog Value "Diamond"
// below, and for that object the stack genuinely COMPUTES Event_State from the
// algorithm (normal / high-limit / low-limit). The handful that the application
// must supply are served by the Get*Property callbacks below, and a few are
// turned on with SetPropertyEnabled.
//
// Interactive keys (handled by the shared helper): h = help, q = quit,
// up/down = nudge Analog Input 1 by +/-1.1, s = advance Schedule 1 ("Saffron")
// with a Weekly_Schedule transition for right now. To fire an alarm, drive the
// peer's Analog Input 1 above 90 or below 10; m = MS/TP counters (--datalink
// mstp). Command line: --datalink ipv4|ipv6|mstp|sc, --port <n>, --deviceID <n>,
// --deviceName <text>, --dcc-password <text>, --xml and each data link's own
// options - run with --help for the list (command_line.cpp).
//
// Most of the plumbing (keyboard, frame logging, time) lives in
// common/CASExampleHelper so this file can stay focused on the BACnet logic. The
// data link is the exception: this example owns its UDP socket, so it can read
// the answers to its own ReadProperty requests (section 9), and it drives the
// MS/TP and BACnet/SC data links itself (mstp/, sc/).
// =============================================================================

#include "CASExampleHelper.h"
#include "CASBACnetStackExampleConstants.h"
#include "SimpleUDP.h"   // --datalink ipv4: this example owns its BACnet/IP socket - see section 9
#include "SimpleUDP6.h"  // --datalink ipv6: ... and its BACnet/IPv6 socket
#include "command_line.h"            // --datalink and every other option (command_line.cpp)
#include "ipv6/LocalIPv6Address.h"   // the host's IPv6 address, for the IPv6 Network Port
#include "mstp/MstpDataLink.h"       // --datalink mstp: the stack's MS/TP engine on a serial port
#ifdef BBC_WITH_SC
#include "sc/ScNode.h"               // --datalink sc: BACnet/SC node (built when libwebsockets is found)
#endif
#include "CASBACnetStackAdapter.h" // the CAS BACnet Stack C API (BACnetStack_*); call
                                    // LoadBACnetFunctions() before any BACnetStack_* call -
                                    // see the top of main() below.

#include <chrono>  // std::chrono::steady_clock - the peer's poll and comms-loss timers (section 9)
#include <stdio.h>
#include <string.h>
#include <string>
#include <time.h> // time(), localtime_[sr]() - the device clock, and the schedule demo key (HandleKey)

#if defined(_WIN32)
#include <windows.h> // Sleep()
#include <mmsystem.h> // timeBeginPeriod() - 1 ms sleeps for MS/TP (winmm)
#else
#include <unistd.h>  // usleep()
#endif

using namespace CASBACnetStackExampleConstants;

// -----------------------------------------------------------------------------
// 1. Configuration: the device's identity, its objects and their values
// -----------------------------------------------------------------------------
static const char* APP_NAME = "BACnet B-BC (Building Controller) Example - C++";
static const char* APP_VERSION = "1.4.0\";

// The device instance. BACnet requires this to be configurable, so it defaults
// to 389005 and can be overridden on the command line with --deviceID. Keep it
// configurable in your product: it must be unique across the internetwork.
static uint32_t g_deviceInstance = 389005;

// ---- Device identity: CHANGE ALL OF THIS BEFORE YOU SHIP --------------------
// Everything in this block is read by clients and shown to the operator in every
// discovery tool on the network. Left as-is, your product will appear on a real
// site announcing itself as a Chipkin demo. None of it is cosmetic:
// Object_Name must be unique across the BACnet internetwork, and Model_Name /
// Vendor_Identifier are what a building operator uses to identify your device.
//
// This block is the ship checklist. Every constant below has a note saying what
// to change it to; nothing here is safe to leave at its example value.
// The full checklist for a new device:
//   https://bacnetstack.com/documentation/getting-started/new-device-checklist/
// -----------------------------------------------------------------------------

// Your BACnet Vendor Identifier. 389 = Chipkin Automation Systems; change this
// to YOUR company's vendor ID before shipping a product. Vendor IDs are assigned
// by ASHRAE - request one (free) at https://bacnet.org/assigned-vendor-ids/.
// Update VENDOR_NAME below to match.
static const uint32_t VENDOR_IDENTIFIER = 389;

// The Device object's Object_Name - the DEFAULT one.
//
// THIS IS THE ONE THAT WILL BITE YOU. Object_Name must be unique across the
// whole BACnet internetwork (cl. 12.1.1.4): two units that both announce
// "Chipkin Example B-BC" are a spec violation, and nothing on the wire flags
// it. So it must be per-unit configurable, exactly like the instance: this
// example takes it at start-up with --deviceName <text> (common/
// ParseDeviceNameArg, read into g_deviceName in main()); DEVICE_NAME is only
// what a unit announces when nobody configured it. In your product, configure
// the name per unit (a serial number, DIP switches, a config file, or this
// argument) and change the default below to something that says "not
// configured yet".
static const char* DEVICE_NAME = "Chipkin Example B-BC";
static const char* g_deviceName = DEVICE_NAME; // --deviceName, or the default

// The Device object's Description. Change it to what YOUR device actually is;
// this string describes this tutorial.
// Keep it under the stack's character-string limit (256 characters on a full
// build, 64 with STACK_OPTION_TARGET_EMBEDDED): see ReturnCharacterString().
static const char* DEVICE_DESCRIPTION =
    "Chipkin CAS BACnet Stack example - B-BC (Building Controller) profile. "
    "Demonstrates DS-RP/RPM/WP/WPM-A/B, intrinsic "
    "alarming, SCHED-E-B, trending, DM-DCC-B, DM-TS-B/UTC-B, DM-RD-B, and "
    "DM-BR-B.";

// Device identity strings (read by clients, and used to populate I-Am).
//   VENDOR_NAME - your company name; it must match VENDOR_IDENTIFIER above.
//   MODEL_NAME  - your model designation. This is what a building operator reads
//                 to identify your device in a discovery tool.
static const char* VENDOR_NAME = "Chipkin Automation Systems";
static const char* MODEL_NAME = "CAS BACnet Stack Example - B-BC";

// DeviceCommunicationControl password. A management station may include a password
// with a DeviceCommunicationControl (or ReinitializeDevice) request; the device
// accepts the command only if it matches. Empty = accept any request (no password
// required). The default is empty; `--dcc-password <text>` sets it at start-up
// (main() below). It crosses the wire in PLAINTEXT - a guard against accidents, not
// a security boundary. In your product, set it from your own configuration.
//
// The default is EMPTY on purpose, so a test client can try every service, and the
// device prints a warning at every start while it is. On BACnet/SC it matters
// more: ReinitializeDevice ACTIVATE_CHANGES is how a client installs the
// certificates it wrote to the certificate File objects, so with no password
// any peer on the hub can replace this device's certificates.
static const char* DEFAULT_DCC_PASSWORD = "";  // "" = no password required
static const char* g_dccPassword = DEFAULT_DCC_PASSWORD;

// Firmware_Revision (Device object property 44) is the CAS BACnet Stack's
// version, not this example's own; main() fills it in once the stack is loaded.
// Application_Software_Version (property 12) is this example's own version,
// APP_VERSION.
static std::string g_firmwareRevision;

// The sensor objects (all instance 1) and their colour names.
static const uint32_t ANALOG_INPUT_INSTANCE = 1;       // "Bronze"
static const uint32_t BINARY_INPUT_INSTANCE = 1;       // "Emerald"
static const uint32_t MULTI_STATE_INPUT_INSTANCE = 1;  // "Hot Pink"
static const uint32_t MULTI_STATE_INPUT_NUMBER_OF_STATES = 3;

// The Network Port object - every BACnet device must have one. It represents
// the BACnet/IP port this device communicates on.
static const uint32_t NETWORK_PORT_INSTANCE = 1;       // "Vermilion"

// BACnet/IP addressing the Network Port reports. The IP address and subnet mask
// are filled in at start-up from the host's primary interface; the gateway is
// left unset (0.0.0.0) for this example. The stack also uses IP_Address +
// BACnet_IP_UDP_Port to build the port's MAC_Address automatically.
static uint8_t g_ipAddress[4] = { 0, 0, 0, 0 };
static uint8_t g_ipSubnetMask[4] = { 0, 0, 0, 0 };
static uint8_t g_ipDefaultGateway[4] = { 0, 0, 0, 0 };
static uint16_t g_bacnetIpUdpPort = 47808;

// Network Port's Link_Speed (REAL, bits/sec; 0.0 means "indeterminable" per
// Clause 12.56.15). Read once at start-up, same as the IP addressing above -
// this example's link speed does not change at runtime, and re-querying it
// on every poll would be pointless work in the Tick loop for a value that
// never changes. Genuinely 0.0 (not just uninitialized) is a valid, honest
// answer if CASExampleHelper::GetLocalLinkSpeedBitsPerSecond() can't
// determine it - it is NOT this example fabricating a number either way.
static float g_linkSpeedBitsPerSecond = 0.0f;

// Analog Input 1's live present value (degrees Celsius). Starts at 21.5 and is
// nudged by the up/down arrow keys. A real sensor would update this from
// hardware instead.
static float g_analogInput1Value = 21.5f;

// The commandable OUTPUT objects (all instance 1) and their colour names.
// Clients drive them with WriteProperty.
static const uint32_t ANALOG_OUTPUT_INSTANCE = 1;        // "Chartreuse"
static const uint32_t BINARY_OUTPUT_INSTANCE = 1;        // "Fuchsia"
static const uint32_t MULTI_STATE_OUTPUT_INSTANCE = 1;   // "Indigo"
static const uint32_t MULTI_STATE_OUTPUT_NUMBER_OF_STATES = 3;
static const uint32_t BACNET_PRIORITY_ARRAY_SIZE = 16;

// A BACnet commandable value: a 16-slot Priority_Array plus a Relinquish_Default.
// Each slot is either null (relinquished) or holds a commanded value. A real
// device would map the resolved Present_Value onto its physical output; here we
// just store the commands. The values are kept as double and cast per object
// type (REAL for AO, 0/1 for BO, state number for MSO).
struct Commandable {
    bool isSet[16];          // is slot i (1..16) commanded?
    double value[16];        // the commanded value at slot i
    double relinquishDefault; // used when every slot is null
};

// The { { false }, { 0 }, default } initializer zero-fills all 16 slots of isSet
// and value (C++ aggregate rules: the remaining elements are value-initialized),
// so every priority slot starts null and Present_Value reports relinquishDefault.
static Commandable g_analogOutput = { { false }, { 0 }, 20.0 }; // setpoint, default 20.0 C
static Commandable g_binaryOutput = { { false }, { 0 }, 0.0 };  // default inactive (0)
static Commandable g_multiStateOutput = { { false }, { 0 }, 1.0 }; // default state 1

// --- The alarm-capable Analog Value and its Notification Class (AE-N-I-B) ------
// Analog Value 1 "Diamond" carries an intrinsic OutOfRange event algorithm. When
// its Present_Value leaves [LOW_LIMIT, HIGH_LIMIT] for longer than the time delay,
// the stack fires an EventNotification to Notification Class 1 "Crimson"'s recipients.
static const uint32_t ANALOG_VALUE_INSTANCE = 1;            // "Diamond"
static float g_analogValue1Value = 50.0f;                  // a process value (%)
static const float ANALOG_VALUE_LOW_LIMIT = 10.0f;
static const float ANALOG_VALUE_HIGH_LIMIT = 90.0f;
static const float ANALOG_VALUE_DEADBAND = 2.0f;           // hysteresis returning to normal
static const uint32_t ANALOG_VALUE_TIME_DELAY = 0;         // seconds the limit must hold

static const uint32_t NOTIFICATION_CLASS_INSTANCE = 1;     // "Crimson"
// Notification priorities for the three transitions (lower = more urgent). The
// to-fault priority is supplied for completeness, but this example's OutOfRange
// algorithm has no fault source, so to-fault is left disabled below.
static const uint8_t NC_PRIORITY_TO_OFFNORMAL = 100;
static const uint8_t NC_PRIORITY_TO_FAULT = 50;
static const uint8_t NC_PRIORITY_TO_NORMAL = 200;

// Where Diamond's alarms are sent. This is the AE-CRL-B recipient list (AddRecipientToNotificationClass
// seeds it at start-up; Recipient_List is also registered WRITABLE below, so a management station can
// redirect it at run time - see BACnetStack_SetPropertyWritable(..., PROPERTY_IDENTIFIER_RECIPIENT_LIST, true)).
//
// A recipient can be named two ways: by DEVICE instance (the stack resolves the address itself, via its
// Device-Address-Binding cache and a Who-Is heartbeat) or by ADDRESS. This example seeds the ADDRESS
// form, defaulting to the LOCAL SUBNET BROADCAST with UNCONFIRMED notifications, so any BACnet client on
// the subnet sees Diamond's alarms without us knowing its address ahead of time. For a single known
// client, set RECIPIENT_USE_BROADCAST = false and fill in RECIPIENT_IP[]. A client that WriteProperty's
// Recipient_List with a device-instance recipient instead works too: the stack finds that device's
// address with Who-Is and starts delivering once it answers.
static const uint32_t RECIPIENT_PROCESS_IDENTIFIER = 1;
static const bool RECIPIENT_USE_BROADCAST = true;
static uint8_t RECIPIENT_IP[4] = { 0, 0, 0, 0 };  // used when not broadcasting

// --- SCHED-E-B: Schedule 1 "Saffron" drives Analog Output 1 (Chartreuse) -------
// A weekly transition sets Chartreuse to SCHEDULE_DEMO_VALUE; outside any scheduled
// window Schedule_Default applies instead. Saffron's one exception references
// Calendar 1 "Cream": on any date in Cream's Date_List, the exception value wins.
static const uint32_t SCHEDULE_INSTANCE = 1;             // "Saffron"
static const uint32_t CALENDAR_INSTANCE = 1;              // "Cream"
static const uint8_t SCHEDULE_WRITE_PRIORITY = 8;          // mid-range: below manual overrides at 1-7
static const float SCHEDULE_DEFAULT_VALUE = 20.0f;         // Chartreuse's steady-state setpoint
static const float SCHEDULE_DEMO_VALUE = 75.0f;            // the value a scheduled/demo transition applies
static const float SCHEDULE_EXCEPTION_VALUE = 5.0f;        // the value the one-off exception applies

// BACnet object type / property identifier numbers not already in
// CASBACnetStackExampleConstants.h (ANSI/ASHRAE 135 clause 21).
static const uint16_t OBJECT_TYPE_SCHEDULE = 17;
static const uint16_t OBJECT_TYPE_CALENDAR = 6;
static const uint32_t PROPERTY_IDENTIFIER_RELIABILITY = 103;
static const uint32_t PROPERTY_IDENTIFIER_RECIPIENT_LIST = 102;
static const uint32_t PROPERTY_IDENTIFIER_DATE_LIST = 23;
static const uint32_t RELIABILITY_NO_FAULT_DETECTED = 0;

// --- DM-BR-B: File 1 "Ivory" (backup/restore payload carrier) -----------------
// A small in-memory STREAM-access file. BACnetStack_SetBackupAndRestoreEnabled plus
// all four Prepare/Complete Backup/Restore callbacks are registered; ReinitializeDevice
// accepts the five backup/restore states (startBackup/endBackup/startRestore/
// endRestore/abortRestore, values 2-6) in addition to COLDSTART/WARMSTART.
static const uint16_t OBJECT_TYPE_FILE = 10;
static const uint32_t FILE_INSTANCE = 1;              // "Ivory"
static const uint32_t FILE_ACCESS_METHOD_STREAM = 1;
static const uint32_t FILE_MAX_SIZE = 4096;
static const uint32_t PROPERTY_IDENTIFIER_FILE_SIZE = 42;
static const uint32_t PROPERTY_IDENTIFIER_FILE_TYPE = 43;
static const uint32_t PROPERTY_IDENTIFIER_ARCHIVE = 13;
static const uint32_t PROPERTY_IDENTIFIER_READ_ONLY = 99;
static const uint32_t PROPERTY_IDENTIFIER_MODIFICATION_DATE = 71;
static uint8_t g_fileData[FILE_MAX_SIZE];
static uint32_t g_fileDataLength = 0;          // File_Size (writable: section 4)
static bool g_fileArchive = false;
static time_t g_fileModificationTime = 0;      // Modification_Date, on the device clock (section 3)
static const uint32_t REINITIALIZE_STATE_STARTBACKUP = 2;
static const uint32_t REINITIALIZE_STATE_ENDBACKUP = 3;
static const uint32_t REINITIALIZE_STATE_STARTRESTORE = 4;
static const uint32_t REINITIALIZE_STATE_ENDRESTORE = 5;
static const uint32_t REINITIALIZE_STATE_ABORTRESTORE = 6;
static const uint32_t REINITIALIZE_STATE_ACTIVATE_CHANGES = 7;  // apply pending Network Port changes
static const uint32_t SERVICE_ATOMIC_READ_FILE = 6;
static const uint32_t SERVICE_ATOMIC_WRITE_FILE = 7;

// --- SCHED-E-B: the remote fan-out target for Schedule 1 "Saffron" ------------
// A peer device this example writes to over the wire (SCHED-E-B). Default is
// device 389002 and its commandable Analog Output 1 (the B-SA example's defaults:
// run it, or any other device with a writable Analog Output 1, at this instance
// for the write to actually reach a live device). Without a
// running peer at this instance the write is still SENT (Device Address Binding
// resolves it once the peer answers Who-Is/I-Am) but nothing answers. The same
// peer is also READ (its Analog Input 1, below): any device at this instance with
// an Analog Input 1 and a commandable Analog Output 1 plays the whole scenario;
// the Wire Tests use a Python one (tests/bc_setup.py).
static const uint32_t REMOTE_DEVICE_INSTANCE = 389002;        // the peer device
static const uint32_t REMOTE_ANALOG_OUTPUT_INSTANCE = 1;      // its "Chartreuse"

// --- DS-RP-A / DS-RPM-A: reading the peer's sensor ("retrieve the values of BACnet
// objects from other devices", Annex L.4.1) ----------------------------------------
// The same peer 389002 has a humidity sensor, Analog Input 1 (percent). This
// controller polls it and copies the reading into Analog Value 1 "Diamond", where
// the stack's OutOfRange algorithm alarms on it and Trend Log Multiple 1 "Magenta"
// trends it. Every poll alternates between the two read services:
//   - ReadProperty         - Analog Input 1 Present_Value (the reading);
//   - ReadPropertyMultiple - Analog Input 1 Present_Value AND Status_Flags (the
//                            reading plus the peer's own opinion of its sensor).
// Section 9 has the code. Diamond's Reliability tells a client whether the value
// is current:
//   no-fault-detected     - the last read was answered with a good value;
//   unreliable-other      - the peer answers, but flags its own sensor FAULT, so
//                           the reading is held, not copied;
//   communication-failure - nothing has come back from the peer for
//                           REMOTE_COMMS_LOSS_MILLISECONDS (or it was never heard
//                           from). Diamond keeps its last good value.
static const uint32_t REMOTE_ANALOG_INPUT_INSTANCE = 1;          // the peer's humidity sensor
static const uint32_t REMOTE_POLL_INTERVAL_MILLISECONDS = 1000;  // one read a second while healthy
static const uint32_t REMOTE_COMMS_LOSS_MILLISECONDS = 3000;     // silence that counts as lost
static const uint32_t REMOTE_LOST_POLL_INTERVAL_MILLISECONDS = 3000; // slower probing while lost
static const uint32_t RELIABILITY_UNRELIABLE_OTHER = 7;          // BACnetReliability (cl. 21)
static const uint32_t RELIABILITY_COMMUNICATION_FAILURE = 12;
// Diamond starts with no reading at all, which is a communication failure until the
// peer first answers.
static uint32_t g_diamondReliability = RELIABILITY_COMMUNICATION_FAILURE;

// --- Trending (T-VMT-I-B / T-ATR-B): Trend Log 1 and Trend Log Multiple 1 ------
// Trend Log 1 "Lilac" polls Analog Input 1 (Bronze)'s Present_Value; Trend Log
// Multiple 1 "Magenta" polls several points at once. Both use POLLED logging
// (SetTrendLogTypeToPolled); ReadRange (service 35) retrieves the accumulated
// Log_Buffer records - a plain ReadProperty of Log_Buffer is REJECTED by the
// stack itself (Error(OBJECT, READ_ACCESS_DENIED); see AddTrendLogObject's doc
// comment). To put records back into a Trend Log (restoring one from a backup,
// say), use BACnetStack_InsertTrendLogRecord.
static const uint16_t OBJECT_TYPE_TREND_LOG = 20;
static const uint16_t OBJECT_TYPE_TREND_LOG_MULTIPLE = 27;
static const uint32_t TREND_LOG_INSTANCE = 1;              // "Lilac"
static const uint32_t TREND_LOG_MULTIPLE_INSTANCE = 1;     // "Magenta"
static const uint32_t TREND_LOG_MAX_BUFFER_SIZE = 200;
static const uint32_t TREND_LOG_MULTIPLE_MAX_BUFFER_SIZE = 200;
static const uint32_t TREND_LOG_POLL_INTERVAL_HUNDREDTHS = 100;  // 1 second (integer-divided by 100)
// T-ATR-B: Lilac sends a BUFFER_READY notification every this many new records
// (one record a second, so about every 30 s); read it as Notification_Threshold.
static const uint32_t TREND_LOG_NOTIFICATION_THRESHOLD = 30;
static const uint32_t SERVICE_READ_RANGE = 35;

// A WriteProperty to a commandable Present_Value carries a priority 1..16. When a
// client omits it, BACnet uses 16 (the lowest priority) - so normalise anything
// out of range to 16, matching the stack's own behaviour.
static uint8_t EffectivePriority(uint8_t priority) {
    return (priority >= 1 && priority <= BACNET_PRIORITY_ARRAY_SIZE) ? priority : 16;
}

// Store a commanded value at a priority slot (a WriteProperty of a value).
static void CommandWrite(Commandable* c, uint8_t priority, double value) {
    const uint8_t p = EffectivePriority(priority);
    c->isSet[p - 1] = true;
    c->value[p - 1] = value;
}

// Relinquish (clear) a priority slot - i.e. a WriteProperty of NULL.
static void CommandRelinquish(Commandable* c, uint8_t priority) {
    const uint8_t p = EffectivePriority(priority);
    c->isSet[p - 1] = false;
}

// Resolve which Commandable an (objectType, objectInstance) maps to, or NULL.
static Commandable* GetCommandable(uint16_t objectType, uint32_t objectInstance) {
    if (objectType == OBJECT_TYPE_ANALOG_OUTPUT && objectInstance == ANALOG_OUTPUT_INSTANCE) {
        return &g_analogOutput;
    }
    if (objectType == OBJECT_TYPE_BINARY_OUTPUT && objectInstance == BINARY_OUTPUT_INSTANCE) {
        return &g_binaryOutput;
    }
    if (objectType == OBJECT_TYPE_MULTI_STATE_OUTPUT && objectInstance == MULTI_STATE_OUTPUT_INSTANCE) {
        return &g_multiStateOutput;
    }
    return NULL;
}

// Is this read a single Priority_Array element (Priority_Array[1..16])? If so,
// report whether that slot is commanded (*slotIsSet) and its value (*slotValue).
// The typed Get callbacks use this to serve a commandable object's Priority_Array
// and to let the stack compute Present_Value from the highest non-null slot.
static bool ReadPrioritySlot(const Commandable* c, uint32_t propertyIdentifier,
                             bool useArrayIndex, uint32_t propertyArrayIndex,
                             bool* slotIsSet, double* slotValue) {
    if (propertyIdentifier != PROPERTY_IDENTIFIER_PRIORITY_ARRAY || !useArrayIndex ||
        propertyArrayIndex < 1 || propertyArrayIndex > BACNET_PRIORITY_ARRAY_SIZE) {
        return false;
    }
    *slotIsSet = c->isSet[propertyArrayIndex - 1];
    *slotValue = c->value[propertyArrayIndex - 1];
    return true;
}

// -----------------------------------------------------------------------------
// 2. The data link: chosen at run time with --datalink
//    https://bacnetstack.com/documentation/data-links/overview/
//
// ONE executable, four BACnet data links, ONE of them at a time:
//
//     --datalink ipv4  BACnet/IP   Network Port 1 "Vermilion"  (the default)
//     --datalink ipv6  BACnet/IPv6 Network Port 2 "Cerulean"
//     --datalink mstp  MS/TP       Network Port 3 "Amber"
//     --datalink sc    BACnet/SC   Network Port 4 "Teal"
//
// Every data link gets its OWN Network Port instance, even though only one runs
// at a time. That is a choice, not a rule: a client that remembers "Network Port
// 1 is the BACnet/IP port" must not find an MS/TP port there after a restart.
// The device has only the active data link's Network Port object.
//
// The stack serves most of a Network Port itself (Network_Type, Protocol_Level,
// MAC_Address for IPv6 and SC, APDU_Length ...). What it cannot know - the
// host's IPv6 address, the MS/TP station address the installer chose - it asks
// for through the same Get callbacks as every other property. The helpers below
// answer those for the IPv6, MS/TP and SC ports; the BACnet/IP port's answers
// are inline in the callbacks. Each Get callback calls the matching helper
// first.
// -----------------------------------------------------------------------------
static CommandLineOptions g_options; // --datalink and every data-link setting (command_line.h)

static const uint32_t IPV6_NETWORK_PORT_INSTANCE = 2;  // "Cerulean"
static const uint32_t MSTP_NETWORK_PORT_INSTANCE = 3;  // "Amber"
static const uint32_t SC_NETWORK_PORT_INSTANCE = 4;    // "Teal"

// BACnetNetworkType (cl. 12.56.9) values, and Network Port / Device property
// identifiers, that are not in common/CASBACnetStackExampleConstants.h
// (ANSI/ASHRAE 135 clause 21).
static const uint8_t NETWORK_PORT_NETWORK_TYPE_MSTP = 2;
static const uint8_t NETWORK_PORT_NETWORK_TYPE_IPV6 = 9;
static const uint32_t PROPERTY_IDENTIFIER_IPV6_ADDRESS = 436;
static const uint32_t PROPERTY_IDENTIFIER_IPV6_PREFIX_LENGTH = 437;
static const uint32_t PROPERTY_IDENTIFIER_BACNET_IPV6_UDP_PORT = 438;
static const uint32_t PROPERTY_IDENTIFIER_IPV6_DEFAULT_GATEWAY = 439;
static const uint32_t PROPERTY_IDENTIFIER_IPV6_DNS_SERVER = 441;
static const uint32_t PROPERTY_IDENTIFIER_MAX_INFO_FRAMES = 63;
static const uint32_t PROPERTY_IDENTIFIER_MAX_MASTER = 64;   // "Max_Manager" in 135-2024
static const uint32_t PROPERTY_IDENTIFIER_MAX_APDU_LENGTH_ACCEPTED = 62;
static const uint32_t PROPERTY_IDENTIFIER_NETWORK_NUMBER = 425;

// The largest APDU on MS/TP is 480 octets (the stack's MS/TP Network Port reports
// APDU_Length 480 by itself). The Device object's Max_APDU_Length_Accepted must
// agree, so in MS/TP mode this example serves 480 for it; on the other data links
// the stack's default (1476) stands.
static const uint32_t MSTP_MAX_APDU_LENGTH = 480;

// --datalink ipv6: the host's IPv6 addressing, read once at start-up.
static LocalIPv6Address g_ipv6Address;

// The active data link's Network Port instance - the one the transport callbacks
// and every BACnetStack_Send* call name.
static uint32_t ActiveNetworkPortInstance() {
    switch (g_options.dataLink) {
        case DataLink::IPv6: return IPV6_NETWORK_PORT_INSTANCE;
        case DataLink::MSTP: return MSTP_NETWORK_PORT_INSTANCE;
        case DataLink::SC:   return SC_NETWORK_PORT_INSTANCE;
        case DataLink::IPv4:
        default:             return NETWORK_PORT_INSTANCE;
    }
}

// The colour name of the IPv6, MS/TP or SC Network Port, when it is the active
// one; NULL otherwise (the BACnet/IP port's "Vermilion" is served inline).
static const char* DataLinkPortName(const uint16_t objectType, const uint32_t objectInstance) {
    if (objectType != OBJECT_TYPE_NETWORK_PORT || objectInstance != ActiveNetworkPortInstance()) {
        return NULL;
    }
    switch (g_options.dataLink) {
        case DataLink::IPv6: return "Cerulean";
        case DataLink::MSTP: return "Amber";
        case DataLink::SC:   return "Teal";
        case DataLink::IPv4:
        default:             return NULL;
    }
}

// Is this the active port, and is it the given data link's?
static bool IsDataLinkPort(const uint16_t objectType, const uint32_t objectInstance, const DataLink dataLink) {
    return g_options.dataLink == dataLink && objectType == OBJECT_TYPE_NETWORK_PORT &&
           objectInstance == ActiveNetworkPortInstance();
}

// REAL: Link_Speed. On MS/TP it is the baud rate - and the stack's MS/TP engine
// reads it from here to know how fast the line runs. On BACnet/IPv6 it is the
// interface speed, as for the BACnet/IP port.
static bool GetDataLinkPortReal(const uint16_t objectType, const uint32_t objectInstance,
                                const uint32_t propertyIdentifier, float* value) {
    if (propertyIdentifier != PROPERTY_IDENTIFIER_LINK_SPEED) {
        return false;
    }
    if (IsDataLinkPort(objectType, objectInstance, DataLink::MSTP)) {
        *value = (float)g_options.mstpBaudRate;
        return true;
    }
    if (IsDataLinkPort(objectType, objectInstance, DataLink::IPv6)) {
        *value = g_linkSpeedBitsPerSecond;
        return true;
    }
    return false;
}

// UNSIGNED: the IPv6 port's prefix length and UDP port; the MS/TP port's
// Max_Master and Max_Info_Frames (which the MS/TP engine reads too); and, in
// MS/TP mode, the Device's Max_APDU_Length_Accepted.
static bool GetDataLinkPortUnsigned(const uint16_t objectType, const uint32_t objectInstance,
                                    const uint32_t propertyIdentifier, const bool useArrayIndex,
                                    const uint32_t propertyArrayIndex, uint32_t* value) {
    if (g_options.dataLink == DataLink::MSTP && objectType == OBJECT_TYPE_DEVICE &&
        objectInstance == g_deviceInstance && propertyIdentifier == PROPERTY_IDENTIFIER_MAX_APDU_LENGTH_ACCEPTED) {
        *value = MSTP_MAX_APDU_LENGTH;
        return true;
    }
    if (IsDataLinkPort(objectType, objectInstance, DataLink::IPv6)) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_IPV6_PREFIX_LENGTH) {
            *value = g_ipv6Address.prefixLength;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_BACNET_IPV6_UDP_PORT) {
            *value = g_options.udpPort;
            return true;
        }
        // IPv6_DNS_Server is an array: the stack asks for its length here
        // (array index 0) and for each address from the OCTET STRING callback.
        // With no IPv6 DNS server this declines, and the stack reports one
        // unconfigured entry.
        if (propertyIdentifier == PROPERTY_IDENTIFIER_IPV6_DNS_SERVER && useArrayIndex && propertyArrayIndex == 0 &&
            g_ipv6Address.hasDnsServer) {
            *value = 1;
            return true;
        }
    }
    if (IsDataLinkPort(objectType, objectInstance, DataLink::MSTP)) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_MAX_MASTER) {
            *value = g_options.mstpMaxMaster;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_MAX_INFO_FRAMES) {
            *value = g_options.mstpMaxInfoFrames;
            return true;
        }
    }
    return false;
}

// UNSIGNED write, at activation: a client may write the MS/TP port's Max_Master
// and Max_Info_Frames. The stack holds the write as PENDING (Changes_Pending
// TRUE) and hands it here only on ReinitializeDevice ACTIVATE_CHANGES (or
// WARMSTART). Storing it is enough: the stack re-reads both through the Get
// callback above after every activation and reconfigures the MS/TP engine.
//
// DO NOT REFUSE A VALUE HERE. The stack range-checked the write when it arrived
// (Max_Master 0..127, Max_Info_Frames 1..255) and has no hook for the app to
// check it then. By the time this runs, CallbackReinitializeDevice has already
// accepted the request - and for WARMSTART armed the restart - so a refusal now
// answers the client with an Error while the device restarts anyway, and leaves
// the value pending to fail every later activation. Accept, and warn instead.
static bool SetDataLinkPortUnsigned(const uint16_t objectType, const uint32_t objectInstance,
                                    const uint32_t propertyIdentifier, const uint32_t value, uint32_t* errorCode) {
    (void)errorCode;
    if (!IsDataLinkPort(objectType, objectInstance, DataLink::MSTP)) {
        return false;
    }
    if (propertyIdentifier == PROPERTY_IDENTIFIER_MAX_MASTER) {
        g_options.mstpMaxMaster = (uint8_t)(value > 127 ? 127 : value);
        printf("Network Port %u (Amber): Max_Master is now %u\n", objectInstance, (unsigned)g_options.mstpMaxMaster);
        if (g_options.mstpMaxMaster < g_options.mstpMacAddress) {
            printf("Warning: Max_Master %u is below this station's MAC %u: no station will pass this one the "
                   "token until Max_Master is raised again.\n",
                   (unsigned)g_options.mstpMaxMaster, (unsigned)g_options.mstpMacAddress);
        }
        return true;
    }
    if (propertyIdentifier == PROPERTY_IDENTIFIER_MAX_INFO_FRAMES) {
        g_options.mstpMaxInfoFrames = (uint8_t)(value < 1 ? 1 : (value > 255 ? 255 : value));
        printf("Network Port %u (Amber): Max_Info_Frames is now %u\n", objectInstance,
               (unsigned)g_options.mstpMaxInfoFrames);
        return true;
    }
    // Any other pending unsigned value of this port - a client-written
    // Network_Number, say - is held and served by the stack itself: there is
    // nothing for the app to store, but returning false would refuse it.
    return true;
}

// OCTET STRING: the IPv6 port's address, default gateway and DNS server (16
// octets each), and the MS/TP port's MAC_Address - ONE octet, the station
// address. The stack serves MAC_Address from this, and its MS/TP engine takes
// its own address from it: this is where --mstp-mac reaches the token ring.
static bool GetDataLinkPortOctetString(const uint16_t objectType, const uint32_t objectInstance,
                                       const uint32_t propertyIdentifier, const bool useArrayIndex,
                                       const uint32_t propertyArrayIndex, uint8_t* value,
                                       uint32_t* valueElementCount, const uint32_t maxElementCount) {
    if (IsDataLinkPort(objectType, objectInstance, DataLink::IPv6) && maxElementCount >= 16) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_IPV6_ADDRESS) {
            memcpy(value, g_ipv6Address.address, 16);
            *valueElementCount = 16;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_IPV6_DEFAULT_GATEWAY) {
            memcpy(value, g_ipv6Address.defaultGateway, 16);
            *valueElementCount = 16;
            return true;
        }
        // IPv6_DNS_Server[1], the only element (its length is in section 2's
        // UNSIGNED helper above).
        if (propertyIdentifier == PROPERTY_IDENTIFIER_IPV6_DNS_SERVER && g_ipv6Address.hasDnsServer &&
            (!useArrayIndex || propertyArrayIndex == 1)) {
            memcpy(value, g_ipv6Address.dnsServer, 16);
            *valueElementCount = 16;
            return true;
        }
    }
    if (IsDataLinkPort(objectType, objectInstance, DataLink::MSTP) && maxElementCount >= 1 &&
        propertyIdentifier == PROPERTY_IDENTIFIER_MAC_ADDRESS) {
        value[0] = g_options.mstpMacAddress;
        *valueElementCount = 1;
        return true;
    }
    return false;
}

// The BACnet/SC certificate File objects (Files 2-5, --datalink sc only). Their
// contents are the certificate files in --sc-cert-dir; sc/ScNode.cpp serves them.
static bool IsScCertificateFile(const uint16_t objectType, const uint32_t objectInstance) {
#ifdef BBC_WITH_SC
    return g_options.dataLink == DataLink::SC && objectType == OBJECT_TYPE_FILE &&
           ScNode::IsCertificateFile(objectInstance);
#else
    (void)objectType;
    (void)objectInstance;
    return false;
#endif
}

// -----------------------------------------------------------------------------
// 3. Property Get callbacks: answer a client's ReadProperty
//    https://bacnetstack.com/documentation/using-the-stack/serving-property-values/
//
// The stack calls these when a client reads a property, one callback per data
// type. Return true (and fill *value) for an (object, property) pair you serve,
// and false for anything else.
//
// A false return is not always an error on the wire. The stack answers an error
// only for the few properties it will not invent (Present_Value,
// Number_Of_States, Relinquish_Default, Local_Date, Local_Time). For any other
// property it substitutes a default: Object_Name "Object <type>,<instance>",
// Units no-units, otherwise a zero value. Required Device properties such as
// Max_APDU_Length_Accepted are answered that way, so do not end a callback with
// an error. The last argument, errorCode, is read only when you return false:
// set it only where this device knows the read is wrong (here, only State_Text
// with an index past the end).
//
// Adding an object? Most callbacks match on type AND instance (directly, or via
// GetCommandable()), so a new instance falls through them silently. "Adding an
// object" in TUTORIAL.md lists every edit, and why the result must be read back
// and compared.
// -----------------------------------------------------------------------------

// REAL (floating point) - the Analog Input's Present_Value.
bool GetPropertyReal(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     float* value, const bool useArrayIndex,
                     const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)errorCode; // declines without naming an error (see the section 3 header)
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    // The IPv6 / MS/TP Network Port's Link_Speed (section 2).
    if (GetDataLinkPortReal(objectType, objectInstance, propertyIdentifier, value)) {
        return true;
    }
    if (objectType == OBJECT_TYPE_ANALOG_INPUT &&
        objectInstance == ANALOG_INPUT_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        // ON REAL HARDWARE: return the live sensor reading here. Read it from a
        // cached variable that your hardware updates (as g_analogInput1Value is),
        // NOT directly from a slow/blocking device (I2C, SPI, ADC conversion):
        // this callback runs on the BACnetStack_Tick() thread, so blocking it
        // delays all BACnet processing. Sample the sensor on a timer/another
        // thread and just hand back the latest value from here.
        *value = g_analogInput1Value;
        return true;
    }
    // Network Port "Vermilion" - Link_Speed, the negotiated speed of the
    // physical interface this example's BACnet/IP traffic actually goes out
    // over. Cached once at start-up into g_linkSpeedBitsPerSecond (see its
    // declaration above for why). 0.0 ("indeterminable") is the correct,
    // spec-honest answer when the host OS can't report a speed - not a bug.
    if (objectType == OBJECT_TYPE_NETWORK_PORT && objectInstance == NETWORK_PORT_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_LINK_SPEED) {
        *value = g_linkSpeedBitsPerSecond;
        return true;
    }
    // Analog Value 1 "Diamond" - the alarm-capable process value. Its Present_Value
    // is what the intrinsic OutOfRange algorithm watches; a client writes its
    // Present_Value across a limit (>90 or <10) to fire an EventNotification.
    if (objectType == OBJECT_TYPE_ANALOG_VALUE &&
        objectInstance == ANALOG_VALUE_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        *value = g_analogValue1Value;
        return true;
    }
    // Analog Output (commandable): serve its Priority_Array slots and
    // Relinquish_Default. The stack reads each slot to compute Present_Value and
    // to answer a ReadProperty of the whole array. For a null (relinquished) slot
    // we return false - the stack then takes the "slot is null" answer from
    // GetPropertyBool below.
    const Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && objectType == OBJECT_TYPE_ANALOG_OUTPUT) {
        bool slotIsSet = false;
        double slotValue = 0.0;
        if (ReadPrioritySlot(c, propertyIdentifier, useArrayIndex, propertyArrayIndex,
                             &slotIsSet, &slotValue)) {
            if (!slotIsSet) {
                return false;
            }
            *value = (float)slotValue;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_RELINQUISH_DEFAULT) {
            *value = (float)c->relinquishDefault;
            return true;
        }
    }
    return false;
}

// ENUMERATED - the Binary Input's Present_Value (0 = inactive, 1 = active) and
// the Analog Input's Units (degrees Celsius).
bool GetPropertyEnumerated(const uint32_t deviceInstance, const uint16_t objectType,
                           const uint32_t objectInstance, const uint32_t propertyIdentifier,
                           uint32_t* value, const bool useArrayIndex,
                           const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)errorCode;
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    // Reliability (required) on Schedule 1 (Saffron) and Calendar 1 (Cream): this
    // example never detects a fault on either, so it is always "no-fault-detected".
    if (propertyIdentifier == PROPERTY_IDENTIFIER_RELIABILITY &&
        ((objectType == OBJECT_TYPE_SCHEDULE && objectInstance == SCHEDULE_INSTANCE) ||
         (objectType == OBJECT_TYPE_CALENDAR && objectInstance == CALENDAR_INSTANCE))) {
        *value = RELIABILITY_NO_FAULT_DETECTED;
        return true;
    }
    // Reliability on Analog Value 1 (Diamond): whether the humidity it holds is a
    // trustworthy reading of the peer's sensor right now (section 9).
    if (propertyIdentifier == PROPERTY_IDENTIFIER_RELIABILITY &&
        objectType == OBJECT_TYPE_ANALOG_VALUE && objectInstance == ANALOG_VALUE_INSTANCE) {
        *value = g_diamondReliability;
        return true;
    }
    if (objectType == OBJECT_TYPE_BINARY_INPUT &&
        objectInstance == BINARY_INPUT_INSTANCE) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
            *value = 1; // active
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_POLARITY) {
            *value = POLARITY_NORMAL; // required property of a Binary Input
            return true;
        }
    }
    // Analog Value 1 "Diamond" Units - it is a process value in percent.
    if (objectType == OBJECT_TYPE_ANALOG_VALUE &&
        objectInstance == ANALOG_VALUE_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_UNITS) {
        *value = ENGINEERING_UNITS_PERCENT;
        return true;
    }
    // Binary Output (commandable): Present_Value is an enumerated active/inactive
    // driven through the Priority_Array. Serve the array slots and Relinquish_Default
    // (plus its required Polarity).
    const Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && objectType == OBJECT_TYPE_BINARY_OUTPUT) {
        bool slotIsSet = false;
        double slotValue = 0.0;
        if (ReadPrioritySlot(c, propertyIdentifier, useArrayIndex, propertyArrayIndex,
                             &slotIsSet, &slotValue)) {
            if (!slotIsSet) {
                return false;
            }
            *value = (uint32_t)slotValue;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_RELINQUISH_DEFAULT) {
            *value = (uint32_t)c->relinquishDefault;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_POLARITY) {
            *value = POLARITY_NORMAL; // required property of a Binary Output
            return true;
        }
    }
    // Units is REQUIRED on an Analog Input AND on an Analog Output. Serve BOTH.
    // If you only serve the input's, the output does not error - it silently
    // reports no-units(95), the default the stack substitutes (see the note at
    // the top of this section). A setpoint that reads back "no
    // units" next to a degC sensor is the kind of thing nobody notices until
    // commissioning.
    if (propertyIdentifier == PROPERTY_IDENTIFIER_UNITS &&
        ((objectType == OBJECT_TYPE_ANALOG_INPUT && objectInstance == ANALOG_INPUT_INSTANCE) ||
         (objectType == OBJECT_TYPE_ANALOG_OUTPUT && objectInstance == ANALOG_OUTPUT_INSTANCE))) {
        *value = ENGINEERING_UNITS_DEGREES_CELSIUS;
        return true;
    }
    if (objectType == OBJECT_TYPE_NETWORK_PORT &&
        objectInstance == NETWORK_PORT_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_BACNET_IP_MODE) {
        *value = BACNET_IP_MODE_NORMAL; // not foreign-device, not BBMD
        return true;
    }
    return false;
}

// UNSIGNED INTEGER - the Multi-State Input's Present_Value, and the Device's
// Vendor_Identifier (the stack also uses Vendor_Identifier to build I-Am).
bool GetPropertyUnsignedInteger(const uint32_t deviceInstance, const uint16_t objectType,
                                const uint32_t objectInstance, const uint32_t propertyIdentifier,
                                uint32_t* value, const bool useArrayIndex,
                                const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)errorCode;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    // The IPv6 / MS/TP Network Port's numbers, and the MS/TP Max_APDU (section 2).
    if (GetDataLinkPortUnsigned(objectType, objectInstance, propertyIdentifier, useArrayIndex, propertyArrayIndex,
                                value)) {
        return true;
    }
#ifdef BBC_WITH_SC
    // The BACnet/SC certificate File objects (Files 2-5): File_Size is the size
    // of the certificate file on disk.
    if (IsScCertificateFile(objectType, objectInstance) && propertyIdentifier == PROPERTY_IDENTIFIER_FILE_SIZE) {
        return ScNode::GetCertificateFileSize(objectInstance, value);
    }
#endif
    if (objectType == OBJECT_TYPE_MULTI_STATE_INPUT &&
        objectInstance == MULTI_STATE_INPUT_INSTANCE) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
            *value = 1; // state 1 (valid range is 1..Number_Of_States)
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_NUMBER_OF_STATES) {
            *value = MULTI_STATE_INPUT_NUMBER_OF_STATES; // required property
            return true;
        }
        // State_Text is an array. The stack asks for its LENGTH here (array
        // index 0) before reading each element via GetPropertyCharString.
        if (propertyIdentifier == PROPERTY_IDENTIFIER_STATE_TEXT &&
            useArrayIndex && propertyArrayIndex == 0) {
            *value = MULTI_STATE_INPUT_NUMBER_OF_STATES;
            return true;
        }
    }
    if (objectType == OBJECT_TYPE_DEVICE && objectInstance == g_deviceInstance &&
        propertyIdentifier == PROPERTY_IDENTIFIER_VENDOR_IDENTIFIER) {
        *value = VENDOR_IDENTIFIER;
        return true;
    }
    if (objectType == OBJECT_TYPE_NETWORK_PORT && objectInstance == NETWORK_PORT_INSTANCE) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_REFERENCE_PORT) {
            *value = NETWORK_PORT_REFERENCE_PORT_NONE;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_BACNET_IP_UDP_PORT) {
            *value = g_bacnetIpUdpPort;
            return true;
        }
    }
    // Multi-State Output (commandable): Present_Value is an unsigned state number
    // driven through the Priority_Array. Serve the array slots, Relinquish_Default,
    // and the required Number_Of_States.
    const Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && objectType == OBJECT_TYPE_MULTI_STATE_OUTPUT) {
        bool slotIsSet = false;
        double slotValue = 0.0;
        if (ReadPrioritySlot(c, propertyIdentifier, useArrayIndex, propertyArrayIndex,
                             &slotIsSet, &slotValue)) {
            if (!slotIsSet) {
                return false;
            }
            *value = (uint32_t)slotValue;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_RELINQUISH_DEFAULT) {
            *value = (uint32_t)c->relinquishDefault;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_NUMBER_OF_STATES) {
            *value = MULTI_STATE_OUTPUT_NUMBER_OF_STATES;
            return true;
        }
    }
    // Ivory (File 1) - File_Size is REQUIRED with no stack default.
    if (objectType == OBJECT_TYPE_FILE && objectInstance == FILE_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_FILE_SIZE) {
        *value = g_fileDataLength;
        return true;
    }
    return false;
}

// BOOLEAN - Out_Of_Service is a required property of every input object and of
// the Network Port. This is a read-only sensor, so nothing is ever out of
// service: always false.
bool GetPropertyBool(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     bool* value, const bool useArrayIndex,
                     const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)errorCode;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    // Commandable outputs: the stack asks "is this Priority_Array slot null?" with
    // the boolean getter. Answer true (1) for a relinquished slot, false (0) for a
    // commanded one. This is how the stack knows which slots to skip when computing
    // Present_Value and how it encodes the NULLs in a ReadProperty of the array.
    const Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && propertyIdentifier == PROPERTY_IDENTIFIER_PRIORITY_ARRAY &&
        useArrayIndex && propertyArrayIndex >= 1 &&
        propertyArrayIndex <= BACNET_PRIORITY_ARRAY_SIZE) {
        *value = !c->isSet[propertyArrayIndex - 1];
        return true;
    }
    // Out_Of_Service is a required property of every input and output object and of
    // the Network Port. This example never takes anything out of service: false.
    if (propertyIdentifier == PROPERTY_IDENTIFIER_OUT_OF_SERVICE &&
        (objectType == OBJECT_TYPE_ANALOG_INPUT ||
         objectType == OBJECT_TYPE_BINARY_INPUT ||
         objectType == OBJECT_TYPE_MULTI_STATE_INPUT ||
         objectType == OBJECT_TYPE_ANALOG_OUTPUT ||
         objectType == OBJECT_TYPE_BINARY_OUTPUT ||
         objectType == OBJECT_TYPE_MULTI_STATE_OUTPUT ||
         objectType == OBJECT_TYPE_ANALOG_VALUE ||
         objectType == OBJECT_TYPE_NETWORK_PORT ||
         objectType == OBJECT_TYPE_SCHEDULE ||
         objectType == OBJECT_TYPE_CALENDAR)) {
        *value = false;
        return true;
    }
#ifdef BBC_WITH_SC
    // The BACnet/SC certificate File objects: never archived; the certificate
    // signing request is read-only (the device makes it), the rest are written
    // by a client to install new certificates.
    if (IsScCertificateFile(objectType, objectInstance)) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_ARCHIVE) {
            *value = false;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_READ_ONLY) {
            *value = ScNode::IsCertificateFileReadOnly(objectInstance);
            return true;
        }
    }
#endif
    // Ivory (File 1) - Archive (writable, DM-BR-B configuration-file marker) and
    // Read_Only are both REQUIRED with no stack default.
    if (objectType == OBJECT_TYPE_FILE && objectInstance == FILE_INSTANCE) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_ARCHIVE) {
            *value = g_fileArchive;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_READ_ONLY) {
            *value = false; // this example's File is writable (AddFileObject isWritable=true)
            return true;
        }
    }
    return false;
}

// OCTET STRING - the Network Port's BACnet/IP addressing. The stack cannot know
// the host's IP, so the application must supply IP_Address and IP_Subnet_Mask
// (and IP_Default_Gateway). Each is four octets. The stack also reads IP_Address
// (with BACnet_IP_UDP_Port) to build the port's six-octet MAC_Address.
bool GetPropertyOctetString(const uint32_t deviceInstance, const uint16_t objectType,
                            const uint32_t objectInstance, const uint32_t propertyIdentifier,
                            uint8_t* value, uint32_t* valueElementCount,
                            const uint32_t maxElementCount, const bool useArrayIndex,
                            const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)errorCode;
    // The IPv6 port's addresses and the MS/TP port's MAC_Address (section 2).
    if (deviceInstance == g_deviceInstance &&
        GetDataLinkPortOctetString(objectType, objectInstance, propertyIdentifier, useArrayIndex, propertyArrayIndex,
                                   value, valueElementCount, maxElementCount)) {
        return true;
    }
    // The BACnet/IP port "Vermilion" - only when BACnet/IP is the data link.
    if (deviceInstance != g_deviceInstance || g_options.dataLink != DataLink::IPv4 ||
        objectType != OBJECT_TYPE_NETWORK_PORT ||
        objectInstance != NETWORK_PORT_INSTANCE ||
        maxElementCount < 4) {
        return false;
    }
    const uint8_t* source = NULL;
    switch (propertyIdentifier) {
        case PROPERTY_IDENTIFIER_IP_ADDRESS:         source = g_ipAddress; break;
        case PROPERTY_IDENTIFIER_IP_SUBNET_MASK:     source = g_ipSubnetMask; break;
        case PROPERTY_IDENTIFIER_IP_DEFAULT_GATEWAY: source = g_ipDefaultGateway; break;
        default: return false;
    }
    memcpy(value, source, 4);
    *valueElementCount = 4;
    return true;
}

// Small helper: copy a C string into the stack's character-string buffer and
// set the element count + encoding. Returns true (so callers can `return`).
static bool ReturnCharacterString(const char* text, char* value,
                                  uint32_t* valueElementCount,
                                  const uint32_t maxElementCount,
                                  uint8_t* encodingType) {
    uint32_t length = (uint32_t)strlen(text);
    // The stack holds at most maxElementCount - 1 octets: a string that fills the
    // whole buffer is refused, so cut it one octet shorter.
    if (maxElementCount > 0 && length >= maxElementCount) {
        // maxElementCount is the stack's character-string limit: 256 on a
        // full build, 64 with STACK_OPTION_TARGET_EMBEDDED. A string longer
        // than that can make the whole read fail before this point, so do not
        // rely on this clamp: keep every served string under the limit, and
        // warn loudly here if one is not.
        printf("Warning: property value %u chars, longer than the stack's "
               "%u-char buffer - truncating (and the read may fail).\n",
               (unsigned)length, (unsigned)maxElementCount);
        length = maxElementCount - 1;
    }
    memcpy(value, text, length);
    *valueElementCount = length;
    *encodingType = CHARACTER_STRING_ENCODING_UTF8;
    return true;
}

// CHARACTER STRING - Object_Name for each object, and the device Description.
bool GetPropertyCharString(const uint32_t deviceInstance, const uint16_t objectType,
                           const uint32_t objectInstance, const uint32_t propertyIdentifier,
                           char* value, uint32_t* valueElementCount,
                           const uint32_t maxElementCount, uint8_t* encodingType,
                           const bool useArrayIndex, const uint32_t propertyArrayIndex,
                           uint32_t* errorCode) {
    if (deviceInstance != g_deviceInstance) {
        return false;
    }

    // State_Text (optional) - one label per state of the Multi-State Input. It is
    // a BACnet array, so the stack asks for one element at a time by index
    // (1..Number_Of_States). Present_Value 1 -> "On", 2 -> "Off", 3 -> "Auto".
    if (objectType == OBJECT_TYPE_MULTI_STATE_INPUT &&
        objectInstance == MULTI_STATE_INPUT_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_STATE_TEXT && useArrayIndex) {
        static const char* const stateText[] = { "On", "Off", "Auto" };
        if (propertyArrayIndex >= 1 && propertyArrayIndex <= MULTI_STATE_INPUT_NUMBER_OF_STATES) {
            return ReturnCharacterString(stateText[propertyArrayIndex - 1], value,
                                         valueElementCount, maxElementCount, encodingType);
        }
        // The one place in this file where naming an error is clearly right: the
        // client asked for State_Text[n] and this object has no element n. That
        // is not "no opinion" - it is a wrong read, and the spec has a code for
        // it. Without this the client would silently receive an empty string.
        *errorCode = ERROR_CODE_INVALID_ARRAY_INDEX;
        return false;
    }

    // Object_Name - the colour name for each object.
    if (propertyIdentifier == PROPERTY_IDENTIFIER_OBJECT_NAME) {
        if (objectType == OBJECT_TYPE_DEVICE && objectInstance == g_deviceInstance) {
            return ReturnCharacterString(g_deviceName, value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_ANALOG_INPUT && objectInstance == ANALOG_INPUT_INSTANCE) {
            return ReturnCharacterString("Bronze", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_BINARY_INPUT && objectInstance == BINARY_INPUT_INSTANCE) {
            return ReturnCharacterString("Emerald", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_MULTI_STATE_INPUT && objectInstance == MULTI_STATE_INPUT_INSTANCE) {
            return ReturnCharacterString("Hot Pink", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_ANALOG_OUTPUT && objectInstance == ANALOG_OUTPUT_INSTANCE) {
            return ReturnCharacterString("Chartreuse", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_BINARY_OUTPUT && objectInstance == BINARY_OUTPUT_INSTANCE) {
            return ReturnCharacterString("Fuchsia", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_ANALOG_VALUE && objectInstance == ANALOG_VALUE_INSTANCE) {
            return ReturnCharacterString("Diamond", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_NOTIFICATION_CLASS && objectInstance == NOTIFICATION_CLASS_INSTANCE) {
            return ReturnCharacterString("Crimson", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_MULTI_STATE_OUTPUT && objectInstance == MULTI_STATE_OUTPUT_INSTANCE) {
            return ReturnCharacterString("Indigo", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_NETWORK_PORT && objectInstance == NETWORK_PORT_INSTANCE) {
            return ReturnCharacterString("Vermilion", value, valueElementCount, maxElementCount, encodingType);
        }
        // "Cerulean" / "Amber" / "Teal" - the IPv6, MS/TP or BACnet/SC port.
        const char* dataLinkPortName = DataLinkPortName(objectType, objectInstance);
        if (dataLinkPortName != NULL) {
            return ReturnCharacterString(dataLinkPortName, value, valueElementCount, maxElementCount, encodingType);
        }
#ifdef BBC_WITH_SC
        if (IsScCertificateFile(objectType, objectInstance)) {
            return ReturnCharacterString(ScNode::CertificateFileName(objectInstance), value, valueElementCount,
                                         maxElementCount, encodingType);
        }
#endif
        if (objectType == OBJECT_TYPE_SCHEDULE && objectInstance == SCHEDULE_INSTANCE) {
            return ReturnCharacterString("Saffron", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_CALENDAR && objectInstance == CALENDAR_INSTANCE) {
            return ReturnCharacterString("Cream", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_FILE && objectInstance == FILE_INSTANCE) {
            return ReturnCharacterString("Ivory", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_TREND_LOG && objectInstance == TREND_LOG_INSTANCE) {
            return ReturnCharacterString("Lilac", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_TREND_LOG_MULTIPLE && objectInstance == TREND_LOG_MULTIPLE_INSTANCE) {
            return ReturnCharacterString("Magenta", value, valueElementCount, maxElementCount, encodingType);
        }
    }
    // Ivory (File 1) - File_Type is REQUIRED with no stack default.
    if (objectType == OBJECT_TYPE_FILE && objectInstance == FILE_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_FILE_TYPE) {
        return ReturnCharacterString("application/octet-stream", value, valueElementCount,
                                     maxElementCount, encodingType);
    }
    // The BACnet/SC certificate files are PEM text.
    if (IsScCertificateFile(objectType, objectInstance) && propertyIdentifier == PROPERTY_IDENTIFIER_FILE_TYPE) {
        return ReturnCharacterString("application/x-pem-file", value, valueElementCount, maxElementCount,
                                     encodingType);
    }

    // The remaining strings are all on the Device object - its identity, read
    // by clients and used to populate the device's I-Am / object list.
    if (objectType == OBJECT_TYPE_DEVICE && objectInstance == g_deviceInstance) {
        switch (propertyIdentifier) {
            case PROPERTY_IDENTIFIER_DESCRIPTION:
                return ReturnCharacterString(DEVICE_DESCRIPTION, value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_VENDOR_NAME:
                return ReturnCharacterString(VENDOR_NAME, value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_MODEL_NAME:
                return ReturnCharacterString(MODEL_NAME, value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_FIRMWARE_REVISION:
                return ReturnCharacterString(g_firmwareRevision.c_str(), value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_APPLICATION_SOFTWARE_VERSION:
                return ReturnCharacterString(APP_VERSION, value, valueElementCount, maxElementCount, encodingType);
            default:
                break;
        }
    }

    return false;
}

// The Device's Local_Time / Local_Date (DM-TS-B, DM-UTC-B): the stack does not
// invent either of these if the app declines (see the top of this section) - a
// device that never serves them reads back Error: read-access-denied, and a
// client reads them to confirm a TimeSynchronization took. This example claims
// both BIBBs, so it answers them.
//
// They are this device's local clock: the host's wall clock plus
// common/'s clock offset, the correction the last TimeSynchronization or
// UTCTimeSynchronization applied (SetSystemTime below). The stack's Schedule and
// Calendar engines evaluate against these two properties, so a time sync moves
// Saffron and Cream. common/ hands the stack the same clock (its GetSystemTime
// callback), so the Trend Logs' records and their time-change record, and event
// time stamps, follow the sync too. A real device would set its RTC instead of
// keeping an offset.

// The device clock now: the host clock plus the last time sync's correction.
static time_t DeviceNow() {
    return CASExampleHelper::GetDeviceTime();
}

// A device-clock time as a local date and time.
static bool DeviceLocalTm(const time_t deviceTime, struct tm* out) {
#if defined(_WIN32)
    return localtime_s(out, &deviceTime) == 0;
#else
    return localtime_r(&deviceTime, out) != NULL;
#endif
}

static bool GetCurrentLocalTm(struct tm* out) {
    return DeviceLocalTm(DeviceNow(), out);
}

// File 1 (Ivory) has changed: its data was written, or its File_Size was. Its
// Modification_Date is the last time that happened (135-2024 cl. 12.13.7), on
// the same clock as the Device's Local_Date and Local_Time. It is also set when
// the object is created (AddBackupFile).
static void FileModified() {
    g_fileModificationTime = DeviceNow();
}

// Ivory (File 1) - Modification_Date's Time half: when the file last changed.
bool GetPropertyTime(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     uint8_t* hour, uint8_t* minute, uint8_t* second, uint8_t* hundredthSecond,
                     const bool useArrayIndex, const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    (void)errorCode;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    if (objectType == OBJECT_TYPE_FILE && objectInstance == FILE_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_MODIFICATION_DATE) {
        struct tm modified;
        if (!DeviceLocalTm(g_fileModificationTime, &modified)) {
            return false;
        }
        *hour = (uint8_t)modified.tm_hour;
        *minute = (uint8_t)modified.tm_min;
        *second = (uint8_t)modified.tm_sec;
        *hundredthSecond = 0;
        return true;
    }
#ifdef BBC_WITH_SC
    // A certificate File's Modification_Date: when the file on disk last changed.
    struct tm modifiedUtc;
    if (IsScCertificateFile(objectType, objectInstance) && propertyIdentifier == PROPERTY_IDENTIFIER_MODIFICATION_DATE &&
        ScNode::GetCertificateFileModified(objectInstance, &modifiedUtc)) {
        *hour = (uint8_t)modifiedUtc.tm_hour;
        *minute = (uint8_t)modifiedUtc.tm_min;
        *second = (uint8_t)modifiedUtc.tm_sec;
        *hundredthSecond = 0;
        return true;
    }
#endif
    if (objectType == OBJECT_TYPE_DEVICE && objectInstance == g_deviceInstance &&
        propertyIdentifier == PROPERTY_IDENTIFIER_LOCAL_TIME) {
        struct tm nowTm;
        if (!GetCurrentLocalTm(&nowTm)) {
            return false;
        }
        *hour = (uint8_t)nowTm.tm_hour;
        *minute = (uint8_t)nowTm.tm_min;
        *second = (uint8_t)nowTm.tm_sec;
        *hundredthSecond = 0;
        return true;
    }
    return false;
}

// Ivory (File 1) - Modification_Date's Date half: when the file last changed.
bool GetPropertyDate(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     uint8_t* yearMinus1900, uint8_t* month, uint8_t* day, uint8_t* weekday,
                     const bool useArrayIndex, const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    (void)errorCode;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    if (objectType == OBJECT_TYPE_FILE && objectInstance == FILE_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_MODIFICATION_DATE) {
        struct tm modified;
        if (!DeviceLocalTm(g_fileModificationTime, &modified)) {
            return false;
        }
        *yearMinus1900 = (uint8_t)modified.tm_year;
        *month = (uint8_t)(modified.tm_mon + 1);
        *day = (uint8_t)modified.tm_mday;
        *weekday = (uint8_t)(((modified.tm_wday + 6) % 7) + 1);  // tm: 0=Sunday; BACnet: 1=Monday
        return true;
    }
#ifdef BBC_WITH_SC
    struct tm modifiedUtc;
    if (IsScCertificateFile(objectType, objectInstance) && propertyIdentifier == PROPERTY_IDENTIFIER_MODIFICATION_DATE &&
        ScNode::GetCertificateFileModified(objectInstance, &modifiedUtc)) {
        *yearMinus1900 = (uint8_t)modifiedUtc.tm_year;
        *month = (uint8_t)(modifiedUtc.tm_mon + 1);
        *day = (uint8_t)modifiedUtc.tm_mday;
        *weekday = (uint8_t)(((modifiedUtc.tm_wday + 6) % 7) + 1);  // tm: 0=Sunday; BACnet: 1=Monday
        return true;
    }
#endif
    if (objectType == OBJECT_TYPE_DEVICE && objectInstance == g_deviceInstance &&
        propertyIdentifier == PROPERTY_IDENTIFIER_LOCAL_DATE) {
        struct tm nowTm;
        if (!GetCurrentLocalTm(&nowTm)) {
            return false;
        }
        *yearMinus1900 = (uint8_t)nowTm.tm_year;
        *month = (uint8_t)(nowTm.tm_mon + 1);
        *day = (uint8_t)nowTm.tm_mday;
        // struct tm's tm_wday is 0=Sunday..6=Saturday; BACnet's BACnetWeekday
        // is 1=Monday..7=Sunday (ANSI/ASHRAE 135 Clause 21).
        *weekday = (uint8_t)(((nowTm.tm_wday + 6) % 7) + 1);
        return true;
    }
    return false;
}

// -----------------------------------------------------------------------------
// 4. Property Set callbacks: accept a client's WriteProperty (DS-WP-B)
//
// The stack calls these when a client sends WriteProperty to a commandable
// output's Present_Value. The value arrives already decoded into the matching
// data type, together with the priority (1..16) the client wrote at. We store it
// in the object's Priority_Array; the stack recomputes Present_Value from the
// array on the next read. A WriteProperty of NULL relinquishes a slot and arrives
// through SetPropertyNull instead. File 1 (Ivory)'s File_Size and Archive, and
// the MS/TP Network Port's settings, are written here too.
//
// Return true when we accept the write; return false (optionally setting
// *errorCode) to reject it, and the stack answers with a BACnet Error-PDU.
// -----------------------------------------------------------------------------

// REAL write - Analog Output 1 (Chartreuse) Present_Value.
bool SetPropertyReal(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     const float value, const bool useArrayIndex,
                     const uint32_t propertyArrayIndex, const uint8_t priority,
                     uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    (void)errorCode;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    // Analog Value 1 "Diamond" is NOT written here: its Present_Value is the value
    // this controller reads from the peer (section 9), so it is read-only on the
    // network. See UpdateDiamondFromPeer() for how a new value reaches the stack.
    Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && objectType == OBJECT_TYPE_ANALOG_OUTPUT &&
        propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        // An Analog Output accepts any REAL here. A real device that models the
        // optional Min_Pres_Value / Max_Pres_Value properties would reject an
        // out-of-band value with value-out-of-range, exactly as the Binary and
        // Multi-State Output setters below do for their fixed ranges:
        //     if (value < g_min || value > g_max) {
        //         *errorCode = ERROR_CODE_VALUE_OUT_OF_RANGE; return false;
        //     }
        CommandWrite(c, priority, (double)value);
        printf("WriteProperty: Analog Output %u (Chartreuse) <- %.2f @ priority %u\n",
               objectInstance, value, EffectivePriority(priority));
        return true;
    }
    return false;
}

// ENUMERATED write - Binary Output 1 (Fuchsia) Present_Value (0/1).
bool SetPropertyEnumerated(const uint32_t deviceInstance, const uint16_t objectType,
                           const uint32_t objectInstance, const uint32_t propertyIdentifier,
                           const uint32_t value, const bool useArrayIndex,
                           const uint32_t propertyArrayIndex, const uint8_t priority,
                           uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && objectType == OBJECT_TYPE_BINARY_OUTPUT &&
        propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        // A Binary Output's Present_Value is 0 (inactive) or 1 (active). Reject
        // anything else with value-out-of-range - validating the written value is
        // part of being a conformant DS-WP-B device.
        if (value > 1) {
            *errorCode = ERROR_CODE_VALUE_OUT_OF_RANGE;
            return false;
        }
        CommandWrite(c, priority, (double)value);
        printf("WriteProperty: Binary Output %u (Fuchsia) <- %s @ priority %u\n",
               objectInstance, value ? "active" : "inactive", EffectivePriority(priority));
        return true;
    }
    return false;
}

// UNSIGNED write - Multi-State Output 1 (Indigo) Present_Value (state 1..3), and
// File 1 (Ivory)'s File_Size.
bool SetPropertyUnsignedInteger(const uint32_t deviceInstance, const uint16_t objectType,
                                const uint32_t objectInstance, const uint32_t propertyIdentifier,
                                const uint32_t value, const bool useArrayIndex,
                                const uint32_t propertyArrayIndex, const uint8_t priority,
                                uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    // The MS/TP port's Max_Master / Max_Info_Frames, at activation (section 2).
    if (IsDataLinkPort(objectType, objectInstance, DataLink::MSTP)) {
        return SetDataLinkPortUnsigned(objectType, objectInstance, propertyIdentifier, value, errorCode);
    }
    // A client-written Network_Number on the other ports, at activation: the
    // stack holds and serves it; refusing it here would fail the activation
    // after ReinitializeDevice already accepted it (see SetDataLinkPortUnsigned).
    if (objectType == OBJECT_TYPE_NETWORK_PORT && objectInstance == ActiveNetworkPortInstance() &&
        propertyIdentifier == PROPERTY_IDENTIFIER_NETWORK_NUMBER) {
        return true;
    }
#ifdef BBC_WITH_SC
    // A certificate File's File_Size: a client writes 0 to empty the file before
    // writing a new certificate into it.
    if (IsScCertificateFile(objectType, objectInstance) && propertyIdentifier == PROPERTY_IDENTIFIER_FILE_SIZE) {
        return ScNode::ResizeCertificateFile(objectInstance, value, errorCode);
    }
#endif
    // File 1 (Ivory)'s File_Size. A stream-access file whose size changes when it
    // is written must have a writable File_Size (135-2024 cl. 12.13.6); the stack
    // makes it writable for a writable stream-access File object, and the write
    // lands here. A smaller value truncates the file and 0 empties it (the File
    // object stays); a larger one extends it with zero octets, up to the space
    // this device has (FILE_MAX_SIZE).
    if (objectType == OBJECT_TYPE_FILE && objectInstance == FILE_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_FILE_SIZE) {
        if (value > FILE_MAX_SIZE) {
            *errorCode = ERROR_CODE_VALUE_OUT_OF_RANGE;
            return false;
        }
        if (value > g_fileDataLength) {
            memset(g_fileData + g_fileDataLength, 0, value - g_fileDataLength);
        }
        g_fileDataLength = value;
        FileModified();
        printf("WriteProperty: Ivory (File 1) File_Size <- %u\n", value);
        return true;
    }
    Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && objectType == OBJECT_TYPE_MULTI_STATE_OUTPUT &&
        propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        // A Multi-State Output's Present_Value is a state number in 1..Number_Of_States.
        // Reject anything outside that range with value-out-of-range.
        if (value < 1 || value > MULTI_STATE_OUTPUT_NUMBER_OF_STATES) {
            *errorCode = ERROR_CODE_VALUE_OUT_OF_RANGE;
            return false;
        }
        CommandWrite(c, priority, (double)value);
        printf("WriteProperty: Multi-State Output %u (Indigo) <- state %u @ priority %u\n",
               objectInstance, value, EffectivePriority(priority));
        return true;
    }
    return false;
}

// NULL write - relinquish a commandable output's Present_Value at a priority. The
// stack routes a WriteProperty of NULL here (one callback for every data type).
bool SetPropertyNull(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     const bool useArrayIndex, const uint32_t propertyArrayIndex,
                     const uint8_t priority, uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    (void)errorCode;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        CommandRelinquish(c, priority);
        printf("WriteProperty: relinquished %s %u @ priority %u\n",
               objectType == OBJECT_TYPE_ANALOG_OUTPUT ? "Analog Output" :
               objectType == OBJECT_TYPE_BINARY_OUTPUT ? "Binary Output" :
               "Multi-State Output",
               objectInstance, EffectivePriority(priority));
        return true;
    }
    return false;
}

// Ivory (File 1)'s Archive (135-2024 cl. 12.13.8, writable) - the operator
// marks a file as archived; this example just stores the flag.
bool SetPropertyBool(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     const bool value, const bool useArrayIndex,
                     const uint32_t propertyArrayIndex, const uint8_t priority,
                     uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    (void)priority;
    (void)errorCode;
    if (deviceInstance != g_deviceInstance || objectType != OBJECT_TYPE_FILE ||
        objectInstance != FILE_INSTANCE || propertyIdentifier != PROPERTY_IDENTIFIER_ARCHIVE) {
        return false;
    }
    g_fileArchive = value;
    printf("WriteProperty: Ivory (File 1) Archive <- %s\n", value ? "true" : "false");
    return true;
}

// -----------------------------------------------------------------------------
// 5. DeviceCommunicationControl and ReinitializeDevice: password-checked device
//    management (DM-DCC-B, DM-RD-B, DM-BR-B)
//    https://bacnetstack.com/documentation/using-the-stack/device-communication-control/
//    https://bacnetstack.com/documentation/using-the-stack/reinitialize-device/
//
// A management station sends DeviceCommunicationControl to tell a device to stop
// or resume initiating messages - useful to quiet a noisy device during
// commissioning - and ReinitializeDevice to restart it, to apply pending Network
// Port changes, or to step it through a backup or a restore. The CAS BACnet Stack
// runs the enable/disable state machine (and the optional re-enable timer), the
// restart exchange and the backup/restore sequence; these callbacks check the
// optional password and tell the application what was asked.
//
// Return true to accept. On a false return, set *errorCode to the error you
// mean, on every path. If you leave it unset, DeviceCommunicationControl answers
// SECURITY / password-failure (the stack presets that code) and
// ReinitializeDevice answers SERVICES / service-request-denied.
// DeviceCommunicationControl sends optional-functionality-not-supported and
// service-request-denied as SERVICES errors, and any other code as SECURITY /
// password-failure.
// -----------------------------------------------------------------------------

// DeviceCommunicationControl (DM-DCC-B).
//
//   enableDisable: 0 = enable (resume), 1 = disable (stop initiating AND
//                  responding), 2 = disable-initiation (keep responding).
//   useTimeDuration/timeDuration: if set, the device auto-re-enables after
//                  timeDuration minutes. The stack handles that timer.
//
// NOTE (Protocol_Revision >= 20): the plain "disable" value (1) is DEPRECATED.
// Even if this callback accepts it, the stack rejects the request with
// service-request-denied - the standard now expects "disable-initiation" (2)
// (the device keeps answering reads but stops initiating). So at revision 30
// only enable (0) and disable-initiation (2) actually take effect.
bool DeviceCommunicationControl(const uint32_t deviceInstance, const uint8_t enableDisable,
                                const char* password, const uint8_t passwordLength,
                                const bool useTimeDuration, const uint16_t timeDuration,
                                uint32_t* errorCode) {
    if (deviceInstance != g_deviceInstance) {
        // Not our device. Set *errorCode on every false return (section 5 header).
        *errorCode = ERROR_CODE_OPTIONAL_FUNCTIONALITY_NOT_SUPPORTED;
        return false;
    }
    // On a mismatch, password-failure: the stack pairs that code with Error Class
    // SECURITY (clause 16.1.1.3.1). The password crosses the wire in plaintext:
    // a guard against accidents, not a security boundary.
    if (!CASExampleHelper::PasswordMatches(password, passwordLength, g_dccPassword)) {
        printf("DeviceCommunicationControl: REJECTED (password failure)\n");
        *errorCode = ERROR_CODE_PASSWORD_FAILURE;
        return false;
    }

    // NOTE: the stack applies the deprecation rule AFTER this callback. For the
    // deprecated plain "disable" (1) at Protocol_Revision >= 20 it overrides our
    // acceptance and answers service-request-denied - so the line we print for
    // that case reflects the request received, not a state the device entered.
    const char* action = (enableDisable == DCC_ENABLE) ? "enable (resume communication)" :
                         (enableDisable == DCC_DISABLE) ? "disable (1) - DEPRECATED, the stack will reject this" :
                         (enableDisable == DCC_DISABLE_INITIATION) ? "disable-initiation (keep responding)" :
                         "unknown";
    if (useTimeDuration) {
        printf("DeviceCommunicationControl: %s for %u minute(s)\n", action, timeDuration);
    } else {
        printf("DeviceCommunicationControl: %s (indefinitely)\n", action);
    }
    // Accept. Nothing to write to *errorCode on the success path.
    return true;
}

// ReinitializeDevice (DM-RD-B) - ALSO the DM-BR-B backup/restore state machine
// entry point. reinitializedState: 0=COLDSTART, 1=WARMSTART, 2=STARTBACKUP,
// 3=ENDBACKUP, 4=STARTRESTORE, 5=ENDRESTORE, 6=ABORTRESTORE, 7=ACTIVATE_CHANGES
// (apply pending Network Port changes - see below). The stack itself
// drives the backup/restore sequence (calling the four Prepare/Complete
// callbacks below and moving Backup_And_Restore_State) once this callback
// ACCEPTS the request; accepting only means "password OK, proceed" - it does
// not do the backup/restore work itself. The stack handles the BACnet
// exchange; a real device would actually reboot/reset on COLD/WARMSTART. Here
// we just validate the password and acknowledge. Returns true to accept,
// false (+errorCode) to reject.
bool ReinitializeDevice(const uint32_t deviceInstance, const uint32_t reinitializedState,
                        const char* password, const uint32_t passwordLength,
                        uint32_t* errorCode) {
    if (deviceInstance != g_deviceInstance) {
        // Not our device. Set *errorCode on every false return (section 5 header).
        *errorCode = ERROR_CODE_OPTIONAL_FUNCTIONALITY_NOT_SUPPORTED;
        return false;
    }
    // Same password as DeviceCommunicationControl; it crosses the wire in plaintext.
    if (!CASExampleHelper::PasswordMatches(password, passwordLength, g_dccPassword)) {
        printf("ReinitializeDevice: REJECTED (password failure)\n");
        *errorCode = ERROR_CODE_PASSWORD_FAILURE;
        return false;
    }
    // NOTE: do NOT restart here. Returning true only tells the stack the request
    // was accepted - it encodes the SimpleACK, which does not go out on the wire
    // until a later BACnetStack_Tick(). Reboot/exit/reset at this point and the
    // ACK is never transmitted: the client times out and reports this device as
    // unresponsive even though it obeyed. So record a deadline, return, let the
    // ACK ship, and do the actual restart from the main loop.
    //
    // ACTIVATE_CHANGES (and WARMSTART) first apply what is PENDING. The stack
    // activates its own pending Network Port writes (the MS/TP port's Max_Master,
    // say) after this callback accepts; certificates written to the BACnet/SC
    // certificate Files are this example's to check and save - and if they would
    // leave the device unable to connect, the request is refused and nothing
    // changes.
#ifdef BBC_WITH_SC
    if (g_options.dataLink == DataLink::SC &&
        (reinitializedState == REINITIALIZE_STATE_ACTIVATE_CHANGES ||
         reinitializedState == REINITIALIZE_STATE_WARMSTART) &&
        !ScNode::ApplyStagedCertificates(errorCode)) {
        printf("ReinitializeDevice: REJECTED (the new certificates would not work)\n");
        return false;
    }
#endif
    if (reinitializedState == REINITIALIZE_STATE_ACTIVATE_CHANGES) {
        printf("ReinitializeDevice: ACTIVATE_CHANGES accepted (pending Network Port changes take effect)\n");
        return true;
    }
    if (reinitializedState == REINITIALIZE_STATE_COLDSTART) {
        printf("ReinitializeDevice: COLDSTART accepted (restarting in %u ms)\n",
               (unsigned)CASExampleHelper::RESTART_DELAY_MS);
        CASExampleHelper::RequestRestart(CASExampleHelper::RestartKind::Cold,
                                         CASExampleHelper::RESTART_DELAY_MS);
        return true;
    }
    if (reinitializedState == REINITIALIZE_STATE_WARMSTART) {
        printf("ReinitializeDevice: WARMSTART accepted (re-initializing in %u ms)\n",
               (unsigned)CASExampleHelper::RESTART_DELAY_MS);
        CASExampleHelper::RequestRestart(CASExampleHelper::RestartKind::Warm,
                                         CASExampleHelper::RESTART_DELAY_MS);
        return true;
    }
    if (reinitializedState == REINITIALIZE_STATE_STARTBACKUP || reinitializedState == REINITIALIZE_STATE_ENDBACKUP ||
        reinitializedState == REINITIALIZE_STATE_STARTRESTORE || reinitializedState == REINITIALIZE_STATE_ENDRESTORE ||
        reinitializedState == REINITIALIZE_STATE_ABORTRESTORE) {
        printf("ReinitializeDevice: backup/restore state %u accepted (DM-BR-B)\n", reinitializedState);
        return true; // the stack's own backup/restore engine takes it from here
    }
    printf("ReinitializeDevice: state %u not supported\n", reinitializedState);
    *errorCode = ERROR_CODE_OPTIONAL_FUNCTIONALITY_NOT_SUPPORTED;
    return false;
}

// -----------------------------------------------------------------------------
// 6. Backup and restore: File 1's data and the backup/restore callbacks (DM-BR-B)
//
// File 1 (Ivory) is a small in-memory STREAM-access file. AtomicReadFile and
// AtomicWriteFile reach it through ReadFile / WriteFile; the stack calls the four
// Prepare/Complete callbacks as ReinitializeDevice steps it through a backup or
// a restore. The Network Port Command callback is here too: on the BACnet/SC
// port it touches the certificate Files.
// -----------------------------------------------------------------------------
bool ReadFile(const uint32_t deviceInstance, const uint32_t fileInstance, const uint32_t fileStart,
             const uint32_t requestedCount, uint8_t* fileData, uint32_t* fileDataLength,
             const uint32_t maxFileDataLength, bool* endOfFile, uint32_t* errorCode) {
    (void)errorCode;
#ifdef BBC_WITH_SC
    // The BACnet/SC certificate Files (2-5) are files in --sc-cert-dir.
    if (deviceInstance == g_deviceInstance && IsScCertificateFile(OBJECT_TYPE_FILE, fileInstance)) {
        return ScNode::ReadCertificateFile(fileInstance, fileStart, requestedCount, fileData, fileDataLength,
                                           maxFileDataLength, endOfFile);
    }
#endif
    if (deviceInstance != g_deviceInstance || fileInstance != FILE_INSTANCE) {
        return false;
    }
    if (fileStart >= g_fileDataLength) {
        *fileDataLength = 0;
        *endOfFile = true;
        return true;
    }
    uint32_t available = g_fileDataLength - fileStart;
    uint32_t toCopy = available;
    if (toCopy > requestedCount) toCopy = requestedCount;
    if (toCopy > maxFileDataLength) toCopy = maxFileDataLength;
    memcpy(fileData, g_fileData + fileStart, toCopy);
    *fileDataLength = toCopy;
    *endOfFile = (fileStart + toCopy >= g_fileDataLength);
    return true;
}

bool WriteFile(const uint32_t deviceInstance, const uint32_t fileInstance, const int32_t fileStart,
              const uint8_t* fileData, const uint32_t fileDataLength, int32_t* ackFileStart,
              uint32_t* errorCode) {
    (void)errorCode;
#ifdef BBC_WITH_SC
    // A new certificate written to a BACnet/SC certificate File is STAGED, not
    // used: ReinitializeDevice ACTIVATE_CHANGES checks it and puts it in place.
    if (deviceInstance == g_deviceInstance && IsScCertificateFile(OBJECT_TYPE_FILE, fileInstance)) {
        return ScNode::WriteCertificateFile(fileInstance, fileStart, fileData, fileDataLength, ackFileStart,
                                            errorCode);
    }
#endif
    if (deviceInstance != g_deviceInstance || fileInstance != FILE_INSTANCE) {
        return false;
    }
    uint32_t start =(fileStart == -1) ? g_fileDataLength : (uint32_t)fileStart;
    if (start + fileDataLength > FILE_MAX_SIZE) {
        return false;
    }
    memcpy(g_fileData + start, fileData, fileDataLength);
    if (start + fileDataLength > g_fileDataLength) {
        g_fileDataLength = start + fileDataLength;
    }
    FileModified();
    *ackFileStart = (int32_t)start;
    printf("WriteFile: Ivory <- %u byte(s) at offset %d\n", fileDataLength, (int)start);
    return true;
}

// Network Port Command (the Command property, cl. 12.56). The stack runs the
// command itself and asks the application only about the two that touch data
// the application holds:
//   DISCARD_CHANGES (1)   - throw away pending changes; on the BACnet/SC port that
//                           includes certificates written but not yet activated.
//   GENERATE_CSR_FILE (9) - the BACnet/SC port: a new key pair and certificate
//                           signing request (File 5).
// Every other command, and every other port, needs nothing from the application.
static const uint32_t NETWORK_PORT_COMMAND_DISCARD_CHANGES = 1;
bool NetworkPortCommand(const uint32_t deviceInstance, const uint32_t networkPortInstance, const uint32_t command,
                        uint32_t* errorCode) {
    if (deviceInstance != g_deviceInstance) {
        *errorCode = ERROR_CODE_OPTIONAL_FUNCTIONALITY_NOT_SUPPORTED;
        return false;
    }
#ifdef BBC_WITH_SC
    if (g_options.dataLink == DataLink::SC && networkPortInstance == SC_NETWORK_PORT_INSTANCE) {
        return ScNode::NetworkPortCommand(command, errorCode);
    }
#endif
    if (command == NETWORK_PORT_COMMAND_DISCARD_CHANGES) {
        printf("Network Port %u Command DISCARD_CHANGES\n", networkPortInstance);
        return true;  // the stack reverts its own pending values
    }
    *errorCode = ERROR_CODE_OPTIONAL_FUNCTIONALITY_NOT_SUPPORTED;
    return false;
}

bool PrepareBackup(const uint32_t deviceInstance) {
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    printf("PrepareBackup: staging Ivory's %u byte(s) for AtomicReadFile\n", g_fileDataLength);
    return true; // the demo payload (g_fileData) is already live; nothing more to stage
}
bool CompleteBackup(const uint32_t deviceInstance) {
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    printf("CompleteBackup: backup session ended\n");
    return true;
}
bool PrepareRestore(const uint32_t deviceInstance) {
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    printf("PrepareRestore: ready to accept AtomicWriteFile into Ivory\n");
    return true;
}
bool CompleteRestore(const uint32_t deviceInstance, const bool wasAborted) {
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    printf("CompleteRestore: restore session ended (wasAborted=%s), Ivory now %u byte(s)\n",
           wasAborted ? "true" : "false", g_fileDataLength);
    return true;
}

// -----------------------------------------------------------------------------
// 7. Time synchronisation and AcknowledgeAlarm (DM-TS-B, DM-UTC-B, AE-ACK-B)
//    https://bacnetstack.com/documentation/platforms/time/
//    https://bacnetstack.com/documentation/using-the-stack/cov-alarms-trends/
// -----------------------------------------------------------------------------

// SetSystemTime (DM-TS-B and DM-UTC-B). The stack executes both
// TimeSynchronization and UTCTimeSynchronization and, after converting UTC to
// local time for the UTC variant, calls this one callback so the application can
// set its clock. This example sets its device clock (common/'s SetClockOffsetSeconds):
// Local_Date / Local_Time, and with them Schedule 1 and Calendar 1, follow the
// synchronised time from the next read or tick. common/ hands the stack the same
// clock as its GetSystemTime callback, so the Trend Logs (their records and the
// time-change record a sync adds), notification time stamps and event time
// delays follow the sync too.
bool SetSystemTime(const uint32_t deviceInstance, const uint8_t year, const uint8_t month,
                   const uint8_t day, const uint8_t weekday, const uint8_t hour,
                   const uint8_t minute, const uint8_t second, const uint8_t hundrethSeconds) {
    (void)weekday;
    (void)hundrethSeconds;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    // A time sync names one specific moment; a wildcard (255) field cannot set a clock.
    const uint8_t UNSPECIFIED = 255;
    if (year == UNSPECIFIED || month == UNSPECIFIED || day == UNSPECIFIED ||
        hour == UNSPECIFIED || minute == UNSPECIFIED || second == UNSPECIFIED) {
        printf("SetSystemTime: ignored - the date or time has an unspecified field\n");
        return false;
    }
    // BACnet dates count years from 1900 (year value 0 == 1900), as struct tm does.
    struct tm requestedTm;
    memset(&requestedTm, 0, sizeof(requestedTm));
    requestedTm.tm_year = year;
    requestedTm.tm_mon = month - 1;
    requestedTm.tm_mday = day;
    requestedTm.tm_hour = hour;
    requestedTm.tm_min = minute;
    requestedTm.tm_sec = second;
    requestedTm.tm_isdst = -1; // let the C library decide whether DST applies
    const time_t requestedTime = mktime(&requestedTm);
    if (requestedTime == (time_t)-1) {
        printf("SetSystemTime: ignored - %04u-%02u-%02u %02u:%02u:%02u is not a valid local time\n",
               1900u + year, month, day, hour, minute, second);
        return false;
    }
    CASExampleHelper::SetClockOffsetSeconds((int64_t)(requestedTime - time(NULL)));
    printf("SetSystemTime: %04u-%02u-%02u %02u:%02u:%02u (device clock is now %lld s from the host clock)\n",
           1900u + year, month, day, hour, minute, second, (long long)CASExampleHelper::GetClockOffsetSeconds());
    return true;
}

// AcknowledgeAlarm (AE-ACK-B). An operator acknowledges an alarm the device
// reported. The stack tracks the acknowledged state; this callback lets the
// application react (and accept or reject). The callback carries a long argument
// list (the acknowledged event, its time stamp, the ack source, and the time of
// acknowledgement); this example only needs the object that was acked, so the
// other parameters are left UNNAMED - C++ lets you omit the name of a parameter
// you do not use, which is cleaner than a wall of (void) casts.
bool AcknowledgeAlarm(const uint32_t deviceInstance, const uint32_t /*acknowledgingProcessIdentifier*/,
                      const uint16_t eventObjectType, const uint32_t eventObjectInstance,
                      const uint16_t /*eventStateAcknowledged*/, const uint8_t /*eventTimeStampYear*/,
                      const uint8_t /*eventTimeStampMonth*/, const uint8_t /*eventTimeStampDay*/,
                      const uint8_t /*eventTimeStampWeekday*/, const uint8_t /*eventTimeStampHour*/,
                      const uint8_t /*eventTimeStampMinute*/, const uint8_t /*eventTimeStampSecond*/,
                      const uint8_t /*eventTimeStampHundrethSecond*/, const char* /*acknowledgementSource*/,
                      const uint32_t /*acknowledgementSourceLength*/, const uint8_t /*acknowledgementSourceEncoding*/,
                      const bool /*timeOfAcknowledgementIsTime*/, const bool /*timeOfAcknowledgementIsSequenceNumber*/,
                      const bool /*timeOfAcknowledgementIsDateTime*/, const uint8_t /*timeOfAcknowledgementYear*/,
                      const uint8_t /*timeOfAcknowledgementMonth*/, const uint8_t /*timeOfAcknowledgementDay*/,
                      const uint8_t /*timeOfAcknowledgementWeekday*/, const uint8_t /*timeOfAcknowledgementHour*/,
                      const uint8_t /*timeOfAcknowledgementMinute*/, const uint8_t /*timeOfAcknowledgementSecond*/,
                      const uint8_t /*timeOfAcknowledgementHundrethSecond*/,
                      const uint16_t /*timeOfAcknowledgementSequenceNumber*/, uint32_t* errorCode) {
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    // Only Analog Value 1 "Diamond" has an alarm in this example. Reject an ack for
    // anything else (a real device would also confirm the object is actually in the
    // acknowledged state). The stack pairs this code with the right error class.
    if (eventObjectType != OBJECT_TYPE_ANALOG_VALUE || eventObjectInstance != ANALOG_VALUE_INSTANCE) {
        printf("AcknowledgeAlarm: rejected for object (type %u, instance %u) - no such alarm\n",
               eventObjectType, eventObjectInstance);
        *errorCode = ERROR_CODE_VALUE_OUT_OF_RANGE;
        return false;
    }
    printf("AcknowledgeAlarm: Analog Value 1 (Diamond) alarm acknowledged\n");
    return true; // accept the acknowledgement
}

// -----------------------------------------------------------------------------
// 8. The transport's addressing, per data link
//
// The stack names every peer by a CONNECTION STRING - the data link's own address
// for it - and every message by the Network Port it travels on:
//
//   ipv4  IP[4] + UDP port[2], network order (6 octets)
//   ipv6  IPv6[16] + UDP port[2] - its B/IPv6 address (18 octets, Annex U); a
//         BACnet broadcast goes out with NO connection string, to the multicast
//         group FF02::BAC0 (SimpleUDP6::SendMulticast)
//   mstp  the one-octet station address (MAC); 0xFF is the broadcast
//   sc    the hub's URI: on BACnet/SC every message goes through the hub
//         (sc/ScNode.cpp)
// -----------------------------------------------------------------------------

// How many octets of an IP connection string are the address (the rest is the
// UDP port). Only meaningful on ipv4 / ipv6.
static uint8_t TransportAddressLength() {
    return g_options.dataLink == DataLink::IPv6 ? 16 : 4;
}

// How long an IP connection string is: the address, then the 2-octet UDP port.
static uint8_t TransportConnectionStringLength() {
    return (uint8_t)(TransportAddressLength() + 2);
}

// Is the data link one of the two UDP ones (which this example reads replies on)?
static bool IsIpDataLink() {
    return g_options.dataLink == DataLink::IPv4 || g_options.dataLink == DataLink::IPv6;
}

// A peer's address as text, for the log: a.b.c.d:port, or [ipv6]:port.
static const char* AddressText(const uint8_t* connectionString, char* text, const size_t textSize) {
    if (g_options.dataLink == DataLink::IPv6) {
        char digits[64] = "";
        size_t used = 0;
        for (int groupIndex = 0; groupIndex < 8; ++groupIndex) {
            used += (size_t)snprintf(digits + used, sizeof(digits) - used, groupIndex == 0 ? "%x" : ":%x",
                                     (unsigned)((connectionString[2 * groupIndex] << 8) | connectionString[2 * groupIndex + 1]));
        }
        snprintf(text, textSize, "[%s]:%u", digits, (unsigned)((connectionString[16] << 8) | connectionString[17]));
    } else {
        snprintf(text, textSize, "%u.%u.%u.%u:%u", connectionString[0], connectionString[1], connectionString[2],
                 connectionString[3], (unsigned)((connectionString[4] << 8) | connectionString[5]));
    }
    return text;
}

// Build the 6-octet BACnet/IP connection string for the LOCAL SUBNET BROADCAST:
// the directed broadcast address (IP | ~mask) followed by the UDP port in network
// byte order. (When the mask is 0.0.0.0 - the helper's fallback - this collapses to
// the limited broadcast 255.255.255.255.)
static void LocalBroadcastConnString(uint8_t out[6]) {
    out[0] = (uint8_t)(g_ipAddress[0] | ~g_ipSubnetMask[0]);
    out[1] = (uint8_t)(g_ipAddress[1] | ~g_ipSubnetMask[1]);
    out[2] = (uint8_t)(g_ipAddress[2] | ~g_ipSubnetMask[2]);
    out[3] = (uint8_t)(g_ipAddress[3] | ~g_ipSubnetMask[3]);
    out[4] = (uint8_t)(g_bacnetIpUdpPort >> 8);
    out[5] = (uint8_t)(g_bacnetIpUdpPort & 0xFF);
}

// The MS/TP broadcast station address.
static const uint8_t MSTP_BROADCAST_MAC_ADDRESS = 0xFF;

// -----------------------------------------------------------------------------
// 9. Reading another device's objects (DS-RP-A, DS-RPM-A)
//    https://bacnetstack.com/documentation/using-the-stack/acting-as-a-client/
//    https://bacnetstack.com/documentation/reference/xml-json-payloads/
//
// Sending a read is one call, BACnetStack_SendReadProperty(). Getting the VALUE
// back is the part to understand: the stack has no callback that hands an
// application the contents of a ReadProperty-ACK. It matches the answer to its
// own pending request (so it stops retrying) and that is all. The application
// sees the answer where every received byte passes through it anyway - the
// receive callback - and decodes the part it asked for.
//
// So this example owns its BACnet/IP socket (g_udp below) instead of letting
// common/ CASExampleHelper::SetupUDP() own it: its receive callback hands each
// datagram to the stack exactly as the helper's does, and ALSO looks at it in
// HandleReplyFromPeer(). For a general-purpose decoder use BACnetStack_DecodeAs()
// (JSON/XML, needs STACK_OPTION_DECODE_AS_*); this example decodes the two ACKs it
// asked for by hand, which keeps the build to the two commands in the README.
// -----------------------------------------------------------------------------

// One socket per IP data link; only the active data link's is opened.
static SimpleUDP g_udp;    // --datalink ipv4
static SimpleUDP6 g_udp6;  // --datalink ipv6

// The peer, as this controller knows it. bound = we have its BACnet/IP address,
// learned from its I-Am (HookIAm below).
struct RemotePeer {
    bool bound;
    uint8_t connectionString[18];         // IP[4] + UDP port[2] (BACnet/IP), or IPv6[16] + UDP port[2] (BACnet/IPv6), network order;
                                          // TransportConnectionStringLength() of them
    uint8_t readPropertyInvokeId;         // the outstanding ReadProperty, if any
    bool readPropertyPending;
    uint8_t readPropertyMultipleInvokeId; // the outstanding ReadPropertyMultiple, if any
    bool readPropertyMultiplePending;
    uint32_t pollCount;                   // even = ReadProperty, odd = ReadPropertyMultiple
    // DS-RPM-A fallback: the peer answered a ReadPropertyMultiple with Reject
    // unrecognized-service, so every poll uses ReadProperty until it binds again.
    bool readPropertyMultipleUnsupported;
    bool sensorFaultReported;            // the peer's own Status_Flags FAULT, from the last RPM
    std::chrono::steady_clock::time_point lastPoll;
    std::chrono::steady_clock::time_point lastAnswer; // any answer at all to one of our reads
};
static RemotePeer g_peer = {};

static uint32_t MillisecondsSince(std::chrono::steady_clock::time_point then) {
    return (uint32_t)std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - then).count();
}

static const char* ReliabilityName(uint32_t reliability) {
    switch (reliability) {
        case RELIABILITY_NO_FAULT_DETECTED:     return "no-fault-detected";
        case RELIABILITY_UNRELIABLE_OTHER:      return "unreliable-other";
        case RELIABILITY_COMMUNICATION_FAILURE: return "communication-failure";
        default:                                return "?";
    }
}

// Change Diamond's Reliability, and tell the stack, which re-derives Status_Flags
// (FAULT) and runs the event algorithm on the change.
static void SetDiamondReliability(uint32_t reliability) {
    if (g_diamondReliability == reliability) {
        return;
    }
    printf("PEER: Analog Value 1 (Diamond) Reliability %s -> %s\n",
           ReliabilityName(g_diamondReliability), ReliabilityName(reliability));
    g_diamondReliability = reliability;
    BACnetStack_UpdateValue(g_deviceInstance, OBJECT_TYPE_ANALOG_VALUE, ANALOG_VALUE_INSTANCE,
                            PROPERTY_IDENTIFIER_RELIABILITY);
}

// A good reading from the peer: Diamond takes it. BACnetStack_UpdateValue makes the
// stack re-run Diamond's OutOfRange algorithm against the new value, so the alarm
// follows the peer's sensor.
static void UpdateDiamondFromPeer(float humidity) {
    if (g_analogValue1Value != humidity) {
        printf("PEER: Analog Input %u of device %u = %.2f -> Analog Value 1 (Diamond)\n",
               REMOTE_ANALOG_INPUT_INSTANCE, REMOTE_DEVICE_INSTANCE, humidity);
        g_analogValue1Value = humidity;
        BACnetStack_UpdateValue(g_deviceInstance, OBJECT_TYPE_ANALOG_VALUE, ANALOG_VALUE_INSTANCE,
                                PROPERTY_IDENTIFIER_PRESENT_VALUE);
    }
}

// The peer announced itself (I-Am). The stack has already put its address in its
// own Device Address Binding table (that is what Schedule 1's remote write uses);
// this controller keeps its own copy to address its reads to.
void HookIAm(const uint32_t deviceIdentifier, const uint32_t maxApduLengthAccepted,
             const uint8_t segmentationSupported, const uint16_t vendorIdentifier,
             const uint8_t* connectionString, const uint8_t connectionStringLength,
             const uint32_t networkPortInstance, const uint16_t sourceNetwork,
             const uint8_t* sourceAddress, const uint8_t sourceAddressLength) {
    (void)maxApduLengthAccepted;
    (void)segmentationSupported;
    (void)vendorIdentifier;
    (void)networkPortInstance;
    (void)sourceAddress;
    (void)sourceAddressLength;
    // Only the peer, and only when it is on this network (no router in between:
    // a remote peer would need its DNET/DADR on every read, which this example
    // does not do). And only on BACnet/IP or BACnet/IPv6: the replies are decoded
    // from the UDP receive path (HandleReplyFromPeer below), which MS/TP and
    // BACnet/SC do not have in this example - see TODO.md.
    if (!IsIpDataLink() || deviceIdentifier != REMOTE_DEVICE_INSTANCE || sourceNetwork != 0 ||
        connectionStringLength != TransportConnectionStringLength()) {
        return;
    }
    if (!g_peer.bound || memcmp(g_peer.connectionString, connectionString, connectionStringLength) != 0) {
        memcpy(g_peer.connectionString, connectionString, connectionStringLength);
        char peerText[64];
        printf("PEER: device %u is at %s - polling its Analog Input %u\n",
               REMOTE_DEVICE_INSTANCE, AddressText(connectionString, peerText, sizeof(peerText)),
               REMOTE_ANALOG_INPUT_INSTANCE);
        // A device at a new address may be a different one: try
        // ReadPropertyMultiple again.
        g_peer.readPropertyMultipleUnsupported = false;
    }
    if (!g_peer.bound) {
        g_peer.bound = true;
        // Start the silence clock now, so a peer that announces itself and then
        // never answers is still caught.
        g_peer.lastAnswer = std::chrono::steady_clock::now();
        g_peer.lastPoll = g_peer.lastAnswer - std::chrono::milliseconds(REMOTE_POLL_INTERVAL_MILLISECONDS);
    }
}

// Pack one 15-octet element of BACnetStack_SendReadProperty()'s propertyArrays:
// flags, objectType (LE16), objectInstance (LE32), propertyIdentifier (LE32),
// propertyArrayIndex (LE32). See the export's doc comment in CASBACnetStackDLL.h.
static void PackReadPropertyElement(uint8_t* element, uint16_t objectType, uint32_t objectInstance,
                                    uint32_t propertyIdentifier) {
    memset(element, 0, 15);
    element[0] = 0; // flags: no array index
    element[1] = (uint8_t)(objectType & 0xFF);
    element[2] = (uint8_t)(objectType >> 8);
    for (int octetIndex = 0; octetIndex < 4; ++octetIndex) {
        element[3 + octetIndex] = (uint8_t)(objectInstance >> (8 * octetIndex));
        element[7 + octetIndex] = (uint8_t)(propertyIdentifier >> (8 * octetIndex));
    }
}

// Called every loop: send the next read when it is due.
static void PollPeer() {
    if (!g_peer.bound) {
        return;
    }
    // Comms loss: nothing has come back for too long. The stack's own retry
    // machinery would tell us too (BACnetStack_RegisterHookTimeout), but only once
    // every retry of one request is exhausted, which can be minutes; a controller
    // that alarms on a stale value needs to know sooner.
    const bool lost = MillisecondsSince(g_peer.lastAnswer) > REMOTE_COMMS_LOSS_MILLISECONDS;
    if (lost && g_diamondReliability != RELIABILITY_COMMUNICATION_FAILURE) {
        printf("PEER: no answer from device %u for %u ms - communication lost; Diamond keeps %.2f\n",
               REMOTE_DEVICE_INSTANCE, REMOTE_COMMS_LOSS_MILLISECONDS, g_analogValue1Value);
        SetDiamondReliability(RELIABILITY_COMMUNICATION_FAILURE);
    }
    const uint32_t interval = lost ? REMOTE_LOST_POLL_INTERVAL_MILLISECONDS : REMOTE_POLL_INTERVAL_MILLISECONDS;
    if (MillisecondsSince(g_peer.lastPoll) < interval) {
        return;
    }
    g_peer.lastPoll = std::chrono::steady_clock::now();

    uint8_t elements[2 * 15];
    PackReadPropertyElement(elements, OBJECT_TYPE_ANALOG_INPUT, REMOTE_ANALOG_INPUT_INSTANCE,
                            PROPERTY_IDENTIFIER_PRESENT_VALUE);
    PackReadPropertyElement(elements + 15, OBJECT_TYPE_ANALOG_INPUT, REMOTE_ANALOG_INPUT_INSTANCE,
                            PROPERTY_IDENTIFIER_STATUS_FLAGS);
    const bool useReadPropertyMultiple = (g_peer.pollCount++ % 2) == 1 && !g_peer.readPropertyMultipleUnsupported;
    uint8_t invokeId = 0;
    // ReadProperty takes exactly one element; ReadPropertyMultiple takes both
    // (one object, two properties: the request's one ReadAccessSpecification).
    const uint32_t elementCount = useReadPropertyMultiple ? 2 : 1;
    if (!BACnetStack_SendReadProperty(&invokeId,
                                      (uint8_t)(useReadPropertyMultiple ? SERVICE_READ_PROPERTY_MULTIPLE : SERVICE_READ_PROPERTY),
                                      g_peer.connectionString, TransportConnectionStringLength(),
                                      ActiveNetworkPortInstance(), 0, NULL, 0,
                                      elementCount, elements, elementCount * 15)) {
        printf("PEER: FYI could not send the %s to device %u\n",
               useReadPropertyMultiple ? "ReadPropertyMultiple" : "ReadProperty", REMOTE_DEVICE_INSTANCE);
        return;
    }
    if (useReadPropertyMultiple) {
        g_peer.readPropertyMultipleInvokeId = invokeId;
        g_peer.readPropertyMultiplePending = true;
    } else {
        g_peer.readPropertyInvokeId = invokeId;
        g_peer.readPropertyPending = true;
    }
}

// --- A minimal BACnet tag reader (cl. 20.2.1) - just enough for the two ACKs ---
enum TagKind { TAG_VALUE, TAG_OPENING, TAG_CLOSING };
struct Tag {
    uint8_t number;
    bool isContext;
    TagKind kind;
    uint32_t length;    // content octets (a value tag)
    size_t content;     // where the content starts
    size_t next;        // where the following tag starts
};

static bool ReadTag(const uint8_t* octets, size_t octetCount, size_t position, Tag* tag) {
    if (position >= octetCount) {
        return false;
    }
    const uint8_t initial = octets[position++];
    tag->number = initial >> 4;
    tag->isContext = (initial & 0x08) != 0;
    const uint8_t lengthValueType = initial & 0x07;
    if (tag->number == 15) { // extended tag number
        if (position >= octetCount) {
            return false;
        }
        tag->number = octets[position++];
    }
    tag->kind = TAG_VALUE;
    tag->length = 0;
    if (tag->isContext && lengthValueType == 6) {
        tag->kind = TAG_OPENING;
    } else if (tag->isContext && lengthValueType == 7) {
        tag->kind = TAG_CLOSING;
    } else if (!tag->isContext && tag->number == 1) {
        tag->length = 0; // application BOOLEAN: the value is in the tag itself
    } else if (lengthValueType < 5) {
        tag->length = lengthValueType;
    } else { // extended length
        if (position >= octetCount) {
            return false;
        }
        const uint8_t extended = octets[position++];
        if (extended < 254) {
            tag->length = extended;
        } else {
            const size_t lengthOctets = (extended == 254) ? 2 : 4;
            if (position + lengthOctets > octetCount) {
                return false;
            }
            for (size_t lengthIndex = 0; lengthIndex < lengthOctets; ++lengthIndex) {
                tag->length = (tag->length << 8) | octets[position++];
            }
        }
    }
    tag->content = position;
    tag->next = position + tag->length;
    return tag->next <= octetCount;
}

static uint32_t ContentUnsigned(const uint8_t* octets, const Tag& tag) {
    uint32_t value = 0;
    for (uint32_t octetIndex = 0; octetIndex < tag.length && octetIndex < 4; ++octetIndex) {
        value = (value << 8) | octets[tag.content + octetIndex];
    }
    return value;
}

// The REAL inside one property value (an application REAL tag), if that is what it is.
static bool ContentReal(const uint8_t* octets, const Tag& tag, float* value) {
    if (tag.isContext || tag.kind != TAG_VALUE || tag.number != 4 || tag.length != 4) {
        return false;
    }
    const uint32_t bits = ContentUnsigned(octets, tag);
    memcpy(value, &bits, sizeof(*value));
    return true;
}

// The FAULT bit (bit 1) of an application BIT STRING Status_Flags value.
static bool ContentStatusFlagsFault(const uint8_t* octets, const Tag& tag, bool* fault) {
    if (tag.isContext || tag.kind != TAG_VALUE || tag.number != 8 || tag.length < 2) {
        return false;
    }
    *fault = (octets[tag.content + 1] & 0x40) != 0; // octet 0 = unused bits; bit 1 = 0x40
    return true;
}

// ReadProperty-ACK (Result(+), cl. 15.5.1.2): [0] object id, [1] property, [2] index?,
// [3]{ value }.
static void HandleReadPropertyAck(const uint8_t* apdu, size_t apduLength) {
    Tag tag;
    size_t position = 3; // past type, invoke id, service choice
    uint32_t propertyIdentifier = 0;
    while (ReadTag(apdu, apduLength, position, &tag)) {
        if (tag.isContext && tag.kind == TAG_VALUE && tag.number == 1) {
            propertyIdentifier = ContentUnsigned(apdu, tag);
        }
        if (tag.isContext && tag.kind == TAG_OPENING && tag.number == 3) {
            Tag valueTag;
            float humidity = 0.0f;
            if (propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE &&
                ReadTag(apdu, apduLength, tag.next, &valueTag) && ContentReal(apdu, valueTag, &humidity) &&
                !g_peer.sensorFaultReported) {
                UpdateDiamondFromPeer(humidity);
                SetDiamondReliability(RELIABILITY_NO_FAULT_DETECTED);
            }
            return;
        }
        position = tag.next;
    }
}

// ReadPropertyMultiple-ACK (Result(+), cl. 15.7.1.2): per object, [0] object id, [1]{ per
// property: [2] property, [3] index?, then [4]{ value } or [5]{ error } }.
static void HandleReadPropertyMultipleAck(const uint8_t* apdu, size_t apduLength) {
    Tag tag;
    size_t position = 3;
    uint32_t propertyIdentifier = 0;
    bool haveHumidity = false;
    bool haveFault = false;
    float humidity = 0.0f;
    bool fault = false;
    while (ReadTag(apdu, apduLength, position, &tag)) {
        if (tag.isContext && tag.kind == TAG_VALUE && tag.number == 2) {
            propertyIdentifier = ContentUnsigned(apdu, tag);
        } else if (tag.isContext && tag.kind == TAG_OPENING && tag.number == 4) {
            Tag valueTag;
            if (ReadTag(apdu, apduLength, tag.next, &valueTag)) {
                if (propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
                    haveHumidity = ContentReal(apdu, valueTag, &humidity);
                } else if (propertyIdentifier == PROPERTY_IDENTIFIER_STATUS_FLAGS) {
                    haveFault = ContentStatusFlagsFault(apdu, valueTag, &fault);
                }
            }
        }
        position = tag.next; // step INTO opening tags: their contents are read in turn
    }
    if (!haveHumidity || !haveFault) {
        printf("PEER: FYI ReadPropertyMultiple-ACK from device %u without Present_Value and "
               "Status_Flags - ignored\n", REMOTE_DEVICE_INSTANCE);
        return;
    }
    if (fault != g_peer.sensorFaultReported) {
        printf("PEER: device %u %s Analog Input %u FAULT\n", REMOTE_DEVICE_INSTANCE,
               fault ? "reports" : "clears", REMOTE_ANALOG_INPUT_INSTANCE);
        g_peer.sensorFaultReported = fault;
    }
    if (fault) {
        // The peer itself says the reading is bad: hold the last good value.
        SetDiamondReliability(RELIABILITY_UNRELIABLE_OTHER);
        return;
    }
    UpdateDiamondFromPeer(humidity);
    SetDiamondReliability(RELIABILITY_NO_FAULT_DETECTED);
}

// Every received datagram passes through here (from CallbackReceiveMessage).
// Anything that is not an answer from the peer to one of our two reads is left to
// the stack alone.
static void HandleReplyFromPeer(const uint8_t* message, size_t messageLength,
                                const uint8_t* fromAddress, uint16_t fromPort) {
    const uint8_t addressLength = TransportAddressLength();
    if (!g_peer.bound || memcmp(fromAddress, g_peer.connectionString, addressLength) != 0 ||
        fromPort != (uint16_t)((g_peer.connectionString[addressLength] << 8) | g_peer.connectionString[addressLength + 1])) {
        return;
    }
    size_t position = 0;
    if (g_options.dataLink == DataLink::IPv6) {
        // BVLL-IPv6 (Annex U.2.2): 0x82, function 0x01, length[2], source VMAC[3],
        // destination VMAC[3]: 10 octets. Original-Unicast-NPDU only - the answer
        // to a unicast request is unicast.
        if (messageLength < 10 || message[0] != 0x82 || message[1] != 0x01) {
            return;
        }
        position = 10;
    } else {
        // BVLL (Annex J.2): 0x81, function, length[2]. Original-Unicast-NPDU only -
        // the answer to a unicast request is unicast.
        if (messageLength < 4 || message[0] != 0x81 || message[1] != 0x0A) {
            return;
        }
        position = 4;
    }
    // NPDU (cl. 6.2): version 1, control, then the optional DNET/SNET fields.
    if (messageLength < position + 2 || message[position] != 0x01) {
        return;
    }
    const uint8_t control = message[position + 1];
    position += 2;
    if (control & 0x80) {
        return; // a network layer message, not an APDU
    }
    if (control & 0x20) { // DNET, DLEN, DADR
        if (messageLength < position + 3) return;
        position += 3 + message[position + 2];
    }
    if (control & 0x08) { // SNET, SLEN, SADR
        if (messageLength < position + 3) return;
        position += 3 + message[position + 2];
    }
    if (control & 0x20) {
        position += 1; // hop count
    }
    if (messageLength < position + 3) {
        return;
    }
    const uint8_t* apdu = message + position;
    const size_t apduLength = messageLength - position;
    const uint8_t pduType = apdu[0] >> 4;
    const uint8_t invokeId = apdu[1];
    const bool isReadProperty = g_peer.readPropertyPending && invokeId == g_peer.readPropertyInvokeId;
    const bool isReadPropertyMultiple = g_peer.readPropertyMultiplePending &&
                                        invokeId == g_peer.readPropertyMultipleInvokeId;
    if (!isReadProperty && !isReadPropertyMultiple) {
        return;
    }
    // Any answer - ACK, Error, Reject or Abort - proves the peer is reachable.
    if (isReadProperty) {
        g_peer.readPropertyPending = false;
    } else {
        g_peer.readPropertyMultiplePending = false;
    }
    g_peer.lastAnswer = std::chrono::steady_clock::now();

    const uint8_t PDU_TYPE_COMPLEX_ACK = 3;
    const uint8_t PDU_TYPE_REJECT = 6;
    const uint8_t REJECT_REASON_UNRECOGNIZED_SERVICE = 9;
    // DS-RPM-A: a peer that does not support ReadPropertyMultiple answers it with
    // Reject unrecognized-service (cl. 18.8). Fall back to ReadProperty for every
    // poll; the reading itself is still fine (the ReadProperty polls carry it),
    // so this is not a fault. Status_Flags (and so the peer's own sensor FAULT)
    // is then no longer read.
    if (isReadPropertyMultiple && pduType == PDU_TYPE_REJECT && apduLength >= 3 &&
        apdu[2] == REJECT_REASON_UNRECOGNIZED_SERVICE) {
        if (!g_peer.readPropertyMultipleUnsupported) {
            printf("PEER: device %u does not support ReadPropertyMultiple (Reject unrecognized-service) - "
                   "polling with ReadProperty only\n", REMOTE_DEVICE_INSTANCE);
        }
        g_peer.readPropertyMultipleUnsupported = true;
        g_peer.sensorFaultReported = false;
        return;
    }
    const bool segmented = (apdu[0] & 0x08) != 0;
    if (pduType != PDU_TYPE_COMPLEX_ACK || segmented) {
        // An Error (e.g. the peer has no Analog Input 1), Reject or Abort. The peer
        // is there but gave no value: keep the last one and say why.
        printf("PEER: device %u answered the %s with PDU type %u - no value\n", REMOTE_DEVICE_INSTANCE,
               isReadProperty ? "ReadProperty" : "ReadPropertyMultiple", pduType);
        SetDiamondReliability(RELIABILITY_UNRELIABLE_OTHER);
        return;
    }
    if (isReadProperty && apdu[2] == SERVICE_READ_PROPERTY) {
        HandleReadPropertyAck(apdu, apduLength);
    } else if (isReadPropertyMultiple && apdu[2] == SERVICE_READ_PROPERTY_MULTIPLE) {
        HandleReadPropertyMultipleAck(apdu, apduLength);
    }
}

// --- The transport callbacks -------------------------------------------------
// The stack calls these to receive and send whole BACnet messages on the active
// data link. BACnet/IP and BACnet/IPv6 use this example's own UDP socket;
// BACnet/SC hands the message to the hub connection (sc/ScNode). MS/TP is
// different: its engine moves OCTETS through the byte callbacks
// (mstp/MstpDataLink) and needs nothing here.

// The last BACnet/IP peer that sent from a UDP port other than ours (see SendToUdp).
static uint8_t g_lastPeerIp[4] = { 0 };
static uint16_t g_lastPeerPort = 0;
static bool g_hasLastPeer = false;

// Receive one BACnet/IP or BACnet/IPv6 datagram.
static uint16_t ReceiveFromUdp(uint8_t* message, const uint16_t maxMessageLength, uint8_t* sourceConnectionString,
                               uint8_t* sourceConnectionStringLength, const uint8_t maxConnectionStringLength) {
    const uint8_t addressLength = TransportAddressLength();
    const uint8_t connectionStringLength = TransportConnectionStringLength();
    if (maxConnectionStringLength < connectionStringLength) {
        return 0;
    }
    uint8_t fromAddress[16] = { 0 };
    uint16_t fromPort = 0;
    const uint16_t received = g_options.dataLink == DataLink::IPv6
                                  ? g_udp6.Receive(message, maxMessageLength, fromAddress, &fromPort)
                                  : g_udp.Receive(message, maxMessageLength, fromAddress, &fromPort);
    if (received == 0) {
        return 0;
    }
    char fromText[64];
    uint8_t fromConnectionString[18] = { 0 };
    memcpy(fromConnectionString, fromAddress, addressLength);
    fromConnectionString[addressLength] = (uint8_t)(fromPort >> 8);
    fromConnectionString[addressLength + 1] = (uint8_t)(fromPort & 0xFF);
    printf("RX %u bytes from %s (Network Port %u)", (unsigned)received,
           AddressText(fromConnectionString, fromText, sizeof(fromText)), ActiveNetworkPortInstance());
    CASExampleHelper::LogBacnetFrame(message, received);
    memcpy(sourceConnectionString, fromConnectionString, connectionStringLength);
    *sourceConnectionStringLength = connectionStringLength;
    // Look at a COPY's worth of it (nothing here changes `message`), then hand the
    // same bytes to the stack, which does all of its normal processing.
    if (g_options.dataLink == DataLink::IPv4 && fromPort != g_options.udpPort) {
        // Remember the last peer that is NOT on our bound UDP port: a BACnet/IP
        // broadcast reaches only the bound port, so SendToUdp() also unicasts the
        // answers to a broadcast the stack addresses itself to this peer.
        memcpy(g_lastPeerIp, fromAddress, 4);
        g_lastPeerPort = fromPort;
        g_hasLastPeer = true;
    }
    HandleReplyFromPeer(message, received, fromAddress, fromPort);
    return received;
}

uint16_t CallbackReceiveMessage(uint8_t* message, const uint16_t maxMessageLength,
                                uint8_t* sourceConnectionString, uint8_t* sourceConnectionStringLength,
                                uint8_t* destinationConnectionString, uint8_t* destinationConnectionStringLength,
                                const uint8_t maxConnectionStringLength, uint32_t* networkPortInstance) {
    (void)destinationConnectionString;
    (void)destinationConnectionStringLength;
    *networkPortInstance = ActiveNetworkPortInstance();
    switch (g_options.dataLink) {
        case DataLink::IPv4:
        case DataLink::IPv6:
            return ReceiveFromUdp(message, maxMessageLength, sourceConnectionString, sourceConnectionStringLength,
                                  maxConnectionStringLength);
#ifdef BBC_WITH_SC
        case DataLink::SC: {
            const uint16_t received = ScNode::ReceiveFromHub(message, maxMessageLength, sourceConnectionString,
                                                             sourceConnectionStringLength, maxConnectionStringLength);
            if (received > 0) {
                printf("RX %u bytes from the hub (Network Port %u)\n", (unsigned)received, SC_NETWORK_PORT_INSTANCE);
            }
            return received;
        }
#endif
        default:
            return 0;  // MS/TP: the engine receives through the byte callbacks
    }
}

// Send on BACnet/IPv6: to one peer, or - a broadcast - to the multicast group.
static uint16_t SendToUdp6(const uint8_t* message, const uint16_t messageLength, const uint8_t* connectionString,
                           const uint8_t connectionStringLength, const bool broadcast) {
    char destinationText[64];
    // A BACnet/IPv6 broadcast carries no address (Annex U): the multicast group is
    // this example's to choose, and it is the link-local FF02::BAC0.
    if (broadcast || connectionString == NULL || connectionStringLength == 0) {
        const uint16_t sent = g_udp6.SendMulticast(message, messageLength);
        printf("TX %u bytes to [ff02::bac0]:%u (multicast broadcast) (Network Port %u)", (unsigned)sent,
               (unsigned)g_udp6.GetLocalPort(), IPV6_NETWORK_PORT_INSTANCE);
        CASExampleHelper::LogBacnetFrame(message, messageLength);
        return sent;
    }
    if (connectionStringLength < 18) {
        return 0;
    }
    const uint16_t port = (uint16_t)((connectionString[16] << 8) | connectionString[17]);
    const uint16_t sent = g_udp6.Send(connectionString, port, message, messageLength);
    printf("TX %u bytes to %s (Network Port %u)", (unsigned)sent,
           AddressText(connectionString, destinationText, sizeof(destinationText)), IPV6_NETWORK_PORT_INSTANCE);
    CASExampleHelper::LogBacnetFrame(message, messageLength);
    return sent;
}

// True when the BVLC frame is an answer the stack addresses itself: a network layer
// message (I-Am-Router-To-Network, Network-Number-Is), or an unconfirmed I-Am / I-Have.
// Only an Original-Unicast-NPDU (0x0A) or Original-Broadcast-NPDU (0x0B) is ever copied
// to the peer on another port; a Forwarded-NPDU (0x04, Annex J.4.5) and other stringless
// broadcasts (an UnconfirmedEventNotification, for one) are not. Same rule as
// IsStackChosenBroadcast() in common/CASExampleHelper.cpp.
static bool IsStackChosenBroadcast(const uint8_t* message, const uint16_t length) {
    if (length < 6 || message[0] != 0x81 || (message[1] != 0x0A && message[1] != 0x0B)) {
        return false;
    }
    uint16_t i = 4; // past the BVLC header
    if (i + 2 > length || message[i] != 0x01) {
        return false;
    }
    const uint8_t control = message[i + 1];
    i += 2;
    if (control & 0x20) { // destination specifier: DNET(2) DLEN(1) DADR(DLEN)
        if (i + 3 > length) {
            return false;
        }
        i += 3 + message[i + 2];
    }
    if (control & 0x08) { // source specifier: SNET(2) SLEN(1) SADR(SLEN)
        if (i + 3 > length) {
            return false;
        }
        i += 3 + message[i + 2];
    }
    if (control & 0x20) { // hop count
        i += 1;
    }
    if (control & 0x80) { // network layer message
        return true;
    }
    return i + 2 <= length && (message[i] >> 4) == 1 && (message[i + 1] == 0 || message[i + 1] == 1);
}

// Send on BACnet/IP: to one peer, or - no address - to the local subnet broadcast.
static uint16_t SendToUdp(const uint8_t* message, const uint16_t messageLength, const uint8_t* connectionString,
                          const uint8_t connectionStringLength, const bool broadcast) {
    char destinationText[64];
    uint8_t destination[6];
    bool isBroadcast = broadcast;
    if (connectionString == NULL || connectionStringLength == 0) {
        // No address: the stack means "broadcast on this link".
        LocalBroadcastConnString(destination);
        isBroadcast = true;
    } else if (connectionStringLength < 6) {
        return 0;
    } else {
        memcpy(destination, connectionString, 6);
    }
    const uint16_t port = (uint16_t)((destination[4] << 8) | destination[5]);
    const uint16_t sent = g_udp.Send(destination, port, message, messageLength);
    printf("TX %u bytes to %s%s (Network Port %u)", (unsigned)sent,
           AddressText(destination, destinationText, sizeof(destinationText)),
           isBroadcast ? " (broadcast)" : "", NETWORK_PORT_INSTANCE);
    CASExampleHelper::LogBacnetFrame(message, messageLength);
    if ((connectionString == NULL || connectionStringLength == 0) && g_hasLastPeer &&
        IsStackChosenBroadcast(message, messageLength)) {
        // Stack 6.x leaves the address of a broadcast it chooses itself (the I-Am
        // answering a Who-Is, I-Have, I-Am-Router-To-Network) to the host. A tool on
        // this host on another UDP port never hears the subnet broadcast, so also
        // send the same frame unicast to the last such peer.
        uint8_t peer[6];
        memcpy(peer, g_lastPeerIp, 4);
        peer[4] = (uint8_t)(g_lastPeerPort >> 8);
        peer[5] = (uint8_t)(g_lastPeerPort & 0xFF);
        const uint16_t peerSent = g_udp.Send(peer, g_lastPeerPort, message, messageLength);
        printf("TX %u bytes to %s (peer on another port) (Network Port %u)", (unsigned)peerSent,
               AddressText(peer, destinationText, sizeof(destinationText)), NETWORK_PORT_INSTANCE);
        CASExampleHelper::LogBacnetFrame(message, messageLength);
    }
    return sent;
}

uint16_t CallbackSendMessage(const uint8_t* message, const uint16_t messageLength,
                             const uint8_t* connectionString, const uint8_t connectionStringLength,
                             const uint32_t networkPortInstance, const bool broadcast) {
    if (networkPortInstance != ActiveNetworkPortInstance()) {
        return 0;
    }
    switch (g_options.dataLink) {
        case DataLink::IPv4:
            return SendToUdp(message, messageLength, connectionString, connectionStringLength, broadcast);
        case DataLink::IPv6:
            return SendToUdp6(message, messageLength, connectionString, connectionStringLength, broadcast);
#ifdef BBC_WITH_SC
        case DataLink::SC: {
            const uint16_t sent = ScNode::SendToHub(message, messageLength, connectionString,
                                                      connectionStringLength);
            printf("TX %u bytes to the hub%s (Network Port %u)\n", (unsigned)messageLength,
                   broadcast ? " (broadcast)" : "", SC_NETWORK_PORT_INSTANCE);
            return sent;
        }
#endif
        default:
            // MS/TP: the engine sends through the byte callbacks. A message that
            // arrives here was sent before the engine started (it starts on the
            // first BACnetStack_Tick after the callbacks are registered), and there
            // is no wire to put it on yet.
            return 0;
    }
}

// BACnet/IPv6: the send functions need an 18-octet connection string even for a
// broadcast, so this passes the multicast group FF02::BAC0 on our UDP port. With
// broadcast=true the stack sends an Original-Broadcast-NPDU and hands it to the
// send callback with broadcast=true and NO connection string; SendToUdp6()
// multicasts it to FF02::BAC0.
static void Ipv6MulticastConnectionString(uint8_t connectionString[18]) {
    static const uint8_t BACNET_IPV6_MULTICAST_GROUP[16] = { 0xFF, 0x02, 0, 0, 0, 0, 0, 0,
                                                             0, 0, 0, 0, 0, 0, 0xBA, 0xC0 };
    memcpy(connectionString, BACNET_IPV6_MULTICAST_GROUP, 16);
    connectionString[16] = (uint8_t)(g_options.udpPort >> 8);
    connectionString[17] = (uint8_t)(g_options.udpPort & 0xFF);
}

// The start-up / restart I-Am, as a broadcast on the active data link. What
// "broadcast" means is the data link's: the local subnet broadcast address
// (BACnet/IP), the multicast group (BACnet/IPv6), station 255 (MS/TP), or the
// hub, which sends it on to every node (BACnet/SC).
static void SendIAmBroadcast() {
    switch (g_options.dataLink) {
        case DataLink::IPv4: {
            uint8_t broadcastConnectionString[6];
            LocalBroadcastConnString(broadcastConnectionString);
            BACnetStack_SendIAm(g_deviceInstance, broadcastConnectionString, sizeof(broadcastConnectionString),
                                NETWORK_PORT_INSTANCE, true /*broadcast*/, 0 /*local network*/, NULL, 0);
            break;
        }
        case DataLink::IPv6: {
            uint8_t multicastConnectionString[18];
            Ipv6MulticastConnectionString(multicastConnectionString);
            BACnetStack_SendIAm(g_deviceInstance, multicastConnectionString, sizeof(multicastConnectionString),
                                IPV6_NETWORK_PORT_INSTANCE, true /*broadcast*/, 0 /*local network*/, NULL, 0);
            break;
        }
        case DataLink::MSTP:
            BACnetStack_SendIAm(g_deviceInstance, &MSTP_BROADCAST_MAC_ADDRESS, 1, MSTP_NETWORK_PORT_INSTANCE,
                                true /*broadcast*/, 0 /*local network*/, NULL, 0);
            break;
        case DataLink::SC: {
#ifdef BBC_WITH_SC
            const std::string hubUri = ScNode::ConnectedHubUri();
            if (!hubUri.empty()) {  // not connected yet: main() sends it when the hub connects
                BACnetStack_SendIAm(g_deviceInstance, (const uint8_t*)hubUri.c_str(), (uint8_t)hubUri.size(),
                                    SC_NETWORK_PORT_INSTANCE, true /*broadcast*/, 0 /*local network*/, NULL, 0);
            }
#endif
            break;
        }
    }
}

// The start-up Who-Is (DM-DDB-A), as a broadcast on the active data link. On
// BACnet/IP, BACnet/IPv6 and BACnet/SC it goes to the local network only (DNET
// 0). On MS/TP it is GLOBAL (DNET 65535), so devices on the far side of an MS/TP
// to BACnet/IP router answer too: on an MS/TP trunk, the router is often the way
// to everything else.
static void SendWhoIsBroadcast() {
    static const uint16_t GLOBAL_BROADCAST_NETWORK = 65535;
    switch (g_options.dataLink) {
        case DataLink::IPv4: {
            uint8_t broadcastConnectionString[6];
            LocalBroadcastConnString(broadcastConnectionString);
            BACnetStack_SendWhoIs(broadcastConnectionString, sizeof(broadcastConnectionString), NETWORK_PORT_INSTANCE,
                                  true /*broadcast*/, 0, NULL, 0);
            break;
        }
        case DataLink::IPv6: {
            uint8_t multicastConnectionString[18];
            Ipv6MulticastConnectionString(multicastConnectionString);
            BACnetStack_SendWhoIs(multicastConnectionString, sizeof(multicastConnectionString),
                                  IPV6_NETWORK_PORT_INSTANCE, true /*broadcast*/, 0, NULL, 0);
            break;
        }
        case DataLink::MSTP:
            BACnetStack_SendWhoIs(&MSTP_BROADCAST_MAC_ADDRESS, 1, MSTP_NETWORK_PORT_INSTANCE, true /*broadcast*/,
                                  GLOBAL_BROADCAST_NETWORK, NULL, 0);
            break;
        case DataLink::SC: {
#ifdef BBC_WITH_SC
            const std::string hubUri = ScNode::ConnectedHubUri();
            if (!hubUri.empty()) {
                BACnetStack_SendWhoIs((const uint8_t*)hubUri.c_str(), (uint8_t)hubUri.size(),
                                      SC_NETWORK_PORT_INSTANCE, true /*broadcast*/, 0, NULL, 0);
            }
#endif
            break;
        }
    }
}

// -----------------------------------------------------------------------------
// 10. Device setup: the steps main() runs, one function each
//
// main() (section 11) calls these in order. Every stack setup call returns a
// bool; a real device should always check it, so this example does too: each
// function prints what failed and returns false, and main() then exits.
// -----------------------------------------------------------------------------

// --- Open the data link ----------------------------------------------------
static bool OpenDataLink() {
    // Only the chosen data link is opened. This example owns each one itself:
    // its own UDP socket for BACnet/IP and BACnet/IPv6 (rather than calling
    // CASExampleHelper::SetupUDP(), so its receive callback can see the peer's
    // answers to its reads - section 9), the serial port for MS/TP, and the
    // hub connection for BACnet/SC.
    g_bacnetIpUdpPort = g_options.udpPort;
    if (g_options.dataLink == DataLink::IPv4) {
        if (!g_udp.Connect(g_options.udpPort)) {
            printf("Error: Failed to bind UDP port %u.\n", (unsigned)g_options.udpPort);
            return false;
        }
        printf("FYI: Listening for BACnet/IP on UDP port %u (Network Port %u).\n",
               (unsigned)g_options.udpPort, NETWORK_PORT_INSTANCE);
        // Capture the BACnet/IP addressing the Network Port object will report.
        if (!CASExampleHelper::GetLocalIPv4(g_ipAddress, g_ipSubnetMask)) {
            printf("FYI: could not read a local IPv4 address; Network Port IP_Address "
                   "will report 0.0.0.0.\n");
        }
    }
    if (g_options.dataLink == DataLink::IPv6) {
        // --interface <n>: join the multicast group on one interface only (0 = every
        // IPv6 interface that is up).
        if (!g_udp6.Connect(g_options.udpPort, g_options.ipv6InterfaceIndex)) {
            printf("Error: Failed to bind UDP port %u over IPv6.\n", (unsigned)g_options.udpPort);
            return false;
        }
        printf("FYI: Listening for BACnet/IPv6 on UDP port %u (Network Port %u); joined the multicast group "
               "FF02::BAC0 on %u interface(s).\n",
               (unsigned)g_options.udpPort, IPV6_NETWORK_PORT_INSTANCE, (unsigned)g_udp6.GetJoinedInterfaceCount());
        // The IPv6 Network Port reports the host's address, prefix length and
        // default gateway (section 2).
        if (GetLocalIPv6Address(g_options.ipv6InterfaceIndex, &g_ipv6Address)) {
            char addressText[64];
            printf("FYI: IPv6 address %s/%u (Network Port %u IPv6_Address)\n",
                   FormatIPv6Address(g_ipv6Address.address, addressText, sizeof(addressText)),
                   (unsigned)g_ipv6Address.prefixLength, IPV6_NETWORK_PORT_INSTANCE);
        } else {
            printf("FYI: could not read a local IPv6 address; Network Port IPv6_Address will report ::.\n");
        }
    }
    if (g_options.dataLink == DataLink::IPv6 && g_ipv6Address.linkSpeedBitsPerSecond > 0.0) {
        // The speed of the interface the IPv6 address came from (Windows).
        g_linkSpeedBitsPerSecond = (float)g_ipv6Address.linkSpeedBitsPerSecond;
    } else if (g_options.dataLink == DataLink::IPv4 || g_options.dataLink == DataLink::IPv6) {
        // On POSIX the IPv6 port falls back to this too: the IPv4 helper's
        // primary interface, which may not be the IPv6 one.
        double linkSpeedBitsPerSecond = 0.0;
        if (CASExampleHelper::GetLocalLinkSpeedBitsPerSecond(&linkSpeedBitsPerSecond)) {
            g_linkSpeedBitsPerSecond = (float)linkSpeedBitsPerSecond;
        } else {
            printf("FYI: could not determine the local link speed; Network Port "
                   "Link_Speed will report 0.0 (indeterminable).\n");
        }
    }
    if (g_options.dataLink == DataLink::MSTP) {
        if (!MstpDataLink::Open(g_options.mstpPortName.c_str(), g_options.mstpBaudRate)) {
            return false;  // the reason has been printed
        }
        printf("FYI: MS/TP on %s at %u baud, MAC %u, Max_Master %u, Max_Info_Frames %u (Network Port %u).\n",
               g_options.mstpPortName.c_str(), g_options.mstpBaudRate, (unsigned)g_options.mstpMacAddress,
               (unsigned)g_options.mstpMaxMaster, (unsigned)g_options.mstpMaxInfoFrames,
               MSTP_NETWORK_PORT_INSTANCE);
#if defined(_WIN32)
        // MS/TP's timers are a few milliseconds long, and the main loop sleeps
        // 1 ms per pass. Windows' default timer tick is 15.6 ms, which would make
        // that sleep 15 ms and the station miss its token. timeBeginPeriod(1)
        // asks for a 1 ms tick for as long as the program runs.
        timeBeginPeriod(1);
#endif
    }
#ifdef BBC_WITH_SC
    if (g_options.dataLink == DataLink::SC) {
        // The certificates come first. Without an operational certificate there
        // is nothing to connect with: the request zip has been made and how to go
        // on has been printed.
        if (!ScNode::PrepareCertificates(g_options.scCertificateDirectory, g_deviceInstance, g_deviceName)) {
            return false;
        }
    }
#endif
    return true;
}

// --- Register callbacks ----------------------------------------------------
static void RegisterCallbacks() {
    // The time callback is shared boilerplate (RegisterCommonCallbacks also
    // registers the helper's transport callbacks; the two calls after it replace
    // those with this example's own, which name the active data link's Network
    // Port - the stack identifies a link by its Network Port INSTANCE).
    CASExampleHelper::RegisterCommonCallbacks();
    BACnetStack_RegisterCallbackReceiveMessageForPort(CallbackReceiveMessage);
    BACnetStack_RegisterCallbackSendMessageForPort(CallbackSendMessage);
    // DS-RP-A / DS-RPM-A: learn the peer's address from its I-Am (section 9).
    BACnetStack_RegisterHookIAm(HookIAm);
    // The property callbacks are specific to this example (sections 3 and 4).
    // https://bacnetstack.com/documentation/api-reference/property-callbacks/
    BACnetStack_RegisterCallbackGetPropertyReal(GetPropertyReal);
    BACnetStack_RegisterCallbackGetPropertyEnumerated(GetPropertyEnumerated);
    BACnetStack_RegisterCallbackGetPropertyUnsignedInteger(GetPropertyUnsignedInteger);
    BACnetStack_RegisterCallbackGetPropertyCharacterString(GetPropertyCharString);
    BACnetStack_RegisterCallbackGetPropertyBool(GetPropertyBool);
    BACnetStack_RegisterCallbackGetPropertyOctetString(GetPropertyOctetString);
    BACnetStack_RegisterCallbackGetPropertyTime(GetPropertyTime);
    BACnetStack_RegisterCallbackGetPropertyDate(GetPropertyDate);
    // The "set" callbacks accept WriteProperty (DS-WP-B). One callback per
    // written data type, plus the NULL callback that relinquishes a priority slot.
    BACnetStack_RegisterCallbackSetPropertyReal(SetPropertyReal);
    BACnetStack_RegisterCallbackSetPropertyEnumerated(SetPropertyEnumerated);
    BACnetStack_RegisterCallbackSetPropertyUnsignedInteger(SetPropertyUnsignedInteger);
    BACnetStack_RegisterCallbackSetPropertyNull(SetPropertyNull);
    BACnetStack_RegisterCallbackSetPropertyBool(SetPropertyBool);
    // Device-management and alarm callbacks (sections 5 and 7).
    BACnetStack_RegisterCallbackDeviceCommunicationControl(DeviceCommunicationControl); // DM-DCC-B
    BACnetStack_RegisterCallbackReinitializeDevice(ReinitializeDevice);                 // DM-RD-B + DM-BR-B
    BACnetStack_RegisterCallbackSetSystemTime(SetSystemTime);              // DM-TS-B / DM-UTC-B
    BACnetStack_RegisterCallbackAcknowledgeAlarm(AcknowledgeAlarm);                     // AE-ACK-B
    // DM-BR-B: File I/O + backup/restore lifecycle (section 6; all required together).
    BACnetStack_RegisterCallbackReadFile(ReadFile);
    BACnetStack_RegisterCallbackWriteFile(WriteFile);
    BACnetStack_RegisterCallbackPrepareBackup(PrepareBackup);
    BACnetStack_RegisterCallbackCompleteBackup(CompleteBackup);
    BACnetStack_RegisterCallbackPrepareRestore(PrepareRestore);
    BACnetStack_RegisterCallbackCompleteRestore(CompleteRestore);
    // The Network Port Command property (DISCARD_CHANGES, and GENERATE_CSR_FILE
    // on the BACnet/SC port).
    BACnetStack_RegisterCallbackNetworkPortCommand(NetworkPortCommand);
    // MS/TP: the engine's byte callbacks. From the first BACnetStack_Tick() after
    // the MS/TP Network Port exists, the stack runs the token ring itself.
    if (g_options.dataLink == DataLink::MSTP) {
        MstpDataLink::RegisterCallbacks();
    }
}

// --- Enable the services ---------------------------------------------------
static bool EnableServices() {
    // Enable the services a B-BC must execute. We set each one explicitly so the
    // profile requirements are obvious. (We deliberately do NOT enable SubscribeCOV -
    // DS-COV-B is not required by B-BC.)
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_READ_PROPERTY, true)) {
        printf("Error: Failed to enable the ReadProperty (DS-RP-B) service.\n");
        return false;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_READ_PROPERTY_MULTIPLE, true)) {
        printf("Error: Failed to enable the ReadPropertyMultiple (DS-RPM-B) service.\n");
        return false;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_WRITE_PROPERTY, true)) {
        printf("Error: Failed to enable the WriteProperty (DS-WP-B) service.\n");
        return false;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_WRITE_PROPERTY_MULTIPLE, true)) {
        printf("Error: Failed to enable the WritePropertyMultiple (DS-WPM-B) service.\n");
        return false;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_DEVICE_COMMUNICATION_CONTROL, true)) {
        printf("Error: Failed to enable the DeviceCommunicationControl (DM-DCC-B) service.\n");
        return false;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_REINITIALIZE_DEVICE, true)) {
        printf("Error: Failed to enable the ReinitializeDevice (DM-RD-B / DM-BR-B) service.\n");
        return false;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_TIME_SYNCHRONIZATION, true)) {
        printf("Error: Failed to enable the TimeSynchronization (DM-TS-B) service.\n");
        return false;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_UTC_TIME_SYNCHRONIZATION, true)) {
        printf("Error: Failed to enable the UTCTimeSynchronization (DM-UTC-B) service.\n");
        return false;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_ACKNOWLEDGE_ALARM, true)) {
        printf("Error: Failed to enable the AcknowledgeAlarm (AE-ACK-B) service.\n");
        return false;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_GET_EVENT_INFORMATION, true)) {
        printf("Error: Failed to enable the GetEventInformation (AE-INFO-B) service.\n");
        return false;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_CONFIRMED_EVENT_NOTIFICATION, true)) {
        printf("Error: Failed to enable the ConfirmedEventNotification (AE-N-I-B) service.\n");
        return false;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_UNCONFIRMED_EVENT_NOTIFICATION, true)) {
        printf("Error: Failed to enable the UnconfirmedEventNotification (AE-N-I-B) service.\n");
        return false;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_ATOMIC_READ_FILE, true)) {
        printf("Error: Failed to enable the AtomicReadFile (DM-BR-B) service.\n");
        return false;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_ATOMIC_WRITE_FILE, true)) {
        printf("Error: Failed to enable the AtomicWriteFile (DM-BR-B) service.\n");
        return false;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_READ_RANGE, true)) {
        printf("Error: Failed to enable the ReadRange (T-ATR-B) service.\n");
        return false;
    }

    // Discovery: Who-Is/I-Am (DM-DDB-B) and Who-Has/I-Have (DM-DOB-B).
    //
    // These need enabling even though the device already ANSWERS them. The
    // stack's service defaults are Who-Is, Who-Has and ReadProperty only - I-Am
    // and I-Have are off. Who-Is is answered and the start-up I-Am is sent
    // regardless, but Protocol_Services_Supported is built from these settings,
    // so without these calls the device DOES I-Am and I-Have while telling every
    // client it supports neither. The README claims DM-DDB-B and DM-DOB-B; this
    // is what makes the claim true on the wire.
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_WHO_IS, true) ||
        !BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_I_AM, true) ||
        !BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_WHO_HAS, true) ||
        !BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_I_HAVE, true)) {
        printf("Error: Failed to enable the discovery services (Who-Is/I-Am, Who-Has/I-Have).\n");
        return false;
    }
    return true;
}

// --- Add the read-only sensor objects ---------------------------------------
static bool AddSensorObjects() {
    // Every stack setup call returns a bool; a real device should always check
    // it, so this example does too.
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_ANALOG_INPUT, ANALOG_INPUT_INSTANCE)) {
        printf("Error: Failed to add Analog Input %u (Bronze).\n", ANALOG_INPUT_INSTANCE);
        return false;
    }
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_BINARY_INPUT, BINARY_INPUT_INSTANCE)) {
        printf("Error: Failed to add Binary Input %u (Emerald).\n", BINARY_INPUT_INSTANCE);
        return false;
    }
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_MULTI_STATE_INPUT, MULTI_STATE_INPUT_INSTANCE)) {
        printf("Error: Failed to add Multi-State Input %u (Hot Pink).\n", MULTI_STATE_INPUT_INSTANCE);
        return false;
    }
    return true;
}

// --- Add the commandable outputs and the Analog Value ------------------------
static bool AddOutputAndValueObjects() {
    // These accept WriteProperty. We make each one commandable below.
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_ANALOG_OUTPUT, ANALOG_OUTPUT_INSTANCE)) {
        printf("Error: Failed to add Analog Output %u (Chartreuse).\n", ANALOG_OUTPUT_INSTANCE);
        return false;
    }
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_BINARY_OUTPUT, BINARY_OUTPUT_INSTANCE)) {
        printf("Error: Failed to add Binary Output %u (Fuchsia).\n", BINARY_OUTPUT_INSTANCE);
        return false;
    }
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_MULTI_STATE_OUTPUT, MULTI_STATE_OUTPUT_INSTANCE)) {
        printf("Error: Failed to add Multi-State Output %u (Indigo).\n", MULTI_STATE_OUTPUT_INSTANCE);
        return false;
    }

    // Analog Value 1 (Diamond): the alarm-capable value (ConfigureAlarming).
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_ANALOG_VALUE, ANALOG_VALUE_INSTANCE)) {
        printf("Error: Failed to add Analog Value %u (Diamond).\n", ANALOG_VALUE_INSTANCE);
        return false;
    }
    return true;
}

// --- Add the Network Port object -------------------------------------------
static bool AddNetworkPort() {
    // https://bacnetstack.com/documentation/data-links/bacnet-ip/network-port/
    // Every BACnet device (Protocol_Revision 17+) must have at least one Network
    // Port object describing the port it talks on. This one is the BACnet/IP
    // application port; it is the lowest layer, so its reference port is "none".
    // networkNumber 0 with quality "unknown" describes a local port that has not
    // learned its network number - the right answer for a device that is not a
    // router and has not been told one.
    //
    // ONE Network Port, the active data link's (section 2). The stack serves its
    // Network_Type-specific properties and asks the Get callbacks for the values
    // only the application knows.
    if (g_options.dataLink == DataLink::IPv4 &&
        !BACnetStack_AddNetworkPortObject(
            g_deviceInstance, NETWORK_PORT_INSTANCE,
            NETWORK_PORT_NETWORK_TYPE_IPV4,
            NETWORK_PORT_PROTOCOL_LEVEL_BACNET_APPLICATION,
            0,  // networkNumber: not configured
            NETWORK_NUMBER_QUALITY_UNKNOWN,
            NETWORK_PORT_REFERENCE_PORT_NONE)) {
        printf("Error: Failed to add Network Port 1 (Vermilion).\n");
        return false;
    }
    // BACnet/IPv6: IPv6_Address, IPv6_Prefix_Length, BACnet_IPv6_UDP_Port and
    // IPv6_Default_Gateway come from the Get callbacks; MAC_Address (the 3-octet
    // VMAC, from the device instance) and the multicast address from the stack.
    if (g_options.dataLink == DataLink::IPv6 &&
        !BACnetStack_AddNetworkPortObject(g_deviceInstance, IPV6_NETWORK_PORT_INSTANCE,
                                          NETWORK_PORT_NETWORK_TYPE_IPV6,
                                          NETWORK_PORT_PROTOCOL_LEVEL_BACNET_APPLICATION, 0,
                                          NETWORK_NUMBER_QUALITY_UNKNOWN, NETWORK_PORT_REFERENCE_PORT_NONE)) {
        printf("Error: Failed to add Network Port %u (Cerulean).\n", IPV6_NETWORK_PORT_INSTANCE);
        return false;
    }
    // MS/TP: MAC_Address, Max_Master, Max_Info_Frames and Link_Speed (the baud
    // rate) come from the Get callbacks - and the MS/TP engine reads its own
    // settings from them too.
    if (g_options.dataLink == DataLink::MSTP &&
        !BACnetStack_AddNetworkPortObject(g_deviceInstance, MSTP_NETWORK_PORT_INSTANCE,
                                          NETWORK_PORT_NETWORK_TYPE_MSTP,
                                          NETWORK_PORT_PROTOCOL_LEVEL_BACNET_APPLICATION, 0,
                                          NETWORK_NUMBER_QUALITY_UNKNOWN, NETWORK_PORT_REFERENCE_PORT_NONE)) {
        printf("Error: Failed to add Network Port %u (Amber).\n", MSTP_NETWORK_PORT_INSTANCE);
        return false;
    }
    // Link_Speed is OPTIONAL on the stack's BACnet/IPv6 and MS/TP Network Ports:
    // without this a read answers unknown-property and the Get callback is never
    // asked. (On MS/TP it is the baud rate; checked through an MS/TP router.)
    if (g_options.dataLink == DataLink::IPv6 || g_options.dataLink == DataLink::MSTP) {
        const uint32_t dataLinkPortInstance = ActiveNetworkPortInstance();
        if (!BACnetStack_SetPropertyEnabled(g_deviceInstance, OBJECT_TYPE_NETWORK_PORT, dataLinkPortInstance,
                                            PROPERTY_IDENTIFIER_LINK_SPEED, true)) {
            printf("Error: Failed to enable Link_Speed on Network Port %u.\n", dataLinkPortInstance);
            return false;
        }
    }
#ifdef BBC_WITH_SC
    // BACnet/SC: the port, its hubs, its timers and its certificate Files 2-5 -
    // sc/ScNode.cpp has the order the stack needs them in.
    if (g_options.dataLink == DataLink::SC &&
        !ScNode::AddNetworkPort(g_deviceInstance, SC_NETWORK_PORT_INSTANCE, g_options.scPrimaryHubUri,
                                g_options.scFailoverHubUri)) {
        return false;  // the reason has been printed
    }
#endif
    return true;
}

// --- Enable the OPTIONAL properties we choose to expose ---------------------
static bool EnableOptionalProperties() {
    // The stack automatically enables an object's REQUIRED properties when the
    // object is added (AddObject / AddNetworkPortObject) - so Units, Polarity,
    // Number_Of_States, Out_Of_Service, and the Network Port's BACnet/IP
    // addressing (IP_Address, IP_Subnet_Mask, BACnet_IP_UDP_Port, ...) are
    // already enabled; our Get* callbacks just supply their values. Only
    // OPTIONAL properties need SetPropertyEnabled. State_Text is optional on a
    // Multi-State Input, so we enable it here (and serve it in GetPropertyCharString).
    //
    // The Device's Description is optional too, and it is an easy one to get
    // wrong: serving it from a Get callback is NOT enough. The stack checks
    // IsPropertyEnabled BEFORE it ever reaches the callbacks, and for an optional
    // property that check falls back to "is it required?" - which is false. So a
    // Description branch in the callback without this enable is DEAD CODE, and
    // the client reads back Error: unknown-property.
    if (!BACnetStack_SetPropertyEnabled(g_deviceInstance, OBJECT_TYPE_DEVICE,
                                        g_deviceInstance, PROPERTY_IDENTIFIER_DESCRIPTION, true)) {
        printf("Error: Failed to enable Description on the Device object.\n");
        return false;
    }

    if (!BACnetStack_SetPropertyEnabled(g_deviceInstance, OBJECT_TYPE_MULTI_STATE_INPUT,
                                        MULTI_STATE_INPUT_INSTANCE, PROPERTY_IDENTIFIER_STATE_TEXT, true)) {
        printf("Error: Failed to enable State_Text on Multi-State Input 1 (Hot Pink).\n");
        return false;
    }
    return true;
}

// --- Make the output objects commandable -----------------------------------
static bool MakeOutputsCommandable() {
    // A commandable object's Present_Value is resolved from a 16-slot
    // Priority_Array plus a Relinquish_Default: a WriteProperty sets a slot,
    // writing NULL relinquishes it, and the highest-priority non-null slot (or
    // Relinquish_Default) wins.
    //
    // WORTH KNOWING BEFORE YOU COPY THIS: for ANALOG/BINARY/MULTI-STATE OUTPUT
    // the three calls below are effectively NO-OPS. They reproduce the
    // stack's own defaults:
    //   - Present_Value on an output object is already required AND writable,
    //     and Priority_Array / Relinquish_Default are required - so AddObject
    //     already enabled all three; and
    //   - the stack treats an output object's Present_Value as commandable
    //     unconditionally - it consults no enable at all.
    // Delete this loop and these objects still accept WriteProperty. Nothing
    // here "flips the object into commandable mode"; the stack already did.
    //
    // So why keep it? Because it states the commandable contract in one visible
    // place, and because it becomes LOAD-BEARING the moment you copy this pattern
    // to an optionally-commandable type - Analog Value, Binary Value, Multi-State
    // Value. There Priority_Array / Relinquish_Default default to OPTIONAL (not
    // enabled), and the stack requires BOTH to be
    // enabled before it will treat the object as commandable. Omit these calls on
    // an Analog Value and it silently is not commandable.
    //
    // Carry the INSTANCE alongside the type rather than assuming instance 1. On
    // these output types the distinction is benign (see above) - but it is fatal
    // on a Value type, where the enable must land on the exact object you mean.
    // Say what you mean, so the pattern stays correct when it is copied.
    struct CommandableObject { uint16_t type; uint32_t instance; };
    const CommandableObject outputs[] = {
        { OBJECT_TYPE_ANALOG_OUTPUT,      ANALOG_OUTPUT_INSTANCE },
        { OBJECT_TYPE_BINARY_OUTPUT,      BINARY_OUTPUT_INSTANCE },
        { OBJECT_TYPE_MULTI_STATE_OUTPUT, MULTI_STATE_OUTPUT_INSTANCE },
    };
    for (size_t i = 0; i < sizeof(outputs) / sizeof(outputs[0]); ++i) {
        if (!BACnetStack_SetPropertyEnabled(g_deviceInstance, outputs[i].type, outputs[i].instance,
                                            PROPERTY_IDENTIFIER_PRIORITY_ARRAY, true) ||
            !BACnetStack_SetPropertyEnabled(g_deviceInstance, outputs[i].type, outputs[i].instance,
                                            PROPERTY_IDENTIFIER_RELINQUISH_DEFAULT, true) ||
            !BACnetStack_SetPropertyWritable(g_deviceInstance, outputs[i].type, outputs[i].instance,
                                             PROPERTY_IDENTIFIER_PRESENT_VALUE, true)) {
            printf("Error: Failed to make object type %u instance %u commandable.\n",
                   outputs[i].type, outputs[i].instance);
            return false;
        }
    }
    return true;
}

// --- Configure intrinsic alarming (AE-N-I-B / AE-ACK-B / AE-INFO-B / AE-CRL-B)
// https://bacnetstack.com/documentation/using-the-stack/cov-alarms-trends/
static bool ConfigureAlarming() {
    // 1) Analog Value 1 "Diamond" holds the humidity this controller reads from
    //    the peer (section 9), so its Present_Value stays READ-ONLY: the alarm
    //    fires when the PEER's value crosses a limit (>90 or <10), not when a
    //    client writes Diamond. Reliability is optional on an Analog Value; enable
    //    it so Diamond can say when that reading is not to be trusted (the peer
    //    went silent, or reports its own sensor faulty). The stack builds the
    //    FAULT bit of Status_Flags from it.
    if (!BACnetStack_SetPropertyEnabled(g_deviceInstance, OBJECT_TYPE_ANALOG_VALUE,
                                        ANALOG_VALUE_INSTANCE, PROPERTY_IDENTIFIER_RELIABILITY, true)) {
        printf("Error: Failed to enable Reliability on Analog Value 1 (Diamond).\n");
        return false;
    }

    // 2) Create Notification Class 1 "Crimson" - it holds the recipient list and the
    //    notification priority for each transition (to-offnormal / to-fault / to-normal).
    if (!BACnetStack_AddNotificationClassObject(
            g_deviceInstance, NOTIFICATION_CLASS_INSTANCE,
            NC_PRIORITY_TO_OFFNORMAL, NC_PRIORITY_TO_FAULT, NC_PRIORITY_TO_NORMAL,
            true /*toOffNormalAckRequired*/, false /*toFaultAck*/, true /*toNormalAck*/)) {
        printf("Error: Failed to add Notification Class 1 (Crimson).\n");
        return false;
    }

    // 3) Add a recipient to Crimson - WHERE the alarm notifications go. We address it
    //    by ADDRESS (the form the stack can actually send to). The MAC is the
    //    BACnet/IP recipient: four IP octets followed by the two-octet UDP port.
    //    validDays 0x7F = every day; the time window 00:00:00 - 23:59:59 = always.
    //
    //    BACnet/IP only. On the other data links Notification Class 1 starts with
    //    an EMPTY Recipient_List, and a management station writes one (it is
    //    writable, below) - the address form of a recipient is the data link's own
    //    MAC, and a broadcast recipient means something different on each.
    if (g_options.dataLink == DataLink::IPv4) {
        uint8_t recipientMac[6];
        if (RECIPIENT_USE_BROADCAST) {
            LocalBroadcastConnString(recipientMac);
        } else {
            memcpy(recipientMac, RECIPIENT_IP, 4);
            recipientMac[4] = (uint8_t)(g_bacnetIpUdpPort >> 8);
            recipientMac[5] = (uint8_t)(g_bacnetIpUdpPort & 0xFF);
        }
        const uint8_t validDaysAll = 0x7F;
        if (!BACnetStack_AddRecipientToNotificationClass(
                g_deviceInstance, NOTIFICATION_CLASS_INSTANCE,
                validDaysAll,
                0, 0, 0, 0,         // from 00:00:00.00
                23, 59, 59, 99,     // to   23:59:59.99
                RECIPIENT_PROCESS_IDENTIFIER,
                false,              // issue UNCONFIRMED notifications (works to a broadcast)
                true, true, true,   // notify on to-offnormal, to-fault, to-normal
                false, 0,           // NOT using the device choice
                true,               // use the ADDRESS choice
                0,                  // network number 0 = this local network
                recipientMac, sizeof(recipientMac))) {
            printf("Error: could not seed the Notification Class recipient (Crimson).\n");
            return false;
        }
    }  // BACnet/IP only

    // 4) Turn on intrinsic event reporting for Diamond, routed through Crimson.
    if (!BACnetStack_SetAlarmsAndEventsForObjectEnabled(
            g_deviceInstance, OBJECT_TYPE_ANALOG_VALUE, ANALOG_VALUE_INSTANCE,
            NOTIFICATION_CLASS_INSTANCE, NOTIFY_TYPE_ALARM,
            true /*enableToOffNormal*/, false /*enableToFault*/, true /*enableToNormal*/,
            true /*enableEventDetection*/,
            true /*enabled - 6.x dropped this argument's default, so pass it explicitly*/)) {
        printf("Error: could not enable alarms on Analog Value 1 (Diamond).\n");
        return false;
    }

    // AE-CRL-B: make Crimson's Recipient_List WRITABLE so a management station can
    // redirect it at run time (AE-CRL-B; 135-2024 12.21.28). The stack decodes and stores the written BACnetDestination list
    // itself - this is a constructed, stack-generated property, so nothing here
    // needs a Set callback. A device-instance recipient written this way is
    // resolved the same DAB/Who-Is way as one seeded above (see the comment on
    // RECIPIENT_PROCESS_IDENTIFIER).
    if (!BACnetStack_SetPropertyWritable(g_deviceInstance, OBJECT_TYPE_NOTIFICATION_CLASS,
                                         NOTIFICATION_CLASS_INSTANCE, PROPERTY_IDENTIFIER_RECIPIENT_LIST, true)) {
        printf("Error: could not make Notification Class 1 (Crimson) Recipient_List writable.\n");
        return false;
    }

    // 5) Give Diamond an OutOfRange event algorithm: NORMAL while
    //    LOW_LIMIT <= Present_Value <= HIGH_LIMIT, else OFFNORMAL. The deadband
    //    is the hysteresis applied when returning to normal.
    if (!BACnetStack_SetIntrinsicOutOfRangeAlgorithm(
            g_deviceInstance, OBJECT_TYPE_ANALOG_VALUE, ANALOG_VALUE_INSTANCE,
            ANALOG_VALUE_LOW_LIMIT, ANALOG_VALUE_HIGH_LIMIT, ANALOG_VALUE_DEADBAND,
            true /*enableLowLimit*/, true /*enableHighLimit*/,
            ANALOG_VALUE_TIME_DELAY, false, 0, true /*enable*/)) {
        printf("Error: could not arm the OutOfRange algorithm on Diamond.\n");
        return false;
    }
    return true;
}

// --- SCHED-E-B: Schedule 1 (Saffron) and Calendar 1 (Cream) -----------------
static bool AddScheduleAndCalendar() {
    // Saffron writes Chartreuse's (Analog Output 1) Present_Value at
    // SCHEDULE_WRITE_PRIORITY whenever a Weekly_Schedule or Exception_Schedule
    // entry is active; Schedule_Default applies the rest of the time.
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_SCHEDULE, SCHEDULE_INSTANCE)) {
        printf("Error: Failed to add Schedule 1 (Saffron).\n");
        return false;
    }
    // Calendar 1 (Cream) is STACK-HELD: after BACnetStack_AddCalendarObject the
    // stack stores Cream's Date_List, serves it on ReadProperty, and derives
    // Present_Value itself (TRUE when the device's Local_Date matches any entry,
    // re-checked every tick, with COV). No Present_Value / Date_List callback is
    // needed - the stack answers first. (A Calendar added only with
    // BACnetStack_AddObject is served by your callbacks.)
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_CALENDAR, CALENDAR_INSTANCE)) {
        printf("Error: Failed to add Calendar 1 (Cream).\n");
        return false;
    }
    if (!BACnetStack_AddCalendarObject(g_deviceInstance, CALENDAR_INSTANCE)) {
        printf("Error: Failed to make Calendar 1 (Cream) stack-held.\n");
        return false;
    }
    // One Date_List entry: December 25 of EVERY year (year 0 = any year,
    // weekday 255 = any day of the week). BACnetStack_AddCalendarDateRangeEntry
    // and BACnetStack_AddCalendarWeekNDayEntry add the other two
    // BACnetCalendarEntry forms (a date range; e.g. "4th Thursday of November").
    if (!BACnetStack_AddCalendarDateEntry(g_deviceInstance, CALENDAR_INSTANCE,
                                          0 /*any year*/, 12, 25, 255 /*any weekday*/)) {
        printf("Error: Failed to add Cream's December 25 Date_List entry.\n");
        return false;
    }
    // Let BACnet clients edit the holiday list (WriteProperty, AddListElement,
    // RemoveListElement on Date_List). Read-only by default.
    if (!BACnetStack_SetPropertyWritable(g_deviceInstance, OBJECT_TYPE_CALENDAR, CALENDAR_INSTANCE,
                                         PROPERTY_IDENTIFIER_DATE_LIST, true)) {
        printf("Error: Failed to make Cream's Date_List writable.\n");
        return false;
    }
    if (!BACnetStack_AddScheduleObject(g_deviceInstance, SCHEDULE_INSTANCE)) {
        printf("Error: Failed to create the stack-held schedule data for Saffron.\n");
        return false;
    }
    // Reference 1: LOCAL - Analog Output 1 (Chartreuse) Present_Value, on this device.
    if (!BACnetStack_AddScheduleObjectPropertyReference(
            g_deviceInstance, SCHEDULE_INSTANCE,
            g_deviceInstance, OBJECT_TYPE_ANALOG_OUTPUT, ANALOG_OUTPUT_INSTANCE,
            PROPERTY_IDENTIFIER_PRESENT_VALUE, false, 0)) {
        printf("Error: Failed to point Saffron at Analog Output 1 (Chartreuse).\n");
        return false;
    }
    // Reference 2: REMOTE (SCHED-E-B) - a peer device's Analog Output 1
    // Present_Value. Each AddScheduleObjectPropertyReference call APPENDS (no
    // replace, no dedup - see the stack header's own doc comment), so Saffron now
    // fans every transition out to BOTH Chartreuse and the remote target. Passing
    // a refDeviceInstance other than this device's own adds that device to the
    // stack's Device Address Binding table and starts background binding traffic
    // for it - the remote write only succeeds once that device has been
    // discovered (it answers Who-Is with I-Am), which is why this demo needs a
    // running peer instance (tests/bc_setup.py plays one) rather than working
    // standalone. See README "Verify".
    if (!BACnetStack_AddScheduleObjectPropertyReference(
            g_deviceInstance, SCHEDULE_INSTANCE,
            REMOTE_DEVICE_INSTANCE, OBJECT_TYPE_ANALOG_OUTPUT, REMOTE_ANALOG_OUTPUT_INSTANCE,
            PROPERTY_IDENTIFIER_PRESENT_VALUE, false, 0)) {
        printf("Error: Failed to point Saffron at the remote peer's Analog Output 1 (SCHED-E-B).\n");
        return false;
    }
    if (!BACnetStack_SetSchedulePriorityForWriting(g_deviceInstance, SCHEDULE_INSTANCE, SCHEDULE_WRITE_PRIORITY)) {
        printf("Error: Failed to set Saffron's Priority_For_Writing.\n");
        return false;
    }
    if (!BACnetStack_SetScheduleDefault(g_deviceInstance, SCHEDULE_INSTANCE,
                                        4 /*Real*/, 0, SCHEDULE_DEFAULT_VALUE)) {
        printf("Error: Failed to set Saffron's Schedule_Default.\n");
        return false;
    }
    // Effective for the current calendar year - a wide, obviously-safe window for
    // a demo device; a real deployment would set the actual commissioning period.
    if (!BACnetStack_SetScheduleEffectivePeriod(g_deviceInstance, SCHEDULE_INSTANCE,
                                                0, 1, 1, 0, 12, 31)) {
        printf("Error: Failed to set Saffron's Effective_Period.\n");
        return false;
    }
    // One weekly transition: every Monday at 08:00, Chartreuse moves to the demo
    // value. (Weekly_Schedule day order is 0=Monday..6=Sunday - see
    // BACnetStack_AddScheduleWeeklyTimeValue's doc comment - NOT C's tm_wday.)
    if (!BACnetStack_AddScheduleWeeklyTimeValue(g_deviceInstance, SCHEDULE_INSTANCE,
                                                0 /*Monday*/, 8, 0, 0, 0,
                                                4 /*Real*/, 0, SCHEDULE_DEMO_VALUE)) {
        printf("Error: Failed to add Saffron's weekly Monday 08:00 transition.\n");
        return false;
    }
    // One exception: a CALENDAR REFERENCE to Cream. On every date in Cream's
    // Date_List (December 25, plus anything a client adds), the exception's
    // time-value applies from 00:00 and overrides the weekly schedule. The
    // Calendar must be stack-held (above) for a reference to ever match.
    // (BACnetStack_AddScheduleExceptionEventWithCalendarEntry is the inline
    // alternative: the date lives in the Schedule itself, not in a Calendar.)
    uint32_t exceptionIndex = 0;
    if (!BACnetStack_AddScheduleExceptionEventWithCalendarReference(
            g_deviceInstance, SCHEDULE_INSTANCE, CALENDAR_INSTANCE,
            1 /*eventPriority: highest*/, &exceptionIndex)) {
        printf("Error: Failed to add Saffron's Calendar 1 (Cream) exception event.\n");
        return false;
    }
    if (!BACnetStack_AddScheduleExceptionTimeValue(g_deviceInstance, SCHEDULE_INSTANCE,
                                                   exceptionIndex, 0, 0, 0, 0,
                                                   4 /*Real*/, 0, SCHEDULE_EXCEPTION_VALUE)) {
        printf("Error: Failed to add Saffron's Cream exception time-value.\n");
        return false;
    }
    return true;
}

// --- DM-BR-B: File 1 (Ivory) - backup/restore payload carrier ---------------
static bool AddBackupFile() {
    if (!BACnetStack_AddFileObject(g_deviceInstance, FILE_INSTANCE, true /*isWritable*/,
                                   true /*isConfigurationFile*/, (uint8_t)FILE_ACCESS_METHOD_STREAM)) {
        printf("Error: Failed to add File 1 (Ivory).\n");
        return false;
    }
    if (!BACnetStack_SetPropertyWritable(g_deviceInstance, OBJECT_TYPE_FILE, FILE_INSTANCE,
                                         PROPERTY_IDENTIFIER_ARCHIVE, true)) {
        printf("Error: Failed to make Archive writable on File 1 (Ivory).\n");
        return false;
    }
    if (!BACnetStack_SetBackupAndRestoreEnabled(g_deviceInstance, 5 /*backupPreparationTime*/,
                                                5 /*restorePreparationTime*/, 5 /*restoreCompletionTime*/,
                                                120 /*backupFailureTimeout*/, true)) {
        printf("Error: could not enable Backup and Restore (DM-BR-B).\n");
        return false;
    }
    // Modification_Date starts at the object's creation (135-2024 cl. 12.13.7).
    FileModified();
    return true;
}

// --- T-VMT-I-B / T-ATR-B: Trend Log 1 (Lilac) and Trend Log Multiple 1 (Magenta)
// https://bacnetstack.com/documentation/using-the-stack/cov-alarms-trends/
static bool AddTrendLogs() {
    // AddTrendLogObject creates the object itself (no separate AddObject call,
    // unlike Schedule/Calendar). isLoggedObjectInRemoteDevice MUST be false - the
    // stack does not implement remote-object trend logging (see the header's own
    // doc comment); this example only logs local points, matching the profile's
    // requirement.
    if (!BACnetStack_AddTrendLogObject(g_deviceInstance, TREND_LOG_INSTANCE,
                                       OBJECT_TYPE_ANALOG_INPUT, ANALOG_INPUT_INSTANCE,
                                       PROPERTY_IDENTIFIER_PRESENT_VALUE, false, 0,
                                       TREND_LOG_MAX_BUFFER_SIZE, false, 0)) {
        printf("Error: Failed to add Trend Log 1 (Lilac).\n");
        return false;
    }
    // Bound the logging window (T-ATR-B) BEFORE enabling polled logging: active
    // from now through 10 minutes from now. In the other order Record_Count
    // never increments.
    //
    // Build the window from the clock the stack compares it against: common/'s
    // device clock (GetDeviceTime, the host clock at start-up). This example
    // serves no Device UTC_Offset, so the stack's "now" is UTC: use gmtime, not
    // localtime.
    // A local-time window is offset from it on any host not in UTC, and west of
    // UTC its Stop_Time is already past, so nothing is ever logged.
    {
        time_t nowSeconds = CASExampleHelper::GetDeviceTime();
        struct tm nowTmBuf;
        struct tm stopTmBuf;
        time_t stopSeconds = nowSeconds + 600; // 10 minutes
#if defined(_WIN32)
        gmtime_s(&nowTmBuf, &nowSeconds);
        gmtime_s(&stopTmBuf, &stopSeconds);
#else
        gmtime_r(&nowSeconds, &nowTmBuf);
        gmtime_r(&stopSeconds, &stopTmBuf);
#endif
        if (!BACnetStack_SetTrendLogStartStopTime(
                g_deviceInstance, OBJECT_TYPE_TREND_LOG, TREND_LOG_INSTANCE,
                (uint8_t)nowTmBuf.tm_hour, (uint8_t)nowTmBuf.tm_min, (uint8_t)nowTmBuf.tm_sec, 0,
                (uint8_t)nowTmBuf.tm_year, (uint8_t)(nowTmBuf.tm_mon + 1), (uint8_t)nowTmBuf.tm_mday, 255,
                (uint8_t)stopTmBuf.tm_hour, (uint8_t)stopTmBuf.tm_min, (uint8_t)stopTmBuf.tm_sec, 0,
                (uint8_t)stopTmBuf.tm_year, (uint8_t)(stopTmBuf.tm_mon + 1), (uint8_t)stopTmBuf.tm_mday, 255)) {
            printf("Error: Failed to set Lilac's Start_Time/Stop_Time window.\n");
            return false;
        }
    }
    if (!BACnetStack_SetTrendLogTypeToPolled(g_deviceInstance, OBJECT_TYPE_TREND_LOG, TREND_LOG_INSTANCE,
                                             true /*enable*/, false /*stopWhenFull*/,
                                             TREND_LOG_POLL_INTERVAL_HUNDREDTHS)) {
        printf("Error: Failed to set Lilac to polled logging.\n");
        return false;
    }
    // T-ATR-B is AUTOMATED trend retrieval: the device must TELL a client that the
    // buffer has new records (135-2024 K.4.5), not only answer ReadRange. Lilac
    // reports intrinsically with the BUFFER_READY algorithm (cl. 13.3.7) through
    // Notification Class 1 (Crimson), as an EVENT: every
    // TREND_LOG_NOTIFICATION_THRESHOLD new records it sends an EventNotification
    // carrying Buffer_Property, Previous_Notification and Current_Notification, so
    // a client can fetch just the new records with ReadRange. Adds Event_State,
    // Notification_Class, Event_Enable, Notify_Type, Notification_Threshold,
    // Records_Since_Notification, Last_Notify_Record and the other reporting
    // properties to Lilac. BUFFER_READY notifies without changing Event_State
    // (it stays NORMAL), so it is reported on the TO-NORMAL transition bit.
    if (!BACnetStack_SetAlarmsAndEventsForObjectEnabled(
            g_deviceInstance, OBJECT_TYPE_TREND_LOG, TREND_LOG_INSTANCE,
            NOTIFICATION_CLASS_INSTANCE, NOTIFY_TYPE_EVENT,
            true /*enableToOffNormal*/, false /*enableToFault*/, true /*enableToNormal*/,
            true /*enableEventDetection*/, true /*enabled*/)) {
        printf("Error: could not enable event reporting on Trend Log 1 (Lilac).\n");
        return false;
    }
    if (!BACnetStack_SetIntrinsicBufferReadyAlgorithm(g_deviceInstance, OBJECT_TYPE_TREND_LOG, TREND_LOG_INSTANCE,
                                                      TREND_LOG_NOTIFICATION_THRESHOLD, 0 /*no time delay, cl. 13.3.7*/,
                                                      true /*enable*/)) {
        printf("Error: could not arm the BUFFER_READY algorithm on Lilac.\n");
        return false;
    }

    // --- T-VMT-I-B / T-ATR-B: Trend Log Multiple 1 (Magenta) - polls several points ---
    if (!BACnetStack_AddTrendLogMultipleObject(g_deviceInstance, TREND_LOG_MULTIPLE_INSTANCE,
                                               TREND_LOG_MULTIPLE_MAX_BUFFER_SIZE)) {
        printf("Error: Failed to add Trend Log Multiple 1 (Magenta).\n");
        return false;
    }
    if (!BACnetStack_AddLoggedObjectToTrendLogMultiple(
            g_deviceInstance, TREND_LOG_MULTIPLE_INSTANCE,
            OBJECT_TYPE_ANALOG_INPUT, ANALOG_INPUT_INSTANCE, PROPERTY_IDENTIFIER_PRESENT_VALUE,
            false, 0, false, 0)) {
        printf("Error: Failed to point Magenta at Bronze.\n");
        return false;
    }
    if (!BACnetStack_AddLoggedObjectToTrendLogMultiple(
            g_deviceInstance, TREND_LOG_MULTIPLE_INSTANCE,
            OBJECT_TYPE_ANALOG_VALUE, ANALOG_VALUE_INSTANCE, PROPERTY_IDENTIFIER_PRESENT_VALUE,
            false, 0, false, 0)) {
        printf("Error: Failed to point Magenta at Diamond.\n");
        return false;
    }
    if (!BACnetStack_AddLoggedObjectToTrendLogMultiple(
            g_deviceInstance, TREND_LOG_MULTIPLE_INSTANCE,
            OBJECT_TYPE_ANALOG_OUTPUT, ANALOG_OUTPUT_INSTANCE, PROPERTY_IDENTIFIER_PRESENT_VALUE,
            false, 0, false, 0)) {
        printf("Error: Failed to point Magenta at Chartreuse.\n");
        return false;
    }
    if (!BACnetStack_SetTrendLogTypeToPolled(g_deviceInstance, OBJECT_TYPE_TREND_LOG_MULTIPLE, TREND_LOG_MULTIPLE_INSTANCE,
                                             true /*enable*/, false /*stopWhenFull*/,
                                             TREND_LOG_POLL_INTERVAL_HUNDREDTHS)) {
        printf("Error: Failed to set Magenta to polled logging.\n");
        return false;
    }
    return true;
}

// --- Announce the device, and the data link's own work ----------------------
// Who-Is is answered automatically. The spec also requires a device to
// announce itself on start-up, so broadcast an unsolicited I-Am (to the
// Network Port's own network). A B-BC must also be able to DISCOVER other
// devices (DM-DDB-A), so broadcast a Who-Is too - every device that hears it
// answers with its I-Am.
//
// At once on BACnet/IP and BACnet/IPv6. LATER on the other two, which have no
// wire to send on yet:
//   MS/TP     - the engine starts on the first BACnetStack_Tick(), and a
//               station may only send while it holds the token. Sent once it
//               has joined the token ring (or after MSTP_ANNOUNCE_TIMEOUT).
//   BACnet/SC - every message goes through the hub. Sent once the hub
//               connection is up (and again after a reconnect).
static bool g_announcementPending = true;
static std::chrono::steady_clock::time_point g_startTime;
static const uint32_t MSTP_ANNOUNCE_TIMEOUT_MILLISECONDS = 10000;
static const uint32_t MSTP_STATUS_INTERVAL_MILLISECONDS = 10000;
static std::chrono::steady_clock::time_point g_lastMstpStatus;
static const uint32_t MSTP_TOKEN_RING_SNAPSHOT_MILLISECONDS = 60000;
static bool g_wasInTokenRing = false;
static bool g_tokenRingSnapshotPending = false;
static std::chrono::steady_clock::time_point g_joinedTokenRingTime;

static void AnnounceDevice() {
    g_startTime = std::chrono::steady_clock::now();
    g_lastMstpStatus = g_startTime;
    g_joinedTokenRingTime = g_startTime;
    if (IsIpDataLink()) {
        SendIAmBroadcast();
        SendWhoIsBroadcast();
        g_announcementPending = false;
    }
}

// Run once per pass of the main loop: the MS/TP engine and its start-up
// announcement, or the BACnet/SC hub connection.
static void ServiceDataLink() {
    if (g_options.dataLink == DataLink::MSTP) {
        // Run the MS/TP engine. It must run at least every few milliseconds -
        // the token, and every reply, is timed. This loop sleeps 1 ms a pass.
        MstpDataLink::Loop(MSTP_NETWORK_PORT_INSTANCE);
        const bool inTokenRing = MstpDataLink::IsInTokenRing(MSTP_NETWORK_PORT_INSTANCE);
        if (g_announcementPending &&
            (inTokenRing || MillisecondsSince(g_startTime) > MSTP_ANNOUNCE_TIMEOUT_MILLISECONDS)) {
            printf("MS/TP: %s - sending the start-up I-Am and Who-Is.\n",
                   inTokenRing ? "in the token ring" : "no token ring yet");
            SendIAmBroadcast();
            SendWhoIsBroadcast();
            g_announcementPending = false;
        }
        // Joining or leaving the token ring is worth a line with the
        // counters - and so is one more look a minute after joining, which
        // shows the token keeps coming round (frames sent and heard climb).
        if (inTokenRing != g_wasInTokenRing) {
            g_wasInTokenRing = inTokenRing;
            printf("MS/TP: %s the token ring.\n", inTokenRing ? "joined" : "LEFT");
            MstpDataLink::PrintCounters(MSTP_NETWORK_PORT_INSTANCE);
            if (inTokenRing) {
                g_joinedTokenRingTime = std::chrono::steady_clock::now();
                g_tokenRingSnapshotPending = true;
            }
        }
        if (inTokenRing && g_tokenRingSnapshotPending &&
            MillisecondsSince(g_joinedTokenRingTime) > MSTP_TOKEN_RING_SNAPSHOT_MILLISECONDS) {
            g_tokenRingSnapshotPending = false;
            printf("MS/TP: one minute in the token ring:\n");
            MstpDataLink::PrintCounters(MSTP_NETWORK_PORT_INSTANCE);
        }
        // While the station has not found the token ring, say what the
        // engine sees, so a wrong baud rate or wiring is easy to spot.
        if (!inTokenRing && MillisecondsSince(g_lastMstpStatus) > MSTP_STATUS_INTERVAL_MILLISECONDS) {
            g_lastMstpStatus = std::chrono::steady_clock::now();
            printf("MS/TP: not in a token ring yet:\n");
            MstpDataLink::PrintCounters(MSTP_NETWORK_PORT_INSTANCE);
        }
    }
#ifdef BBC_WITH_SC
    if (g_options.dataLink == DataLink::SC) {
        // Move WebSocket frames, and tell the stack about connection changes.
        ScNode::Service();
        if (ScNode::TakeHubConnectedEvent()) {
            printf("BACnet/SC: connected to the hub %s - sending I-Am and Who-Is.\n",
                   ScNode::ConnectedHubUri().c_str());
            SendIAmBroadcast();
            SendWhoIsBroadcast();
            g_announcementPending = false;
        }
    }
#endif
}

// --- Deferred restart (DM-RD-B) ---------------------------------------------
static void RestartIfDue() {
    // ReinitializeDevice only ARMED the restart; the SimpleACK has now had a
    // full second of ticks to reach the wire, so it is safe to act.
    //
    // A real device calls its platform reset here (reboot / watchdog / a
    // longjmp back to power-on init) and never returns from this block. This
    // example has no hardware to reset, so it demonstrates the equivalent
    // in-process work honestly rather than pretending:
    //
    //   COLDSTART - the full power-on path: every object returns to its
    //               start-up value, all commanded priorities are relinquished,
    //               and the device re-announces itself with an I-Am (which is
    //               what a client watches for to know the restart finished).
    //   WARMSTART - re-initialize communications but keep the process state a
    //               reboot would have preserved; the outputs a controls
    //               engineer commanded stay commanded. Still re-announces.
    //
    // A real device would also record Last_Restart_Reason and
    // Time_Of_Device_Restart at this point.
    CASExampleHelper::RestartKind restartKind;
    if (CASExampleHelper::RestartDue(&restartKind)) {
        if (restartKind == CASExampleHelper::RestartKind::Cold) {
            printf("Restart: COLDSTART - restoring power-on state.\n");
            g_analogInput1Value = 21.5f;
            g_analogValue1Value = 50.0f;
            const Commandable analogOutputAtPowerOn = { { false }, { 0 }, 20.0 };
            const Commandable binaryOutputAtPowerOn = { { false }, { 0 }, 0.0 };
            const Commandable multiStateOutputAtPowerOn = { { false }, { 0 }, 1.0 };
            g_analogOutput = analogOutputAtPowerOn;
            g_binaryOutput = binaryOutputAtPowerOn;
            g_multiStateOutput = multiStateOutputAtPowerOn;
        } else {
            printf("Restart: WARMSTART - re-initializing, keeping commanded values.\n");
        }
        // Both kinds re-announce: a restarted device must issue an I-Am so
        // clients that had it bound learn it is back (and re-bind if its
        // address changed).
        SendIAmBroadcast();
        printf("Restart: complete. Device %u is back.\n", g_deviceInstance);
    }
}

// --- Interactive keys --------------------------------------------------------
// Returns false when the user asked to quit.
static bool HandleKey() {
    switch (CASExampleHelper::PollKey()) {
        case CASExampleHelper::KeyCommand::Help:
            CASExampleHelper::PrintHelp(APP_NAME, APP_VERSION);
            break;
        case CASExampleHelper::KeyCommand::Quit:
            return false;
        case CASExampleHelper::KeyCommand::ArrowUp:
            g_analogInput1Value += 1.1f;
            printf("Analog Input 1 (Bronze) = %.1f C\n", g_analogInput1Value);
            break;
        case CASExampleHelper::KeyCommand::ArrowDown:
            g_analogInput1Value -= 1.1f;
            printf("Analog Input 1 (Bronze) = %.1f C\n", g_analogInput1Value);
            break;
        case CASExampleHelper::KeyCommand::DemoAdvance: {
            // Schedule demo ('s'): add a Weekly_Schedule transition for RIGHT NOW
            // (today, current h:m:s) instead of waiting for the pre-seeded
            // Monday 08:00 entry. The schedule engine evaluates Weekly_Schedule
            // against the device clock (Local_Date / Local_Time) on every tick,
            // so once this entry exists it is immediately the latest transition
            // today and Chartreuse (Analog Output 1) moves to
            // SCHEDULE_DEMO_VALUE at SCHEDULE_WRITE_PRIORITY on the next tick.
            struct tm nowTm;
            if (!GetCurrentLocalTm(&nowTm)) {
                break;
            }
            // BACnetDailySchedule day order is 0=Monday..6=Sunday; tm_wday is
            // 0=Sunday..6=Saturday, so shift it.
            const uint8_t dayOffset = (uint8_t)((nowTm.tm_wday + 6) % 7);
            if (BACnetStack_AddScheduleWeeklyTimeValue(
                    g_deviceInstance, SCHEDULE_INSTANCE, dayOffset,
                    (uint8_t)nowTm.tm_hour, (uint8_t)nowTm.tm_min, (uint8_t)nowTm.tm_sec, 0,
                    4 /*Real*/, 0, SCHEDULE_DEMO_VALUE)) {
                printf("Schedule 1 (Saffron): added a Weekly_Schedule entry for right now "
                       "(%02u:%02u:%02u) -> Analog Output 1 (Chartreuse) moves to %.1f at "
                       "priority %u on the next tick.\n",
                       nowTm.tm_hour, nowTm.tm_min, nowTm.tm_sec,
                       SCHEDULE_DEMO_VALUE, SCHEDULE_WRITE_PRIORITY);
            } else {
                printf("Error: could not add the demo Weekly_Schedule entry.\n");
            }
            break;
        }
        case CASExampleHelper::KeyCommand::Metrics:
            // 'm': the MS/TP engine's counters (frames, tokens, errors).
            if (g_options.dataLink == DataLink::MSTP) {
                MstpDataLink::PrintCounters(MSTP_NETWORK_PORT_INSTANCE);
            } else {
                printf("'m' shows the MS/TP counters (--datalink mstp).\n");
            }
            break;
        case CASExampleHelper::KeyCommand::None:
        default:
            break;
    }
    return true;
}

// -----------------------------------------------------------------------------
// 11. main(): load the stack, create the device and its objects, then run it
// -----------------------------------------------------------------------------
int main(int argc, char** argv) {
    // Show printf output immediately, even when stdout is piped to a file.
    setvbuf(stdout, NULL, _IONBF, 0);

    // --- Load the CAS BACnet Stack -------------------------------------------
    // Required in every link mode (source/static/DLL) before any other
    // BACnetStack_* call - see CASBACnetStackAdapter.h. In DLL mode this is the
    // step that actually resolves the symbols; skipping it there is a null-pointer
    // call, not a silent no-op, so it comes before even --version (which calls
    // BACnetStack_GetAPIMajorVersion() to print the linked stack's version).
    if (!LoadBACnetFunctions()) {
        fprintf(stderr, "Error: failed to load the CAS BACnet Stack: %s\n",
                CASBACnetStackAdapter_LastError());
        return 1;
    }

    // Firmware_Revision is the stack's version (Application_Software_Version is
    // APP_VERSION). Set it after LoadBACnetFunctions(), which loads these getters.
    {
        char buf[32];
        snprintf(buf, sizeof(buf), "%u.%u.%u.%u",
                 BACnetStack_GetAPIMajorVersion(), BACnetStack_GetAPIMinorVersion(),
                 BACnetStack_GetAPIPatchVersion(), BACnetStack_GetAPIBuildVersion());
        g_firmwareRevision = buf;
    }

    // --- Command line + version --------------------------------------------
    // --help / --version print and exit, and a bad option is reported, before we
    // open a socket or a serial port or touch the stack. command_line.cpp checks
    // every option, including the ones that only make sense on another data link.
    switch (ParseCommandLine(argc, argv, APP_NAME, APP_VERSION, &g_options)) {
        case ParseResult::ExitSuccess: return 0;
        case ParseResult::ExitError:   return 1;
        case ParseResult::Run:         break;
    }
    g_deviceInstance = g_options.deviceInstance;
    // --deviceName: a bad name warns and keeps the default (command_line.cpp lets it through).
    g_deviceName = CASExampleHelper::ParseDeviceNameArg(argc, argv, DEVICE_NAME);
    g_dccPassword = CASExampleHelper::ParseDccPasswordArg(argc, argv, DEFAULT_DCC_PASSWORD);
    CASExampleHelper::ParseXmlLogArg(argc, argv); // --xml: dump every RX/TX frame as XML instead of one line (off by default)
    CASExampleHelper::PrintVersion(APP_NAME, APP_VERSION);
    if (g_dccPassword[0] != '\0') {
        // Say THAT a password is set, never what it is.
        printf("FYI: DeviceCommunicationControl and ReinitializeDevice require a password (--dcc-password).\n");
    }
    printf("FYI: Data link: %s (Network Port %u). Run with --help for the others.\n",
           DataLinkName(g_options.dataLink), ActiveNetworkPortInstance());

#ifndef BBC_WITH_SC
    // This executable was built without BACnet/SC: CMake did not find
    // libwebsockets, OpenSSL and zlib. Say how to get them, rather than failing
    // somewhere obscure.
    if (g_options.dataLink == DataLink::SC) {
        printf("Error: this build does not include BACnet/SC (--datalink sc).\n"
               "  BACnet/SC needs libwebsockets, OpenSSL and zlib. Rebuild with them, e.g. on Windows\n"
               "  with vcpkg (Visual Studio ships one - run from a Developer PowerShell):\n"
               "      cmake -B build -S .            (VCPKG_ROOT set: vcpkg.json's libraries are installed)\n"
               "      cmake --build build --config Release\n"
               "  On Linux: sudo apt install libwebsockets-dev libssl-dev zlib1g-dev, then the same two\n"
               "  commands. CMake prints \"B-BC: BACnet/SC is built\" when it found them.\n"
               "  See \"Building with BACnet/SC\" in README.md.\n");
        return 1;
    }
#else
    // --import-cari: install a Certificate Authority's response and stop. The
    // next start runs with the new certificate.
    if (!g_options.importCariZip.empty()) {
        return ScNode::ImportCari(g_options.scCertificateDirectory, g_deviceInstance, g_options.importCariZip);
    }
#endif

    // --- Open the data link, register the callbacks ---------------------------
    if (!OpenDataLink()) {
        return 1;
    }
    RegisterCallbacks();

    // --- Create the device and enable its services ---------------------------
    if (!BACnetStack_AddDevice(g_deviceInstance)) {
        printf("Error: Failed to add the Device %u.\n", g_deviceInstance);
        return 1;
    }
    if (!EnableServices()) {
        return 1;
    }

    // --- Add the objects, then configure them (section 10, in this order) ----
    if (!AddSensorObjects() ||
        !AddOutputAndValueObjects() ||
        !AddNetworkPort() ||
        !EnableOptionalProperties() ||
        !MakeOutputsCommandable() ||
        !ConfigureAlarming() ||
        !AddScheduleAndCalendar() ||
        !AddBackupFile() ||
        !AddTrendLogs()) {
        return 1;
    }

    // --- Announce the device ------------------------------------------------
    AnnounceDevice();

    printf("FYI: Device %u (\"%s\") ready. Vendor ID %u. Press 'h' for help.\n",
           g_deviceInstance, g_deviceName, VENDOR_IDENTIFIER);
    // The tutorial starts with no password so every client can try the
    // DM-DCC-B / DM-RD-B services. Say so, every start: on BACnet/SC that
    // password is all that stands between any peer on the hub and rewriting
    // and activating this device's certificate Files.
    if (g_dccPassword[0] == '\0') {
        printf("Warning: no DeviceCommunicationControl / ReinitializeDevice password (--dcc-password not "
               "given): any BACnet client can silence or restart this device%s. Set one before using it "
               "outside a test bench.\n",
               g_options.dataLink == DataLink::SC ? ", or replace and activate its BACnet/SC certificates" : "");
    }

    // --- Run the stack ------------------------------------------------------
    // BACnetStack_Tick() processes incoming messages and timers. Call it
    // continuously, and poll the keyboard for interactive commands.
    // https://bacnetstack.com/documentation/using-the-stack/lifecycle/
    bool running = true;
    while (running) {
        BACnetStack_Tick();
        ServiceDataLink();

        // DS-RP-A / DS-RPM-A: read the peer's sensor when a poll is due, and
        // notice when it has gone quiet (section 9). BACnet/IP and BACnet/IPv6
        // only (HookIAm binds the peer only there).
        PollPeer();

        RestartIfDue();
        running = HandleKey();

#if defined(_WIN32)
        Sleep(1); // 1 ms - be a good citizen, don't spin the CPU
#else
        usleep(1000);
#endif
    }

    CASExampleHelper::RestoreInput();
    g_udp.Disconnect();
    g_udp6.Disconnect();
    if (g_options.dataLink == DataLink::MSTP) {
        MstpDataLink::Close();
#if defined(_WIN32)
        timeEndPeriod(1);
#endif
    }
    return 0;
}
