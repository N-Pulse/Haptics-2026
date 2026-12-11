int noise_floor = 0;   //modify when calibrated with real sensors
int max_pressure = 255;  //to modify
int min_flexion = -60; //to modify
int max_flexion = 60; //to modify 

int pressureThreshold(float value) {
  if (value < noise_floor) return 0;
  if (value > max_pressure) return max_pressure;
  return (int)value;
}

int flexionThreshold(float value) {
  if (value < min_flexion) return min_flexion;
  if (value > max_flexion) return max_flexion;
  return (int)value;
}