const int TEMP_THRESHOLD_C = 40.0; //threshold to be determined 

void setupTempLEDs(int hotPin, int bluetoothPin) {
  pinMode(hotPin, OUTPUT);
  pinMode(bluetoothPin, OUTPUT);
}

void updateHotLED(int hotPin, float temp) {
  digitalWrite(hotPin, temp > TEMP_THRESHOLD_C ? HIGH : LOW);
}


// One LED, 4 states, all driven by millis() so nothing blocks
void updateStatusLED(int pin, bool isConnected, bool dataLost, bool tryingToReconnect) {
  unsigned long now = millis();
  bool on;
  if (not isConnected) {
    on = tryingToReconnect ? ((now % 200) < 100) : false;   // fast blink, or off if we gave up
  } else if (dataLost) {
    unsigned long phase = now % 1000;                        // double blink
    on = (phase < 100) or (phase >= 200 and phase < 300);
  } else {
    on = true;                                               // all good: solid
  }
  digitalWrite(pin, on ? HIGH : LOW);
}