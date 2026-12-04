// communication.ino - the link with the sender: handshake, heartbeat, link state (frames are read in packet.ino)
//
// Roles (haptics = receiver):  WE start the handshake.
//   we -> sender : SYN (repeated every 100 ms)
//   sender -> us : HELLO  (ver, status_len, data_len, hb_period_ms)
//   we -> sender : HELLO_ACK (values accepted)  or  HELLO_NACK (values we support)
//   sender -> us : DATA frames (status bytes + data bytes)
//   we -> sender : heartbeat (a DATA frame with our status) every hb_period_ms. One way: no per-packet ACK.

// Characteristic WE write to (SYN, HELLO_ACK, heartbeat). Must match the sender's. Placeholder for now.
#define CMD_CHAR_UUID "beb5483e-36e1-4688-b7f5-ea07361b26a9"

const uint8_t T_SYN        = 0x00;
const uint8_t T_HELLO      = 0x01;
const uint8_t T_HELLO_ACK  = 0x02;
const uint8_t T_HELLO_NACK = 0x03;
const uint8_t T_DATA       = 0x10;

// What we propose / accept in the handshake (to confirm with the firmware team)
const uint8_t PROTO_VERSION  = 1;
const uint8_t MY_STATUS_LEN  = 1;     // status bytes in every DATA frame
const uint8_t MY_DATA_LEN    = 8;     // 4 values (thumb, index, middle, flex) x 2 bytes, little-endian
const uint8_t MY_HB_MS       = 100;   // heartbeat period we propose
const uint8_t MAX_STATUS_LEN = 8;     // largest status length we accept
const uint8_t MIN_HB_MS      = 20;
const uint8_t MAX_HB_MS      = 200;

const unsigned long SYN_RETRY_MS = 100;   // from the ICD: retry every 100 ms until HELLO_ACK

// Link states (same as the ICD state machine)
const uint8_t LINK_DISCONNECTED = 0;   // no BLE connection
const uint8_t LINK_HANDSHAKE    = 1;   // BLE connected, handshake not done yet
const uint8_t LINK_STREAMING    = 2;   // handshake done, DATA frames accepted

BLERemoteCharacteristic* pCmdChar = nullptr;

// (packet.ino uses these too: it comes after this tab, so it can see them)
static uint8_t  linkState = LINK_DISCONNECTED;
static uint8_t  statusLen = MY_STATUS_LEN;     // negotiated values
static uint8_t  dataLen   = MY_DATA_LEN;
static uint8_t  hbMs      = MY_HB_MS;
static uint8_t  txSeq     = 0;                 // sequence number of OUR frames
static unsigned long lastSynMs = 0;
static unsigned long lastHbMs = 0;
static unsigned long lastValidMs = 0;          // last time a NEW valid DATA frame arrived
static String lastRaw;                         // last value read: polling returns the same bytes again until the sender writes

// Builds a frame and writes it to the sender (no response expected)
static void sendFrame(uint8_t type, uint8_t seq, const uint8_t *payload, uint8_t plen) {
  if (pCmdChar == nullptr) return;
  uint8_t buf[40];
  buf[0] = type;
  buf[1] = seq;
  buf[2] = plen + 2;
  for (uint8_t i = 0; i < plen; i++) buf[3 + i] = payload[i];
  uint16_t crc = crc16(buf, 3 + plen);
  buf[3 + plen] = crc & 0xFF;
  buf[4 + plen] = crc >> 8;
  pCmdChar->writeValue(buf, 5 + plen, false);
}

static void sendSyn() {
  // exactly the bytes printed in the ICD (Figure 4.2)
  uint8_t syn[5] = {0x00, 0x00, 0x01, 0xDC, 0xBD};
  if (pCmdChar != nullptr) pCmdChar->writeValue(syn, 5, false);
}

static void sendHelloReply(uint8_t type, uint8_t seq, uint8_t ver, uint8_t st, uint8_t dt, uint8_t hb) {
  uint8_t payload[4] = {ver, st, dt, hb};
  sendFrame(type, seq, payload, 4);
}

