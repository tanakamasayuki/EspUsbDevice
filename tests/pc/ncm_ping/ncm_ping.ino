#include <Arduino.h>
#include <EspUsbDevice.h>
// CDC-NCM on the P4X HS controller with the Linux kernel's cdc_ncm as Host.
// The device serves DHCP on 192.168.77.0/24; the PC's NetworkManager takes an
// address and the test pings the device. Linux places each OUT datagram so
// that its payload, after the 14-byte Ethernet header, is aligned.
EspUsbDevice device;
EspUsbDeviceNet net(device);
void setup() {
  Serial.begin(115200); Serial.setTimeout(100);
}
void loop() {
  if (!Serial.available()) { delay(1); return; }
  String command = Serial.readStringUntil('\n'); command.trim();
  if (command == "start") {
    EspUsbNetConfig config; config.name = "EspUsbDevice NCM ping";
    bool ok = net.configure(config) == ESP_OK;
    ok &= net.ipConfig(IPAddress(192, 168, 77, 1), IPAddress(192, 168, 77, 1), IPAddress(255, 255, 255, 0)) == ESP_OK;
    ok &= net.dhcpServer(true) == ESP_OK;
    EspUsbDeviceConfig identity; identity.vid = 0x1209; identity.pid = 0x0001;
    identity.product = "EspUsbDevice NCM ping"; identity.serialNumber = "espusb-ncm-ping";
    ok &= device.begin(identity);
    ok &= net.beginNetwork();
    Serial.printf("STARTED %u\r\n", unsigned(ok));
  } else if (command == "stats") {
    const EspUsbNetStats s = net.stats();
    Serial.printf("STATS tx=%u rx=%u invalid=%u\r\n", unsigned(s.txFrames), unsigned(s.rxFrames), unsigned(s.invalidNtbs));
  } else if (command == "stop") {
    net.endNetwork();
    Serial.println(device.end() == ESP_OK ? "STOPPED" : "STOP_FAILED");
  }
}
