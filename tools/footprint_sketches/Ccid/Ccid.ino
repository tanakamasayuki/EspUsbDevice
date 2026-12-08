#include <EspUsbDevice.h>

EspUsbDevice device;
EspUsbDeviceCcid reader(device);

void setup()
{
  device.begin();
}

void loop()
{
  delay(1);
}
