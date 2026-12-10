# TODO - B-BC: what is not yet done or not yet proven

At v1.4.0, CAS BACnet Stack `6.x` @ `343774c8d` (6.3.0). Re-check every entry
whenever the stack version changes.

Every BIBB B-BC requires works, and the Wire Tests ([`tests/`](tests/README.md))
prove what a B-BC is for: reading a peer (DS-RP-A, DS-RPM-A), acting on the
reading, writing the peer (DS-WP-A, SCHED-E-B) and handling the peer going
silent. None of the items below is a `[KNOWN GAP]` in the Wire Tests: each is a
stack limit this example works around, this example's own scope, or something
not yet checked.

## 1. Reading another device works on BACnet/IP and BACnet/IPv6 only

**Status: stack limit, not filed.** Section 9 of `main.cpp` reads the peer by
decoding the ReadProperty-ACK in the receive callback, because the stack has no
hook that hands the application a confirmed-service ACK. On BACnet/IP and
BACnet/IPv6 the whole datagram passes through that callback; on MS/TP the
stack's byte-mode engine does the framing, so the application never sees the
APDU, and on BACnet/SC it arrives inside the hub's WebSocket frame. A hook that
delivers a ReadProperty / ReadPropertyMultiple ACK (decoded, or as APDU octets)
would make section 9 data-link independent.

## 2. `BACNET_NETWORK_PORT_DEFAULT` is no help with several data links

**Status: stack limit, not filed.** With more than one data link compiled in
(the default full build), the default port instance does not name the MS/TP
port; this example always names its Network Port instance explicitly.

## 3. "Unsupported datatype for callbacks" for Network Port 1's Command_Validation_Result

**Status: log noise, not filed.** The stack prints this line when a client
reads the property on `ipv4`; the read itself succeeds and the discovery Wire
Test passes.

## 4. Not checked yet

- macOS: nothing was built or run there. On Linux, MS/TP through
  `common/SimpleSerial` was built but not run on a bus.
- 76800 baud on Linux: termios has no `B76800` on most systems, so
  `SimpleSerial` refuses it there; a `termios2` / `BOTHER` custom rate would be
  needed.
- A USB serial adapter reports a write as done when the USB transfer completes,
  a little before the adapter's UART has sent the last octet. Not measured; if a
  station misses replies at high baud rates, look here first.
- Writing the MS/TP port's Max_Master / Max_Info_Frames and activating them.
- MS/TP at baud rates other than 38400 on the wire.
- The `ipv6` and `mstp` data links and Linux were last checked at an earlier
  stack version (release 1.3.0); `ipv4` on Windows is checked on every Wire
  Test run.

**BACnet/SC, checked by hand on 2026-12-09** (stack 6.1.2, Windows, a build
with BACnet/SC), with the B-SCHUB example as the primary and failover hubs and
a bacpypes3 client on the hub (B-SCHUB's `tests/sc/sc_client.py`):

- The first start writes `node-cari-request.zip` and stops;
  `tools/sign_cari_request.py` signs it with B-SCHUB's demo CA;
  `--import-cari` installs the response; the device connects to the hub and
  answers Who-Is through it.
- Every property in every object's Property_List reads (`Log_Buffer` gives
  read-access-denied, as it should: it is ReadRange-only). Network Port 4's
  hub URIs, hub connection statuses and certificate File references read
  correctly.
- File 2 (operational certificate): AtomicReadFile returns the installed
  certificate. File_Size 0 then AtomicWriteFile stages a new one, and
  ReinitializeDevice ACTIVATE_CHANGES installs it; the device reconnects to the
  hub with it. A non-certificate is refused (invalid-configuration-data) and
  nothing on disk changes; Network Port Command DISCARD_CHANGES drops it.
- Network Port Command GENERATE_CSR_FILE puts a request for a new key in File 5.
  The device stays connected with the old key until the certificate for the
  new one is written to File 2 and activated, then reconnects with it.
- Files 3 and 4 (issuer certificates), checked on 2026-12-10 with stack 6.3.0:
  AtomicReadFile returns the installed issuers. ACTIVATE_CHANGES refuses
  (invalid-configuration-data), changing nothing on disk, a non-certificate,
  issuers the operational certificate does not chain to, and two empty files;
  DISCARD_CHANGES drops each. It accepts a second CA in File 4, the two issuers
  swapped, and the originals put back; after each the device reconnects to the
  hub and Files 3 and 4 read back what was written. File_Size is writable on
  Files 2-4 (0 empties the staged copy), and `docs/objects.json` says so.
- Failover: with the primary hub stopped, the device connects to the failover
  hub (SC_Hub_Connector_State connected-to-failover, the primary's status
  records the connect error). When the primary hub is back, it returns to it.

## 5. Known limitations

None of these is a stack gap; they are this example's design, listed so a
support request can quote them.

- **All state is in memory.** Nothing is saved across a restart: Notification
  Class 1's `Recipient_List` (writable over the network), Calendar 1's
  `Date_List`, the Trend Logs' records, Schedule 1's exceptions and File 1
  return to their start-up values. The Device's instance and name come from
  `--deviceID` and `--deviceName` at each start.
- **Analog Value 1 "Diamond" cannot be driven from the network.** Its value is
  the controller's copy of peer 389002's Analog Input 1, so `Present_Value` and
  `Out_Of_Service` refuse writes (write-access-denied). Test steps that must
  force an alarm on it need the peer, or an operator.
- **Trend Log 1's BUFFER_READY to-normal needs an acknowledgement**
  (Notification Class 1 has Ack_Required TRUE for to-normal) and
  AcknowledgeAlarm accepts Diamond only, so that transition stays
  unacknowledged in GetEventInformation. The behaviour is conformant; a second
  Notification Class with no acknowledgement would remove the wrinkle.
- **`Record_Count` accepts only a write of 0** (it clears the log); any other
  value is refused with INVALID_VALUE_IN_THIS_STATE, because 135-2024
  cl. 12.25.15 defines only that write.
- **File 1 holds at most 4096 octets** (`FILE_MAX_SIZE`). A write of
  `File_Size` above that, or an AtomicWriteFile past it, is refused.
- **No peer, no reading.** Without a device 389002 on the network Diamond
  reports `communication-failure` (documented behaviour, not a fault).

## 6. The example's own next steps

- A Wire Test that receives Diamond's EventNotification and acknowledges it
  (AE-N-I-B, AE-ACK-B; today `controller_test.py` checks Event_State only).
  B-BC notifies the local subnet broadcast, which a test on the same host hears
  on Linux only (`wiretest.broadcast_listener`); a device-instance recipient
  written to Recipient_List would make it unicast and portable.
- A Wire Test that redirects Crimson's `Recipient_List` (AE-CRL-B).
- A Wire Test that drives ReinitializeDevice through a backup and a restore
  (DM-BR-B; `file_test.py` covers File 1 itself).
- A Wire Test that retrieves Magenta's records with ReadRange and finds the
  peer's humidity in them (T-VMT-I-B, T-ATR-B).
- A peer that answers the remote Schedule write with an Error (the other half
  of what happens when SCHED-E-B fails).
- A time-varying Bronze, so Trend Log 1 records something that changes.
