#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
# Public-domain example code (CC0) - see ../LICENSE.
"""B-BC Wire Test - a workstation sets the controller's clock, and the Schedule follows it.

    python3 tests/time_sync_test.py [--exe build/BACnetExampleBBC] [--port 47838]

135-2024 L.4.1 asks a B-BC to synchronise its clock on request (DM-TS-B, DM-UTC-B). The
controller's Schedule 1 "Saffron" writes Analog Output 1 "Chartreuse" at priority 8:
75.0 from Monday 08:00, Schedule_Default 20.0 otherwise, and 5.0 all day on every date in
Calendar 1 "Cream" (Date_List: December 25, any year). The workstation moves the
controller's clock with TimeSynchronization (cl. 16.7) and UTCTimeSynchronization
(cl. 16.8) and reads what follows. Python 3 standard library only.

  1. Control: before any sync, Local_Date is today's date on this host.
  2. TimeSynchronization two minutes ahead of the host clock (inside Trend Log 1 "Lilac"'s
     ten-minute Start_Time / Stop_Time window) -> Lilac logs a time-change record of about
     +120 s (cl. 12.25.14), and stamps the records after it with the synchronised time.
  3. TimeSynchronization 2026-12-25 10:00 -> Local_Date 2026-12-25, Local_Time about 10:00;
     Cream TRUE; Saffron 5.0; Chartreuse 5.0 with Priority_Array[8] = 5.0.
  4. TimeSynchronization Monday 2026-10-19 09:00 -> Cream FALSE; Saffron and Chartreuse 75.0.
  5. UTCTimeSynchronization Monday 2026-10-19 07:00 (UTC_Offset 0) -> Local_Time about
     07:00; before the 08:00 transition: 20.0.
"""
import datetime
import struct
import sys
import time

import bc_setup as setup
from bc_setup import codec, wiretest
from wiretest import PROPERTY_PRESENT_VALUE, PROPERTY_PRIORITY_ARRAY, Workstation, record, services
from wiretest import alarm as alarm_codec

DEVICE = (wiretest.OBJECT_TYPE_DEVICE, setup.CONTROLLER_DEVICE_INSTANCE)
CHARTREUSE = (wiretest.OBJECT_TYPE_ANALOG_OUTPUT, 1)   # Analog Output 1, Saffron's local target
SAFFRON = (17, 1)                                      # Schedule 1
CREAM = (6, 1)                                         # Calendar 1, Date_List = December 25
PROPERTY_LOCAL_TIME = 57
SERVICE_UTC_TIME_SYNCHRONIZATION = 9
SCHEDULE_WRITE_PRIORITY = setup.SCHEDULE_WRITE_PRIORITY
SCHEDULE_DEFAULT_VALUE = setup.SCHEDULE_DEFAULT_VALUE
SCHEDULE_WEEKLY_VALUE = 75.0        # SCHEDULE_DEMO_VALUE, Monday 08:00 onwards
SCHEDULE_EXCEPTION_VALUE = 5.0      # SCHEDULE_EXCEPTION_VALUE, every date in Cream's Date_List
SETTLE = 1.5                        # seconds for the controller to apply the sync and tick the schedule
TIME_TOLERANCE_SECONDS = 30
LILAC = (20, 1)                     # Trend Log 1, logs Analog Input 1 once a second
PROPERTY_LOG_BUFFER = 131
PROPERTY_RECORD_COUNT = 141
LOG_DATUM_TIME_CHANGE = 9           # BACnetLogRecord log-datum [9] time-change, a REAL in seconds
TREND_SYNC_STEP_SECONDS = 120       # well inside Lilac's ten-minute Start_Time / Stop_Time window


def utc_time_synchronization(moment):
    """A UTCTimeSynchronization-Request APDU: the same Date / Time pair as TimeSynchronization."""
    apdu = alarm_codec.time_synchronization(moment.year, moment.month, moment.day, moment.isoweekday(),
                                            moment.hour, moment.minute, moment.second)
    return apdu[:1] + bytes([SERVICE_UTC_TIME_SYNCHRONIZATION]) + apdu[2:]


