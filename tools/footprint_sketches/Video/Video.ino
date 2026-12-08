#include <EspUsbDevice.h>

EspUsbDevice device;
EspUsbDeviceVideo camera(device);

void setup()
{
  device.begin();
}

void loop()
{
  delay(1);
}
