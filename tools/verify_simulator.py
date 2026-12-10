"""Exercise the firmware's RAM fixture. Refuses real CP2112 and bridge devices."""

import hid


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def send(device, *report):
    payload = bytes(report).ljust(64, b"\0")
    require(device.write(payload) == 64, f"USB output was incomplete: {report!r}")


def receive(device, report_id):
    reply = bytes(device.read(64, 2000))
    require(reply and reply[0] == report_id, f"Expected {report_id:02X}, got {reply.hex()}")
    return reply


def status(device, expected_state, expected_detail, expected_bytes):
    send(device, 0x15, 1)
    report = receive(device, 0x16)
    require(
        report[:7] == bytes((0x16, expected_state, expected_detail, 0, 0))
        + expected_bytes.to_bytes(2, "big"),
        f"Unexpected status: {report.hex()}",
    )


def data(device, expected):
    report = receive(device, 0x13)
    require(report[1:3] == bytes((2, len(expected))), f"Unexpected read status: {report.hex()}")
    require(report[3:3 + len(expected)] == expected, f"Wrong data: {report.hex()}")


def run():
    matches = [
        item for item in hid.enumerate()
        if item["serial_number"] == "NN-CP2112-SIM"
        and item["product_string"] == "nice!nano CP2112 Simulator"
        and item["usage_page"] == 0xFF00
    ]
    require(len(matches) == 1, f"Expected one simulator, found {len(matches)}")
    device = hid.device()
    device.open_path(matches[0]["path"])
    try:
        require(bytes(device.get_feature_report(5, 63))[:3] == b"\x05\x0c\x01", "Version failed")
        settings = bytes(device.get_feature_report(6, 63))
        require(settings[:7] == b"\x06\x00\x01\x86\xa0\x02\x00", "Default configuration failed")
        require(len(settings) >= 14, "Configuration is truncated")
        print("PASS: Windows enumeration, version and configuration")

        send(device, 0x14, 0xA0, 4, 0x10, 0xB5, 0x62, 0x39)
        status(device, 2, 5, 0)
        send(device, 0x11, 0xA0, 0, 3, 1, 0x10)
        status(device, 2, 5, 3)
        send(device, 0x12, 0, 3)
        data(device, b"\xb5\x62\x39")
        print("PASS: Write and read-back with repeated start")

        send(device, 0x14, 0xA0, 1, 0x11)
        status(device, 2, 5, 0)
        send(device, 0x10, 0xA0, 0, 2)
        status(device, 2, 5, 2)
        send(device, 0x12, 0, 2)
        data(device, b"\x62\x39")
        print("PASS: Direct read")

        send(device, 0x11, 0xA2, 0, 2, 1, 0x10)
        status(device, 3, 0, 0)
        send(device, 0x14, 0xA0, 62)
        status(device, 3, 4, 0)
        send(device, 0x11, 0xA0, 2, 1, 1, 0x10)
        status(device, 3, 4, 0)
        print("PASS: NACK, invalid write length and invalid read length")

        updated = bytearray(settings[:14])
        updated[6] = 1
        require(device.send_feature_report(updated.ljust(63, b"\0")) > 0, "Auto-read configuration failed")
        require(device.get_feature_report(6, 63)[6] == 1, "Auto-read configuration not retained")
        send(device, 0x11, 0xA0, 0, 3, 1, 0x10)
        data(device, b"\xb5\x62\x39")
        status(device, 2, 5, 3)
        send(device, 0x10, 0xA0, 2, 0)
        remaining = 512
        while remaining:
            reply = receive(device, 0x13)
            chunk = min(remaining, 61)
            require(reply[1:3] == bytes((2 if chunk == remaining else 1, chunk)), "Wrong chunk")
            remaining -= chunk
        status(device, 2, 5, 512)
        updated[6] = 0
        require(device.send_feature_report(updated.ljust(63, b"\0")) > 0, "Restore failed")
        print("PASS: Automatic delivery and 512-byte chunking")
    finally:
        device.close()


if __name__ == "__main__":
    run()
