#include <EspUsbDevice.h>

EspUsbDevice device;
EspUsbDeviceDfu dfu(device, EspUsbDeviceDfuMode::Download, "Firmware");

void setup()
{
  device.begin();
}

void loop()
{
  delay(1);
}