def synchronize(workstation, args, moment, utc=False):
    if utc:
        workstation.send_unconfirmed(utc_time_synchronization(moment), args.port)
    else:
        workstation.send_unconfirmed(alarm_codec.time_synchronization(
            moment.year, moment.month, moment.day, moment.isoweekday(), moment.hour, moment.minute,
            moment.second), args.port)
    time.sleep(SETTLE)


def read(workstation, args, object_reference, property_identifier, array_index=None):
    answer = workstation.read_property(args.port, *object_reference, property_identifier, array_index)
    if not answer.ok:
        print(f"      read {object_reference} property {property_identifier}: {answer.describe()}")
    return answer.value


def local_date(workstation, args):
    """Device Local_Date as a datetime.date, or None."""
    octets = workstation.read_property(args.port, *DEVICE, alarm_codec.PROPERTY_LOCAL_DATE).value_octets
    if octets is None or len(octets) != 5:
        return None
    return datetime.date(1900 + octets[1], octets[2], octets[3])


def local_time_seconds(workstation, args):
    """Device Local_Time as seconds after midnight, or None."""
    octets = workstation.read_property(args.port, *DEVICE, PROPERTY_LOCAL_TIME).value_octets
    if octets is None or len(octets) != 5:
        return None
    return octets[1] * 3600 + octets[2] * 60 + octets[3]


def near(seconds, moment):
    return seconds is not None and abs(seconds - (moment.hour * 3600 + moment.minute * 60 + moment.second)) <= TIME_TOLERANCE_SECONDS


def trend_log_records(workstation, args, count=10):
    """Lilac's last `count` Log_Buffer records (ReadRange by position), each as
    (timestamp as a datetime, log-datum context tag, log-datum octets)."""
    total = read(workstation, args, LILAC, PROPERTY_RECORD_COUNT)
    if not total:
        return []
    answer = workstation.request(lambda invoke_id: services.read_range_request(
        invoke_id, *LILAC, PROPERTY_LOG_BUFFER, total, -min(count, total)), args.port)
    ack = services.parse_read_range_ack(answer)
    if ack is None:
        print(f"      ReadRange Lilac Log_Buffer: {answer.describe()}")
        return []
    # BACnetLogRecord (cl. 21): [0] timestamp (Date, Time), [1] log-datum, [2] status-flags (optional).
    data, position, records = ack["item_data"], 0, []
    while position < len(data):
        position = codec.read_tag(data, position)[4]                       # [0] open
        _, _, _, date, position = codec.read_tag(data, position)           # Date
        _, _, _, clock, position = codec.read_tag(data, position)          # Time
        position = codec.read_tag(data, position)[4]                       # [0] close
        position = codec.read_tag(data, position)[4]                       # [1] open
        datum_tag, _, _, datum, position = codec.read_tag(data, position)  # the datum's CHOICE
        position = codec.read_tag(data, position)[4]                       # [1] close
        if position < len(data):
            number, is_context, kind, _, after = codec.read_tag(data, position)
            if is_context and number == 2 and kind == "value":             # [2] status-flags
                position = after
        records.append((datetime.datetime(1900 + date[0], date[1], date[2], clock[0], clock[1], clock[2]),
                        datum_tag, datum))
    return records


def trend_log_follows(workstation, args):
    """Step 2: a sync inside Lilac's window, and what Lilac logs about it."""
    target = (datetime.datetime.now() + datetime.timedelta(seconds=TREND_SYNC_STEP_SECONDS)).replace(microsecond=0)
    synchronize(workstation, args, target)
    time.sleep(2.0)    # two more polled records, one a second
    records = trend_log_records(workstation, args)
    changes = [struct.unpack(">f", datum)[0] for _, tag, datum in records if tag == LOG_DATUM_TIME_CHANGE]
    record(f"TimeSynchronization {TREND_SYNC_STEP_SECONDS} s ahead: Lilac logs a time-change record of about "
           f"+{TREND_SYNC_STEP_SECONDS} s (cl. 12.25.14)",
           bool(changes) and abs(changes[-1] - TREND_SYNC_STEP_SECONDS) <= 5, f"time-change records {changes}")
    # Lilac stamps its records in the Device's local time with UTC_Offset 0 (this example
    # serves none), i.e. UTC; the sync named the host's local time.
    expected = target.astimezone(datetime.timezone.utc).replace(tzinfo=None)
    latest = records[-1][0] if records else None
    record("...and stamps the records after it with the synchronised time",
           latest is not None and abs((latest - expected).total_seconds()) <= 10,
           f"latest record {latest}, synchronised time about {expected} UTC")


