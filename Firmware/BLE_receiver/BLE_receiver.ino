#include <BLEDevice.h>
#include <BLEClient.h>
#include <BLEUtils.h>
#include <ESP32Servo.h>

//#define TEST_MODE
#ifdef TEST_MODE
  #define NO_BLE
#endif

#define SERVICE_UUID        "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define CHARACTERISTIC_UUID "beb5483e-36e1-4688-b7f5-ea07361b26a8"

void linkReset();

const int M1_PIN = 0;
const int M2_PIN = 1;
const int M3_PIN = 3;
const int M4_PIN = 10;
const int LED_HOT_PIN = 7;
const int LED_BLUETOOTH_PIN = 6;

const unsigned long DATA_TIMEOUT_MS = 100;        // from meeting: 100-150ms window
const unsigned long RECONNECT_COOLDOWN_MS = 2000; // don't spam connect attempts

int reconnectAttempts = 0;
const int RECONNECT_ATTEMPTS_BEFORE_IDLE = 5;   // after this many failed tries the LED goes off

Servo flexServo;

BLERemoteCharacteristic* pRemoteCharacteristic = nullptr;
BLEClient* pClient; // global so safety.ino's attemptReconnect() can use it
BLEAddress handAddress("14:c1:9f:38:aa:ed");

bool connected = false;
unsigned long lastPacketTime = 0;
unsigned long lastReconnectAttempt = 0;
bool actuatorsShutDown = false;

class MyClientCallback : public BLEClientCallbacks {
  void onConnect(BLEClient* pclient) {
    connected = true;
    lastPacketTime = millis(); //returns nb of miliseconds that passed from start 
    reconnectAttempts = 0;
  }
  void onDisconnect(BLEClient* pclient) {
    connected = false;
    linkReset();                     
    pRemoteCharacteristic = nullptr;    // NEW: pointers are stale after a disconnect
  }
};

// NEW: finds the data characteristic AND the ack characteristic.
// Call it after every successful connect (setup AND reconnect).
bool bindCharacteristics() { //after connecting finds sender's service & data caracteristic & ack characterisitc
  BLERemoteService* pRemoteService = pClient->getService(SERVICE_UUID);
  if (pRemoteService == nullptr) {
    Serial.println("Service not found");
    return false; //if can't find service or data caracteristic
  }
  pRemoteCharacteristic = pRemoteService->getCharacteristic(CHARACTERISTIC_UUID);
  if (pRemoteCharacteristic == nullptr) {
    Serial.println("Data characteristic not found");
    return false;
  }
  if (not setupComms(pRemoteService)) return false; 
  return true;
}

void setup() {
  Serial.begin(115200);
  // unsigned long t0 = millis(); //if need S3
  // while (!Serial && millis() - t0 < 3000) delay(10);   // S3 native USB: wait up to 3 s for the monitor
  setupMotors(M1_PIN, M2_PIN, M3_PIN, M4_PIN, flexServo);
  setupTempLEDs(LED_HOT_PIN, LED_BLUETOOTH_PIN);

#ifdef TEST_MODE
  connected = true;                 // pretend we are paired
  lastPacketTime = millis();
  Serial.println("TEST MODE: no BLE. Commands: t/i/m/f<value>, a<value>, z, r, x");
#else
  BLEDevice::init("ESP32_Arm");
  pClient = BLEDevice::createClient();
  pClient->setClientCallbacks(new MyClientCallback());
  if (pClient->connect(handAddress)) {
    bindCharacteristics();
  } else {
    Serial.println("First connect failed, loop() will retry");
  }
#endif
}

void loop() {
  unsigned long now = millis();

  int packet[4];
  bool gotPacket = false;

#ifdef TEST_MODE
  handleTestCommands();
  gotPacket = getTestPacket(packet);

#else
  if (connected && pRemoteCharacteristic != nullptr && pRemoteCharacteristic->canRead()) {
    String value = pRemoteCharacteristic->readValue();
    gotPacket = handleIncoming(value, packet);
  }
#endif


  if (gotPacket) {
    float filtered_thumb  = updateFilter(0, packet[0]);
    float filtered_index  = updateFilter(1, packet[1]);
    float filtered_middle = updateFilter(2, packet[2]);
    float filtered_flex   = updateFilter(3, packet[3]);

    int thumb  = pressureThreshold(filtered_thumb) * 10;
    int index  = pressureThreshold(filtered_index) * 10;
    int middle = pressureThreshold(filtered_middle) * 10;
    int flex   = flexionThreshold(filtered_flex);

    Serial.printf("Thumb:%d Index:%d Middle:%d Flex:%d\n", thumb, index, middle, flex);

    setVibrationMotor(M1_PIN, thumb);
    setVibrationMotor(M2_PIN, index);
    setVibrationMotor(M3_PIN, middle);
    setServoAngle(flexServo, flex);

    lastPacketTime = now;
    actuatorsShutDown = false;
  }

  //to print the stats
  updatePulses();
  #ifndef NO_BLE
  printPacketStats();
  #endif


//Read temp even if bluetooth is down
  static unsigned long lastTempMs = 0;
  if (now - lastTempMs >= 500) { //every 500ms reads temp
    lastTempMs = now;
    float temp = readTemperatureC();
#ifdef TEST_MODE
    temp = getTestTemperature(temp);
#endif
    Serial.printf("Temp:%.1f C\n", temp);
    updateHotLED(LED_HOT_PIN, temp);
  }

//safety shut off 
  if ((not connected or checkDataTimeout(now, lastPacketTime, DATA_TIMEOUT_MS)) and not actuatorsShutDown) { //if no link or no package for 150ms
    Serial.println("No data / disconnected - triggering safety shutoff");
    shutdownActuators(M1_PIN, M2_PIN, M3_PIN, flexServo);
    actuatorsShutDown = true;
  }
  if (not connected) servoGoNeutral();   // disconnected: servo returns to neutral
  
  updateStatusLED(LED_BLUETOOTH_PIN, connected, actuatorsShutDown,reconnectAttempts < RECONNECT_ATTEMPTS_BEFORE_IDLE);
  #ifndef NO_BLE
  linkTick(now, connected, actuatorsShutDown);
  #endif

#ifndef TEST_MODE
  if (!connected) attemptReconnect(now);
#endif

  delay(10); //pauses loop for 10 miliseconds
}