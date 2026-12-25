#include <Arduino.h>
#include <EspUsbDevice.h>
#include <atomic>
// Device side of the EP0 lost-ACK reproduction. A host that can withhold the
// ACK of a chosen EP0 IN packet (CH32X035) drives the requests below; the
// debug Serial reports boots, reset reason and how many requests completed.
EspUsbDevice device;
EspUsbDeviceVendor vendor(device);
static uint8_t controlIn[512], controlOut[512];
std::atomic<uint32_t> inputs{0}, outputs{0}, empty{0}, bad{0}, reads{0};
__NOINIT_ATTR uint32_t bootMagic, bootCount;
static uint8_t echo[512];

void setup() {
  if (bootMagic != 0x0e9acc00) { bootMagic = 0x0e9acc00; bootCount = 0; }
  ++bootCount;
  Serial.begin(115200); Serial.setTimeout(100);
  for (unsigned i = 0; i < sizeof(controlIn); ++i) controlIn[i] = uint8_t(i * 37 + 13);
  vendor.onControlRequest([](const EspUsbDeviceVendorControlRequest &r) {
    const uint8_t stage = r.stage;
    if (r.bRequest == 0x60 && r.bmRequestType == 0xc0 && r.wValue <= sizeof(controlIn)) {
      if (stage == ESP_USB_DEVICE_CONTROL_STAGE_SETUP) return vendor.sendControlResponse(r, controlIn, r.wValue);
      if (stage == ESP_USB_DEVICE_CONTROL_STAGE_ACK) ++inputs;
      return true;
    }
    if (r.bRequest == 0x61 && r.bmRequestType == 0x40 && r.wLength && r.wLength <= sizeof(controlOut)) {
      if (stage == ESP_USB_DEVICE_CONTROL_STAGE_SETUP) return vendor.sendControlResponse(r, controlOut, r.wLength);
      if (stage == ESP_USB_DEVICE_CONTROL_STAGE_DATA)
        for (unsigned i = 0; i < r.wLength; ++i) if (controlOut[i] != uint8_t(i * 37 + 13)) { ++bad; break; }
      if (stage == ESP_USB_DEVICE_CONTROL_STAGE_ACK) ++outputs;
      return true;
    }
    if (r.bRequest == 0x62 && !r.wLength && r.bmRequestType == 0x40) {
      if (stage == ESP_USB_DEVICE_CONTROL_STAGE_SETUP) return vendor.sendControlResponse(r);
      if (stage == ESP_USB_DEVICE_CONTROL_STAGE_ACK) ++empty;
      return true;
    }
    if (r.bRequest == 0x63 && r.bmRequestType == 0xc0 && r.wLength >= 4) {
      static uint8_t count[4];
      if (stage == ESP_USB_DEVICE_CONTROL_STAGE_SETUP) {
        const uint32_t n = inputs + outputs + empty + reads; // requests finished before this one
        memcpy(count, &n, 4);
        return vendor.sendControlResponse(r, count, 4);
      }
      if (stage == ESP_USB_DEVICE_CONTROL_STAGE_ACK) ++reads;
      return true;
    }
    return false;
  });
  EspUsbDeviceConfig identity; identity.vid = 0x1209; identity.pid = 0x0001;
  identity.product = "EspUsbDevice EP0 lost ACK"; identity.serialNumber = "espusb-ep0-lost-ack";
  const bool ok = device.begin(identity);
  Serial.printf("BOOT count=%u reason=%d started=%u\r\n", unsigned(bootCount), int(esp_reset_reason()), unsigned(ok));
}

void loop() {
  // Bulk loopback: whatever arrives on OUT goes back on IN.
  const int n = vendor.available();
  if (n > 0) {
    const size_t got = vendor.read(echo, std::min(size_t(n), sizeof(echo)));
    vendor.write(echo, got);
    vendor.flush();
  }
  if (Serial.available()) {
    String command = Serial.readStringUntil('\n'); command.trim();
    if (command == "boot") Serial.printf("BOOT count=%u reason=%d started=%u\r\n", unsigned(bootCount), int(esp_reset_reason()), unsigned(device.started()));
    else if (command == "counts") Serial.printf("COUNTS in=%u out=%u empty=%u reads=%u bad=%u\r\n", unsigned(inputs.load()), unsigned(outputs.load()), unsigned(empty.load()), unsigned(reads.load()), unsigned(bad.load()));
  }
  delay(1);
}
