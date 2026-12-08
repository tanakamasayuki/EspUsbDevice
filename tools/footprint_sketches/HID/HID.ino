#include <EspUsbDevice.h>

EspUsbDevice device;
EspUsbDeviceHidKeyboard keyboard(device);

void setup()
{
  device.begin();
}

void loop()
{
  if (device.ready()) keyboard.write('a');
  delay(1);
}
