#include <EspUsbDevice.h>

EspUsbDevice device;
EspUsbDeviceMsc msc(device);
uint8_t storage[16 * 512];
EspUsbDeviceMscRamDisk disk(storage, 16, 512);

void setup()
{
  disk.attach(msc);
  device.begin();
}

void loop()
{
  delay(1);
}
