"""EP0 IN packets whose ACK the host leaves out, on purpose.

The host is a CH32X035 that puts every packet on the wire itself and can send
an IN with its "no response" bit: it takes the data and stays silent, so the
device sees a lost ACK. Rounds (each checks 0x63's count and a bulk round trip
afterwards):

- a: the last data packet gets no ACK, the host goes on to the status OUT.
  The device must count that packet as sent and arm the status stage;
  otherwise the next SETUP stays in the shared RX FIFO and bulk OUT stops.
- b: the status IN of a no-data request gets no ACK, the next SETUP follows at
  once. The device must not wait in edpt_disable for a NAK interrupt that does
  not come again (an interrupt watchdog reset).
- c: a middle data packet gets no ACK and is asked for again.
- d: the last data packet counts as not received and is asked for again;
  "repeat=1" (the same DATA PID and bytes again) shows the ACK really was not
  seen by the device.

The device must not restart during any of it.
"""
import re

ROUND = re.compile(rb"([A-Z]) (END passed=(\d+) of (\d+)|\d+/\d+ [^\r\n]*)\r\n")
ROUNDS = 20


def run(host, command, timeout=60):
    """Run one host command; returns (passed, total, round lines)."""
    host.write(command)
    lines = []
    while True:
        m = host.expect(ROUND, timeout=timeout)
        if m.group(3) is not None:
            return int(m.group(3)), int(m.group(4)), lines
        lines.append(m.group(0).decode(errors="replace").strip())


def boot(device):
    device.write("boot")
    m = device.expect(rb"BOOT count=(\d+) reason=(-?\d+) started=(\d)\r\n", timeout=10)
    return int(m.group(1)), int(m.group(2)), int(m.group(3))


def test_ep0_lost_ack(dut, peers):
    host, device = dut, peers["device"]
    count, _, started = boot(device)
    assert started == 1
    host.write("enum")
    host.expect(rb"ENUM OK 1209:0001 serial espusb-ep0-lost-ack in [0-9a-f]{2} out [0-9a-f]{2}\r\n", timeout=10)

    # The ACK is really kept back: the device sends the last packet again.
    passed, total, lines = run(host, "d 18 128 1")
    assert (passed, total) == (1, 1), lines
    assert "repeat=1" in lines[-1], lines

    for command in (
        f"a 18 18 {ROUNDS}",      # one short packet
        f"a 100 128 {ROUNDS}",    # 64 + 36: the device has less than was asked for
        f"a 128 128 {ROUNDS}",    # 64 + 64, exactly wLength
        f"a 64 255 {ROUNDS}",     # 64 + a zero-length packet
        f"b {ROUNDS}",
        f"c 128 128 0 {ROUNDS}",
        f"c 200 255 1 {ROUNDS}",
        f"d 18 128 {ROUNDS}",
        f"d 128 128 {ROUNDS}",
        "o 100 5",
    ):
        passed, total, lines = run(host, command)
        assert passed == total, f"{command}: {lines[-1] if lines else 'no round'}"
        assert boot(device)[0] == count, f"the device restarted during {command}"

    device.write("counts")
    m = device.expect(rb"COUNTS in=\d+ out=\d+ empty=\d+ reads=\d+ bad=(\d+)\r\n", timeout=5)
    assert int(m.group(1)) == 0
