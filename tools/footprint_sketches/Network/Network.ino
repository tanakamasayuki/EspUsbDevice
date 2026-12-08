#include <EspUsbDevice.h>

EspUsbDevice device;
EspUsbDeviceNet net(device);

void setup()
{
  device.begin();
  net.beginNetwork();
}

void loop()
{
  delay(1);
}