// Heartbeat: a DATA frame with our status. Status byte 0: bit0 = actuators shut off by safety.
// It has the negotiated length (status + data), the data bytes are zero.
static void sendHeartbeat(bool shutOff) {
  uint8_t payload[2 * MAX_STATUS_LEN] = {0};
  payload[0] = shutOff ? 0x01 : 0x00;
  sendFrame(T_DATA, txSeq++, payload, statusLen + dataLen);
}

// Called from packet.ino when a HELLO frame arrives during the handshake
void handleHello(uint8_t seq, const uint8_t *p, uint8_t plen) {
  if (plen != 4) { countBadPacket(); Serial.println("HELLO with wrong length"); return; }
  uint8_t ver = p[0], st = p[1], dt = p[2], hb = p[3];
  Serial.printf("HELLO: ver %u, status %u B, data %u B, heartbeat %u ms\n", ver, st, dt, hb);

  bool ok = (ver == PROTO_VERSION) && (st >= 1 && st <= MAX_STATUS_LEN) && (dt == MY_DATA_LEN)
            && (hb >= MIN_HB_MS && hb <= MAX_HB_MS);
  if (ok) {
    statusLen = st; dataLen = dt; hbMs = hb;
    sendHelloReply(T_HELLO_ACK, seq, ver, st, dt, hb);
    resetPacketTracking();                 // both sides restart counting after the handshake
    txSeq = 0;
    linkState = LINK_STREAMING;
    lastValidMs = millis();
    lastHbMs = millis();
    Serial.println("Handshake OK: streaming");
  } else {
    sendHelloReply(T_HELLO_NACK, seq, PROTO_VERSION, MY_STATUS_LEN, MY_DATA_LEN, MY_HB_MS);
    Serial.println("Handshake rejected: NACK sent with the values we support");
  }
}

// Call once after connecting, with the same service you read the data from.
bool setupComms(BLERemoteService* service) {
  pCmdChar = service->getCharacteristic(BLEUUID(CMD_CHAR_UUID));
  if (pCmdChar == nullptr || !pCmdChar->canWriteNoResponse()) {
    Serial.println("Command characteristic missing or not writable");
    pCmdChar = nullptr;
    return false;
  }
  return true;
}

// Call on disconnect: forget everything about the link
void linkReset() {
  linkState = LINK_DISCONNECTED;
  pCmdChar = nullptr;
  resetPacketTracking();
  lastRaw = "";
}

// Call EVERY loop(): sends SYN during the handshake, the heartbeat while streaming, and runs the watchdog.
void linkTick(unsigned long now, bool bleConnected, bool shutOff) {
  now = millis();   // use the CURRENT time: loop() captured its "now" before reading the data (readValue takes time),
                    // so lastValidMs can be newer than the "now" we are given, and now - lastValidMs would wrap to a huge number
  if (not bleConnected) { linkState = LINK_DISCONNECTED; return; }
  if (pCmdChar == nullptr) return;

  if (linkState == LINK_DISCONNECTED) {            // BLE just connected: start the handshake now
    linkState = LINK_HANDSHAKE;
    lastRaw = "";
    lastSynMs = now - SYN_RETRY_MS;
    Serial.println("Handshake: sending SYN");
  }

  if (linkState == LINK_HANDSHAKE) {
    if (now - lastSynMs >= SYN_RETRY_MS) { sendSyn(); lastSynMs = now; }
  } else if (linkState == LINK_STREAMING) {
    if (now - lastValidMs > DATA_TIMEOUT_MS) {     // no valid frame for 100 ms: link lost, handshake again
      Serial.println("Link lost: back to handshake");
      linkState = LINK_HANDSHAKE;
      lastRaw = "";
      lastSynMs = now - SYN_RETRY_MS;
      return;
    }
    if (now - lastHbMs >= hbMs) { sendHeartbeat(shutOff); lastHbMs = now; }
  }
}
