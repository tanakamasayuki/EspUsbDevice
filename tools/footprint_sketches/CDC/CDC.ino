#include <EspUsbDevice.h>

EspUsbDevice device;
EspUsbDeviceCdcSerial serial(device);

void setup()
{
  device.begin();
}

void loop()
{
  if (serial.available()) serial.write(uint8_t(serial.read()));
  delay(1);
}
