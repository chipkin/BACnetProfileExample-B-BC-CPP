#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
# Public-domain example code (CC0) - see ../LICENSE.
"""B-BC Wire Test - File 1 "Ivory": its data, File_Size and Modification_Date.

    python3 tests/file_test.py [--exe build/BACnetExampleBBC] [--port 47838]

File 1 is the stream-access file that carries this controller's backup and restore
(DM-BR-B). Its size changes when it is written, so File_Size must be writable
(135-2024 cl. 12.13.6), and Modification_Date is the last time its data or File_Size
changed (cl. 12.13.7), on the device clock. Python 3 standard library only.

  0. Control: before any write, Modification_Date is the controller's start-up time.
  1. TimeSynchronization 2030-06-15 10:00, then AtomicWriteFile 10 octets at 0 -> ACK at 0;
     File_Size 10; Modification_Date 2030-06-15, about 10:00; AtomicReadFile returns them.
  2. TimeSynchronization 2030-06-16 11:00, then WriteProperty File_Size 4 -> SimpleACK;
     File_Size 4; the data is cut to the first 4 octets; Modification_Date 2030-06-16,
     about 11:00.
  3. WriteProperty File_Size 8 -> SimpleACK; the file is extended with 4 zero octets.
  4. WriteProperty File_Size 0 -> SimpleACK; File_Size 0, and File 1 is still there.
  5. WriteProperty File_Size 4097 (more than the device holds) -> Error
     PROPERTY / VALUE_OUT_OF_RANGE; File_Size still 0.
"""
import datetime
import sys
import time

import bc_setup as setup
from bc_setup import codec, wiretest
from wiretest import Workstation, record
from wiretest import alarm as alarm_codec

OBJECT_TYPE_FILE = 10
IVORY = (OBJECT_TYPE_FILE, 1)              # File 1
PROPERTY_FILE_SIZE = 42
PROPERTY_MODIFICATION_DATE = 71
SERVICE_ATOMIC_READ_FILE = 6
SERVICE_ATOMIC_WRITE_FILE = 7
TAG_SIGNED, TAG_OCTET_STRING = 3, 6
FILE_MAX_SIZE = 4096                        # FILE_MAX_SIZE in main.cpp
SETTLE = 1.0                                # seconds for the controller to apply a time sync
TIME_TOLERANCE_SECONDS = 30


def application_signed(value):
    body = value.to_bytes(4, "big", signed=True)
    while len(body) > 1 and ((body[0] == 0 and body[1] < 0x80) or (body[0] == 0xFF and body[1] >= 0x80)):
        body = body[1:]
    return bytes([(TAG_SIGNED << 4) | len(body)]) + body


def application_octet_string(data):
    if len(data) < 5:
        return bytes([(TAG_OCTET_STRING << 4) | len(data)]) + data
    return bytes([(TAG_OCTET_STRING << 4) | 5, len(data)]) + data   # one length octet: under 254


def atomic_write_file_request(invoke_id, start, data):
    """AtomicWriteFile, stream access (cl. 14.2.1)."""
    parameters = (codec.application_object_id(*IVORY) + codec.opening(0) + application_signed(start) +
                  application_octet_string(data) + codec.closing(0))
    return codec.confirmed_request(invoke_id, SERVICE_ATOMIC_WRITE_FILE, parameters)


def atomic_read_file_request(invoke_id, start, count):
    """AtomicReadFile, stream access (cl. 14.1.1)."""
    parameters = (codec.application_object_id(*IVORY) + codec.opening(0) + application_signed(start) +
                  codec.application_unsigned(count) + codec.closing(0))
    return codec.confirmed_request(invoke_id, SERVICE_ATOMIC_READ_FILE, parameters)


def write_file(workstation, args, start, data):
    """The start position the ACK names, or None."""
    answer = workstation.request(lambda invoke_id: atomic_write_file_request(invoke_id, start, data), args.port)
    if not answer.ok:
        print(f"      AtomicWriteFile: {answer.describe()}")
        return None
    # The ACK's only parameter: fileStartPosition, context tag [0] (stream access), an INTEGER.
    number, is_context, kind, body, _ = codec.read_tag(answer.frame.payload, 3)
    if (number, is_context, kind) != (0, True, "value"):
        return None
    return int.from_bytes(body, "big", signed=True)


def read_file(workstation, args):
    """(endOfFile, data) of the whole file, or None."""
    answer = workstation.request(lambda invoke_id: atomic_read_file_request(invoke_id, 0, FILE_MAX_SIZE), args.port)
    if not answer.ok:
        print(f"      AtomicReadFile: {answer.describe()}")
        return None
    values = codec.decoded_values(answer.frame.payload[3:])   # endOfFile, [0] { start, data }
    return (values[0], values[2]) if len(values) == 3 else None


