#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
# Public-domain example code (CC0) - see ../LICENSE.
"""B-BC Wire Test: DeviceCommunicationControl and ReinitializeDevice, with a password (DM-DCC-B, DM-RD-B).

    python3 tests/dcc_test.py [--exe build/BACnetExampleBBC] [--port 47838]

B-BC requires DM-DCC-B and DM-RD-B (135-2024 Annex L.4). The test starts the controller
with --dcc-password olive (the default is "", no password required). Cl. 16.1.1.3.1:
"If the 'Password' parameter is invalid or absent when a password is required ... an
Error-PDU with 'Error Class' = SECURITY and 'Error Code' = PASSWORD_FAILURE shall be
issued." Cl. 16.1.2: with DISABLE_INITIATION "the responding BACnet-user shall
discontinue the initiation of messages except for I-Am requests issued in accordance
with the Who-Is service procedure" - it stops initiating, and keeps answering. The
plain DISABLE (stop answering too) is deprecated, and a device at Protocol_Revision 30
refuses it.

    1. When it fails: DISABLE_INITIATION with a wrong password, and with none ->
       SECURITY / PASSWORD_FAILURE each time; the deprecated DISABLE with the right
       password -> SERVICES / SERVICE_REQUEST_DENIED; ReinitializeDevice with a wrong
       password -> SECURITY / PASSWORD_FAILURE. The controller still answers.
    2. DISABLE_INITIATION with the right password -> SimpleACK, and the console says
       so; a ReadProperty and a Who-Is are still answered ("disable initiation", not
       "disable").
    3. ENABLE with the right password -> SimpleACK; the controller answers as before.
    4. Started without --dcc-password, the controller requires none: a request with no
       password is accepted.

Exit code 0 = every check passed.
"""
import sys

import bc_setup as setup
import wiretest
from wiretest import alarm, codec, record

PASSWORD = "olive"   # started with --dcc-password olive
DCC_DISABLE = 1      # cl. 21 'Enable/Disable': disable (deprecated)
REINITIALIZE_WARMSTART = 1
ERROR_CODE_SERVICE_REQUEST_DENIED = 29   # cl. 21 BACnetErrorCode
SECURITY_PASSWORD_FAILURE = (alarm.ERROR_CLASS_SECURITY, alarm.ERROR_CODE_PASSWORD_FAILURE)
SERVICES_SERVICE_REQUEST_DENIED = (alarm.ERROR_CLASS_SERVICES, ERROR_CODE_SERVICE_REQUEST_DENIED)


def dcc(client, port, enable_disable, password=None):
    return client.request(lambda invoke_id: alarm.device_communication_control_request(
        invoke_id, enable_disable, password), port, timeout=2.0)


def reinitialize(client, port, state, password):
    """ReinitializeDevice (cl. 16.4.1): [0] Reinitialized State of Device, [1] Password."""
    return client.request(lambda invoke_id: codec.confirmed_request(
        invoke_id, codec.SERVICE_REINITIALIZE_DEVICE,
        codec.context_enumerated(0, state) + codec.context_character_string(1, password)), port, timeout=2.0)


def answers(client, port):
    """True if the controller still answers a ReadProperty (Analog Input 1 Present_Value)."""
    return client.read_property(port, wiretest.OBJECT_TYPE_ANALOG_INPUT, 1, wiretest.PROPERTY_PRESENT_VALUE).ok


def answers_who_is(client, port, attempts=3):
    """True if a Who-Is for this device brings back its I-Am (sent again if none comes)."""
    instance = setup.CONTROLLER_DEVICE_INSTANCE
    for _ in range(attempts):
        client.frames.clear()
        client.send(wiretest.bvlc(wiretest.npdu(wiretest.who_is(instance, instance))), port)
        if client.wait_for(lambda frame: wiretest.i_am_device_instance(frame.payload) == instance, 1.0):
            return True
    return False


def with_password(args, client):
    controller = wiretest.start(args.exe, ["--port", args.port, "--dcc-password", PASSWORD], "building-controller")
    try:
        record("Started with --dcc-password: the console says a password is required (and not what it is)",
               "require a password (--dcc-password)" in controller.output() and PASSWORD not in controller.output())

        # 1. When it fails.
        answer = dcc(client, args.port, alarm.DCC_DISABLE_INITIATION, "wrong")
        record("When it fails: DISABLE_INITIATION, wrong password -> SECURITY / PASSWORD_FAILURE",
               answer.error == SECURITY_PASSWORD_FAILURE, answer.describe())
        answer = dcc(client, args.port, alarm.DCC_DISABLE_INITIATION)
        record("When it fails: DISABLE_INITIATION, no password -> SECURITY / PASSWORD_FAILURE",
               answer.error == SECURITY_PASSWORD_FAILURE, answer.describe())
        answer = dcc(client, args.port, DCC_DISABLE, PASSWORD)
        record("When it fails: DISABLE (deprecated), right password -> SERVICES / SERVICE_REQUEST_DENIED",
               answer.error == SERVICES_SERVICE_REQUEST_DENIED, answer.describe())
        answer = reinitialize(client, args.port, REINITIALIZE_WARMSTART, "wrong")
        record("When it fails: ReinitializeDevice WARMSTART, wrong password -> SECURITY / PASSWORD_FAILURE",
               answer.error == SECURITY_PASSWORD_FAILURE, answer.describe())
        record("... and after the refusals the controller still answers a ReadProperty", answers(client, args.port))

        # 2. Disable initiation: still answering.
        answer = dcc(client, args.port, alarm.DCC_DISABLE_INITIATION, PASSWORD)
        record("DISABLE_INITIATION with the right password -> SimpleACK", answer.ok, answer.describe())
        record("... the console shows the request",
               "DeviceCommunicationControl: disable-initiation" in controller.output())
        record("... a ReadProperty is still answered", answers(client, args.port))
        record("... a Who-Is is still answered with an I-Am (cl. 16.1.2 exempts it)", answers_who_is(client, args.port))

        # 3. Enable.
        answer = dcc(client, args.port, alarm.DCC_ENABLE, PASSWORD)
        record("ENABLE with the right password -> SimpleACK", answer.ok, answer.describe())
        record("... the console shows the request", "DeviceCommunicationControl: enable" in controller.output())
        record("... and the controller answers a ReadProperty", answers(client, args.port))
    finally:
        controller.stop()
        if not all(wiretest.results.RESULTS):
            controller.keep_log()


def without_password(args, client):
    controller = setup.start_controller(args)
    try:
        answer = dcc(client, args.port, alarm.DCC_ENABLE)
        record("Started without --dcc-password: ENABLE with no password -> SimpleACK (none required)",
               answer.ok, answer.describe())
    finally:
        controller.stop()
        if not all(wiretest.results.RESULTS):
            controller.keep_log()


def main():
    args = setup.parser(__doc__).parse_args()
    client = wiretest.Client(retries=1)
    try:
        with_password(args, client)
        without_password(args, client)
    finally:
        client.close()
    return wiretest.summary()


if __name__ == "__main__":
    sys.exit(main())
