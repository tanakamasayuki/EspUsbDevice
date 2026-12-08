#include <EspUsbDevice.h>

EspUsbDevice device;
EspUsbAudioFunction audio(device);
EspUsbAudioPlaybackStream &playback = audio.addPlaybackStream();

void setup()
{
  device.begin();
}

void loop()
{
  delay(1);
}