def file_size(workstation, args):
    return workstation.read_property(args.port, *IVORY, PROPERTY_FILE_SIZE).value


def write_file_size(workstation, args, size):
    return workstation.write_property(args.port, *IVORY, PROPERTY_FILE_SIZE, codec.application_unsigned(size))


def modification_date(workstation, args):
    """File 1's Modification_Date as a datetime.datetime, or None."""
    octets = workstation.read_property(args.port, *IVORY, PROPERTY_MODIFICATION_DATE).value_octets
    values = codec.decoded_values(octets) if octets else []
    if len(values) != 2 or len(values[0]) != 4 or len(values[1]) != 4:
        return None
    date, clock = values
    return datetime.datetime(1900 + date[0], date[1], date[2], clock[0], clock[1], clock[2])


def synchronize(workstation, args, moment):
    workstation.send_unconfirmed(alarm_codec.time_synchronization(
        moment.year, moment.month, moment.day, moment.isoweekday(), moment.hour, moment.minute, moment.second),
        args.port)
    time.sleep(SETTLE)


def near(read, moment):
    return read is not None and abs((read - moment).total_seconds()) <= TIME_TOLERANCE_SECONDS


def run(workstation, args):
    # 0. Control: Modification_Date starts at the object's creation, the controller's start.
    modified = modification_date(workstation, args)
    record("Before any write, Modification_Date reads the controller's start-up (about now)",
           near(modified, datetime.datetime.now()), f"read {modified}")

    # 1. AtomicWriteFile changes the data, File_Size and Modification_Date.
    first_write = datetime.datetime(2030, 6, 15, 10, 0, 0)
    synchronize(workstation, args, first_write)
    data = b"0123456789"
    start = write_file(workstation, args, 0, data)
    record("AtomicWriteFile 10 octets at 0 -> ACK at position 0", start == 0, f"ACK start {start!r}")
    size = file_size(workstation, args)
    record("File_Size reads 10 after the write", size == len(data), f"read {size!r}")
    modified = modification_date(workstation, args)
    record("Modification_Date reads the time of the write (2030-06-15, about 10:00, device clock)",
           near(modified, first_write), f"read {modified}")
    contents = read_file(workstation, args)
    record("AtomicReadFile returns the 10 octets, end of file", contents == (True, data), f"read {contents!r}")

    # 2. A smaller File_Size truncates the file, and is a modification too.
    truncate = datetime.datetime(2030, 6, 16, 11, 0, 0)
    synchronize(workstation, args, truncate)
    answer = write_file_size(workstation, args, 4)
    record("WriteProperty File_Size 4 -> SimpleACK", answer.ok, answer.describe())
    size = file_size(workstation, args)
    record("File_Size reads 4", size == 4, f"read {size!r}")
    contents = read_file(workstation, args)
    record("AtomicReadFile returns the first 4 octets only", contents == (True, data[:4]), f"read {contents!r}")
    modified = modification_date(workstation, args)
    record("Modification_Date moves to the File_Size write (2030-06-16, about 11:00)",
           near(modified, truncate), f"read {modified}")

    # 3. A larger File_Size extends the file with zero octets.
    answer = write_file_size(workstation, args, 8)
    record("WriteProperty File_Size 8 -> SimpleACK", answer.ok, answer.describe())
    contents = read_file(workstation, args)
    record("AtomicReadFile returns the 4 octets and 4 zero octets", contents == (True, data[:4] + bytes(4)),
           f"read {contents!r}")

    # 4. File_Size 0 empties the file; the File object stays.
    answer = write_file_size(workstation, args, 0)
    record("WriteProperty File_Size 0 -> SimpleACK", answer.ok, answer.describe())
    size = file_size(workstation, args)
    record("File_Size reads 0", size == 0, f"read {size!r}")
    name = workstation.read_property(args.port, *IVORY, wiretest.PROPERTY_OBJECT_NAME).value
    record("File 1 is still there (Object_Name \"Ivory\")", name == "Ivory", f"read {name!r}")

    # 5. More than the device holds is refused, and changes nothing.
    answer = write_file_size(workstation, args, FILE_MAX_SIZE + 1)
    record(f"WriteProperty File_Size {FILE_MAX_SIZE + 1} -> Error PROPERTY / VALUE_OUT_OF_RANGE",
           answer.error == (codec.ERROR_CLASS_PROPERTY, codec.ERROR_CODE_VALUE_OUT_OF_RANGE), answer.describe())
    size = file_size(workstation, args)
    record("File_Size still reads 0", size == 0, f"read {size!r}")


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
