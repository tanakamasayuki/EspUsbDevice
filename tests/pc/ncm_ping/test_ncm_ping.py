"""CDC-NCM with the Linux kernel's cdc_ncm driver as Host.

The device serves DHCP; NetworkManager on the PC brings the interface up and
takes an address, then the PC pings the device with small and full-size
packets. Linux aligns the payload of each OUT datagram (after the 14-byte
Ethernet header), so its datagrams start 2 bytes past a 4-byte boundary; a
device that only accepted 4-byte-aligned datagram starts dropped every frame
and the link never got an address (issue #5). No root is needed: ping uses
ICMP sockets and NetworkManager configures the interface.
"""
import pathlib
import re
import subprocess
import time

SERIAL = "espusb-ncm-ping"
DEVICE_IP = "192.168.77.1"
PREFIX = "192.168.77."


def find_interface(timeout=15.0):
    """The network interface whose USB device carries our serial number."""
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        for net in pathlib.Path("/sys/class/net").iterdir():
            device = net / "device"
            if not device.exists():
                continue
            serial = device.resolve().parent / "serial"
            try:
                if serial.read_text().strip() == SERIAL:
                    return net.name
            except OSError:
                pass
        time.sleep(0.1)
    return None


def address(interface):
    out = subprocess.run(["ip", "-4", "-o", "addr", "show", "dev", interface],
                         capture_output=True, text=True).stdout
    m = re.search(r"inet (\d+\.\d+\.\d+\.\d+)/", out)
    return m.group(1) if m else None


def wait_address(timeout=40.0):
    """(interface, address); udev renames usb0 just after it appears, so the
    name is looked up again each time."""
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        interface = find_interface(timeout=1.0)
        ip = address(interface) if interface else None
        if ip and ip.startswith(PREFIX):
            return interface, ip
        time.sleep(0.2)
    return None, None


def stats(dut):
    dut.write("stats")
    m = dut.expect(rb"STATS tx=(\d+) rx=(\d+) invalid=(\d+)\r\n", timeout=5)
    return tuple(map(int, m.groups()))


def ping(interface, size, count):
    proc = subprocess.run(
        ["ping", "-n", "-q", "-I", interface, "-c", str(count), "-i", "0.2", "-W", "1",
         "-s", str(size), DEVICE_IP],
        capture_output=True, text=True)
    m = re.search(r"(\d+) packets transmitted, (\d+) received", proc.stdout)
    return (int(m.group(1)), int(m.group(2))) if m else (count, 0), proc.stdout + proc.stderr


def test_ncm_ping(dut):
    dut.write("start")
    dut.expect_exact("STARTED 1\r\n", timeout=10)
    try:
        assert find_interface(), "cdc_ncm did not create a network interface"
        interface, ip = wait_address()
        assert ip, f"{find_interface(1.0)} got no DHCP address from the device; device stats {stats(dut)}"
        for size, count in ((56, 20), (1472, 10)):
            (sent, received), log = ping(interface, size, count)
            assert received == sent, f"ping -s {size}: {log}"
        tx, rx, invalid = stats(dut)
        assert rx > 0 and tx > 0
        assert invalid == 0, f"device rejected {invalid} NTBs from Linux"
    finally:
        dut.write("stop")
