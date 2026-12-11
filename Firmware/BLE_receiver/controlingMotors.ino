const int PWM_FREQ = 5000;
const int PWM_RES  = 8;           
const int FULL_DUTY = 255;        


const unsigned long VIB_ON_MS[4]  = {0, 100, 100, 100};   // how long the motor vibrates >= 80 motor spins
const unsigned long VIB_OFF_MS[4] = {0, 500, 200,  60};   // pause between pulses -> smaller = faster

// ---------- Servo config ----------
const int SERVO_NEUTRAL_ANGLE = 90;   // where the servo rests when NOT CONNECTED
const int           SERVO_STEP_DEG = 1;    // higher -> faster  (1 deg every 10 ms = 100 deg/s)
const unsigned long SERVO_STEP_MS  = 10;

// ---------- Internal state ----------
const int NUM_VIB = 3;
int vibPins[NUM_VIB] = {-1, -1, -1};
volatile int vibLevel[NUM_VIB] = {0, 0, 0};   // 0 = off, 1 = slow, 2 = medium, 3 = fast

Servo* pulseServo = nullptr;
volatile int servoTargetAngle  = SERVO_NEUTRAL_ANGLE;
int servoCurrentAngle = SERVO_NEUTRAL_ANGLE;
unsigned long lastServoStepMs = 0;

static int vibIndexForPin(int pin) {
  for (int i = 0; i < NUM_VIB; i++) if (vibPins[i] == pin) return i;
  return -1;
}

void setupMotors(int m1Pin, int m2Pin, int m3Pin, int m4Pin, Servo &servo) {
  // servo FIRST, before the motors' ledcAttach (otherwise it doesn't move)
  servo.setPeriodHertz(50);
  servo.attach(m4Pin, 500, 2400);
  pulseServo = &servo;
  servo.write(SERVO_NEUTRAL_ANGLE);

  vibPins[0] = m1Pin;
  vibPins[1] = m2Pin;
  vibPins[2] = m3Pin;
  for (int i = 0; i < NUM_VIB; i++) {
    ledcAttach(vibPins[i], PWM_FREQ, PWM_RES);
    ledcWrite(vibPins[i], 0);
  }
}

void updateServo() {
  if (pulseServo == nullptr) return;
  int diff = servoTargetAngle - servoCurrentAngle;
  if (diff == 0) return;
  unsigned long now = millis();
  if (now - lastServoStepMs < SERVO_STEP_MS) return;
  lastServoStepMs = now;
  int step = min(abs(diff), SERVO_STEP_DEG);
  servoCurrentAngle += (diff > 0) ? step : -step;
  pulseServo->write(servoCurrentAngle);
}

// Each motor pulses at the speed of its level. Called every few ms by the output task (outputs.ino)
void updatePulses() {
  unsigned long now = millis();
  for (int i = 0; i < NUM_VIB; i++) {
    if (vibPins[i] < 0) continue;
    int lvl = vibLevel[i];
    bool on = false;
    if (lvl > 0) on = (now % (VIB_ON_MS[lvl] + VIB_OFF_MS[lvl])) < VIB_ON_MS[lvl];
    ledcWrite(vibPins[i], on ? FULL_DUTY : 0);
  }
  updateServo();
}

// Sets the pulse speed of one motor from a raw pressure value
void setVibrationMotor(int pin, int rawValue) {
  int i = vibIndexForPin(pin);
  if (i < 0) return;
  vibLevel[i] = mapToVibrationLevel(rawValue);
}

void setServoAngle(Servo &servo, int rawValue) {
  pulseServo = &servo;
  servoTargetAngle = mapToServoAngle(rawValue);
}

// Stops all vibration; the servo stops where it is (neutral is only for disconnects)
void shutdownActuators() {
  for (int i = 0; i < NUM_VIB; i++) vibLevel[i] = 0;
  servoTargetAngle = servoCurrentAngle;
}

void servoGoNeutral() {
  servoTargetAngle = SERVO_NEUTRAL_ANGLE;
}
