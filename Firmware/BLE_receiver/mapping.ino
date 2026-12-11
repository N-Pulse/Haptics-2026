// will be replaced with real min/max once you've tested actual sensors on hardware
const int FLEX_MIN = -60;
const int FLEX_MAX = 60;

// Pressure -> vibration group (values 0-4095). Tune these on the hardware.
const int VIB_LEVEL1_MIN = 10;    // below this: no vibration (sensor noise / no touch)   //without minivolts : 100, 1500, 3000
const int VIB_LEVEL2_MIN = 85;   // from here: medium
const int VIB_LEVEL3_MIN = 170;   // from here: fast

// 0 = off, 1 = slow, 2 = medium, 3 = fast
int mapToVibrationLevel(int rawValue) {
  if (rawValue < VIB_LEVEL1_MIN) return 0;
  if (rawValue < VIB_LEVEL2_MIN) return 1;
  if (rawValue < VIB_LEVEL3_MIN) return 2;
  return 3;
}

// Maps a flexion value to a servo angle (0-180 degrees)
int mapToServoAngle(int rawValue) {
  int angle = map(rawValue, FLEX_MIN, FLEX_MAX, 0, 180);
  return constrain(angle, 0, 180);
}
