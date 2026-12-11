// packet.ino - reads and validates the frames coming from the sender (the handshake itself is in communication.ino)
//
// Frame:  type | seq | len | payload ... | CRC-16 (little-endian)
//   len = number of bytes after the len field (payload + the 2 CRC bytes)
//   CRC-16/CCITT-FALSE (poly 0x1021, start 0xFFFF) over type, seq, len and payload

// ---------- packet counting (8-bit sequence number, wraps at 255) ----------
uint32_t totalPacketsReceived = 0;
uint32_t totalPacketsLost = 0;
uint32_t totalBadPackets = 0;
static bool    havePrevPacket = false;
static uint8_t lastPacketNumber = 0;
static uint8_t oldPacketStreak = 0;

// Returns true if this is a NEW packet, false if it is a repeat or an old one.
bool trackPacket(uint8_t n) {
  if (!havePrevPacket) {
    havePrevPacket = true;
    lastPacketNumber = n;
    totalPacketsReceived++;
    return true;
  }
  uint8_t diff = (uint8_t)(n - lastPacketNumber);     // wraps around correctly at 255
  if (diff == 0) return false;                         // same packet read again (we poll faster than the sender sends)
  if (diff >= 128) {                                   // looks older than the last one
    if (++oldPacketStreak < 5) return false;           // probably a late or repeated packet: ignore
    oldPacketStreak = 0;                               // 5 in a row: the sender restarted, resync
    lastPacketNumber = n;
    totalPacketsReceived++;
    return true;
  }
  oldPacketStreak = 0;
  if (diff > 1) totalPacketsLost += diff - 1;          // skipped numbers = lost packets
  lastPacketNumber = n;
  totalPacketsReceived++;
  return true;
}

void resetPacketTracking() { havePrevPacket = false; oldPacketStreak = 0; }  // call on disconnect / new handshake

void countBadPacket() { totalBadPackets++; }

// Prints the counters every 5 seconds
void printPacketStats() {
  static unsigned long lastPrintMs = 0;
  unsigned long now = millis();
  if (now - lastPrintMs < 5000) return;
  lastPrintMs = now;
  uint32_t total = totalPacketsReceived + totalPacketsLost;
  float lossPct = total > 0 ? 100.0 * totalPacketsLost / total : 0;
  Serial.printf("Packets rx:%u lost:%u bad:%u loss:%.1f%% | link:%u cmdChar:%d connected:%d\n",
                totalPacketsReceived, totalPacketsLost, totalBadPackets, lossPct, linkState, pCmdChar != nullptr, connected);
}
// ---------- CRC and frame check ----------
uint16_t crc16(const uint8_t *d, size_t n) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < n; i++) {
    crc ^= (uint16_t)d[i] << 8;
    for (int b = 0; b < 8; b++) crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
  }
  return crc;
}

// true if the bytes are one complete frame with a correct length field and CRC
static bool frameOk(const uint8_t *b, size_t n) {
  if (n < 5) return false;                              // type + seq + len + CRC
  if (b[2] < 2 || n != (size_t)b[2] + 3) return false;  // len must match what we received
  uint16_t crc = crc16(b, n - 2);
  return crc == (uint16_t)(b[n - 2] | (b[n - 1] << 8));
}

// Call with every value read from the data characteristic.
// Returns true ONLY when it holds a NEW valid DATA frame; packet[4] = thumb, index, middle, flex.
bool handleIncoming(const String &value, int packet[4]) {
  if (value.length() == 0) return false;
  if (value == lastRaw) return false;      // same bytes as the last read: nothing new from the sender
  lastRaw = value;

  const uint8_t *b = (const uint8_t *)value.c_str();
  size_t n = value.length();
  if (!frameOk(b, n)) {
    countBadPacket();
    Serial.printf("Bad frame (%d bytes)\n", (int)n);
    return false;
  }

  uint8_t type = b[0], seq = b[1], plen = b[2] - 2;
  const uint8_t *p = b + 3;

  // HELLO is only used during the handshake; a restarted sender is noticed by the 100 ms watchdog
  if (type == T_HELLO && linkState == LINK_HANDSHAKE) { handleHello(seq, p, plen); return false; }

  if (type == T_DATA && linkState == LINK_STREAMING) {
    if (plen != statusLen + dataLen) { countBadPacket(); Serial.println("DATA with wrong length"); return false; }
    if (!trackPacket(seq)) return false;
    lastValidMs = millis();
    const uint8_t *d = p + statusLen;      // the data bytes come after the status bytes
    for (int i = 0; i < 4; i++) packet[i] = d[2 * i] | (d[2 * i + 1] << 8);   /////if they go with 2 bytes
    packet[3] = (int16_t)packet[3];   // flex is signed
    // packet[0] = d[0];                            // thumb (mV)
    // packet[1] = d[1];                            // index (mV)
    // packet[2] = d[2];                            // middle (mV)
    // packet[3] = (int16_t)(d[3] | (d[4] << 8));   // flex (degrees, signed)
    return true;
  }
  return false;                            // anything else is ignored
}