def schedule_state(workstation, args):
    return (read(workstation, args, CREAM, PROPERTY_PRESENT_VALUE),
            read(workstation, args, SAFFRON, PROPERTY_PRESENT_VALUE),
            read(workstation, args, CHARTREUSE, PROPERTY_PRESENT_VALUE),
            read(workstation, args, CHARTREUSE, PROPERTY_PRIORITY_ARRAY, SCHEDULE_WRITE_PRIORITY))


def run(workstation, args):
    before = local_date(workstation, args)
    today = datetime.date.today()
    record("Control: before any sync, Local_Date is this host's date",
           before in (today, today - datetime.timedelta(days=1), today + datetime.timedelta(days=1)),
           f"read {before}, host {today}")

    trend_log_follows(workstation, args)

    christmas = datetime.datetime(2026, 12, 25, 10, 0, 0)
    synchronize(workstation, args, christmas)
    synced = local_date(workstation, args)
    record("TimeSynchronization 2026-12-25 10:00: Local_Date reads 2026-12-25", synced == christmas.date(),
           f"read {synced}")
    seconds = local_time_seconds(workstation, args)
    record("TimeSynchronization 2026-12-25 10:00: Local_Time reads about 10:00", near(seconds, christmas),
           f"read {seconds} s after midnight")
    state = schedule_state(workstation, args)
    record("On a Calendar date: Cream TRUE, Saffron 5.0, Chartreuse 5.0 with Priority_Array[8] 5.0",
           state == (True, SCHEDULE_EXCEPTION_VALUE, SCHEDULE_EXCEPTION_VALUE, SCHEDULE_EXCEPTION_VALUE),
           f"read (Cream, Saffron, Chartreuse, Priority_Array[8]) {state}")

    monday_nine = datetime.datetime(2026, 10, 19, 9, 0, 0)
    synchronize(workstation, args, monday_nine)
    state = schedule_state(workstation, args)
    record("Monday 2026-10-19 09:00: Cream FALSE, Saffron and Chartreuse 75.0 (the 08:00 transition)",
           state == (False, SCHEDULE_WEEKLY_VALUE, SCHEDULE_WEEKLY_VALUE, SCHEDULE_WEEKLY_VALUE),
           f"read {state}")

    monday_seven = datetime.datetime(2026, 10, 19, 7, 0, 0)
    synchronize(workstation, args, monday_seven, utc=True)
    seconds = local_time_seconds(workstation, args)
    record("UTCTimeSynchronization 2026-10-19 07:00 (UTC_Offset 0): Local_Time reads about 07:00",
           near(seconds, monday_seven), f"read {seconds} s after midnight")
    state = schedule_state(workstation, args)
    record("Monday 2026-10-19 07:00: before the transition, Schedule_Default 20.0",
           state == (False, SCHEDULE_DEFAULT_VALUE, SCHEDULE_DEFAULT_VALUE, SCHEDULE_DEFAULT_VALUE),
           f"read {state}")


def main():
    args = setup.parser(__doc__).parse_args()
    controller = setup.start_controller(args)
    workstation = Workstation()
    try:
        run(workstation, args)
    finally:
        workstation.close()
        controller.stop()
        if not all(wiretest.results.RESULTS):
            controller.keep_log()
    return wiretest.summary()


if __name__ == "__main__":
    sys.exit(main())
