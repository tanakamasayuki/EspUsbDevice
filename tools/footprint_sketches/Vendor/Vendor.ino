#include <EspUsbDevice.h>

EspUsbDevice device;
EspUsbDeviceVendor vendor(device);

void setup()
{
  device.begin();
}

void loop()
{
  if (vendor.available()) vendor.write(uint8_t(vendor.read()));
  delay(1);
}
