//config for the vibration motor drivers
const int PWM_FREQ = 5000;
const int PWM_RES  = 8; // 8-bit -> duty 0-255

// ---------- Pulsing config (vibration motors only) ----------
// Vibration motors: ON at the pressure-mapped intensity, then OFF, repeating
const unsigned long VIB_PULSE_ON_MS  = 300;  //duration of vibration
const unsigned long VIB_PULSE_OFF_MS = 100;  //duration of pause

// ---------- Servo config ----------
const int SERVO_NEUTRAL_ANGLE = 90;   // where the servo rests when not connected / no data 

// SPEED: every SERVO_STEP_MS the servo moves SERVO_STEP_DEG degrees toward the target.
//   speed = SERVO_STEP_DEG / SERVO_STEP_MS
const int           SERVO_STEP_DEG = 1; //higher -> faster  //1 deg eveery 10 ms -> 100 deg/s 
const unsigned long SERVO_STEP_MS  = 10;  //if below 10 - nothing changes 

// ---------- Internal state ----------
const int NUM_VIB = 3;
int vibPins[NUM_VIB]       = {-1, -1, -1};
int vibTargetDuty[NUM_VIB] = {0, 0, 0};   // 0 = motor off, no pulsing

Servo* pulseServo        = nullptr;
int    servoTargetAngle  = SERVO_NEUTRAL_ANGLE;
int    servoCurrentAngle = SERVO_NEUTRAL_ANGLE;
unsigned long lastServoStepMs = 0;

// true during the ON part of a pulse cycle (all motors pulse in sync)
static bool pulsePhaseOn(unsigned long now, unsigned long onMs, unsigned long offMs) {
  return (now % (onMs + offMs)) < onMs; //the position inside the current cycle
}

//finds which motor has the given pin nb returns -1 if not
static int vibIndexForPin(int pin) {
  for (int i = 0; i < NUM_VIB; i++) if (vibPins[i] == pin) return i;
  return -1;
}

void setupMotors(int m1Pin, int m2Pin, int m3Pin, int m4Pin, Servo &servo) {
  // servo FIRST, before the motors' ledcAttach (otherwise it doesn't move)
  servo.setPeriodHertz(50);
  servo.attach(m4Pin, 500, 2400); // double check pulse range if servo is different
  pulseServo = &servo;
  servo.write(SERVO_NEUTRAL_ANGLE);   // start at the neutral angle

  vibPins[0] = m1Pin;
  vibPins[1] = m2Pin;
  vibPins[2] = m3Pin;
  for (int i = 0; i < NUM_VIB; i++) {
    ledcAttach(vibPins[i], PWM_FREQ, PWM_RES);
    ledcWrite(vibPins[i], 0);
  }
}

// Moves the servo toward its target, a few degrees at a time 
void updateServo() {
  if (pulseServo == nullptr) return;

  int diff = servoTargetAngle - servoCurrentAngle;
  if (diff == 0) return;                                 // already there: do nothing, no signal changes

  unsigned long now = millis();
  if (now - lastServoStepMs < SERVO_STEP_MS) return;     // not time for the next step yet
  lastServoStepMs = now;

  int step = min(abs(diff), SERVO_STEP_DEG);             // never go past the target
  servoCurrentAngle += (diff > 0) ? step : -step;
  pulseServo->write(servoCurrentAngle);
}

// Call EVERY loop() so the pulses keep their timing even between BLE packets
void updatePulses() {
  unsigned long now = millis(); //the current time

  // Vibration motors
  bool vibOn = pulsePhaseOn(now, VIB_PULSE_ON_MS, VIB_PULSE_OFF_MS); //if in ON part of cycle
  for (int i = 0; i < NUM_VIB; i++) {
    if (vibPins[i] < 0) continue;
    ledcWrite(vibPins[i], vibOn ? vibTargetDuty[i] : 0); //writes target when ON and 0 when OFF
  }

  // Servo (moves gradually, no pulsing)
  updateServo();
}

// Sets the pulse intensity of one vibration motor from a raw pressure value
void setVibrationMotor(int pin, int rawValue) { //looks up motor for that pin - does nothing if unknown
  int i = vibIndexForPin(pin);
  if (i < 0) return;
  vibTargetDuty[i] = mapToVibrationDuty(rawValue);
  updatePulses(); // apply right away, timing continues in loop()
}

// Sets the target angle from a raw flexion value (the servo moves there gradually)
void setServoAngle(Servo &servo, int rawValue) {
  pulseServo = &servo;
  servoTargetAngle = mapToServoAngle(rawValue);
}

// Immediately stops all vibration motors stops servo to current position 
// Called when the safety timeout triggers or the connection is lost.
void shutdownActuators(int m1Pin, int m2Pin, int m3Pin, Servo &servo) {
  for (int i = 0; i < NUM_VIB; i++) vibTargetDuty[i] = 0;
  ledcWrite(m1Pin, 0);
  ledcWrite(m2Pin, 0);
  ledcWrite(m3Pin, 0);

  servoTargetAngle = servoCurrentAngle;   // servo stops where it is (neutral is only for disconnects)
}

// Sends the servo back to the neutral angle (used when the connection is lost)
void servoGoNeutral() {
  servoTargetAngle = SERVO_NEUTRAL_ANGLE;
}