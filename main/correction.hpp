#pragma once
struct Correction {
  float gain = 1, offset = 0, ppm = 0;
  bool hasVoltage = false, hasClock = false;
  float display(float factory) const { return (factory - offset) * gain; }
  float factory(float displayed) const { return displayed / gain + offset; }
};
Correction device_correction(const char *serial, int probe);
bool valid_profiles(const char *text);
void profiles_changed();
