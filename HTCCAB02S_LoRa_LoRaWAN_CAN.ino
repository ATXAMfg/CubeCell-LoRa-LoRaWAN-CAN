#include <Arduino.h>
#include <Preferences.h>
#include <SPI.h>
#include <LoRa.h>
#include <mcp_can.h>

// Uncomment and configure your LoRaWAN library if LoRaWAN fallback is required.
// #include <lmic.h>
// #include <hal/hal.h>

// Low-cost CAN module
#define CAN_CS_PIN 5
#define CAN_INT_PIN 26
MCP_CAN CAN0(CAN_CS_PIN);

// LoRa settings
#define LORA_FREQUENCY 915E6
#define LORA_TX_POWER 14
#define LORA_ACK_WAIT_MS 3000
#define MAX_DIRECT_RETRIES 3

// Home location threshold
#define HOME_DISTANCE_THRESHOLD_M 1000

Preferences preferences;

struct Location {
  float latitude;
  float longitude;
};

Location homeLocation = {0.0, 0.0};
bool homeLocationSet = false;
bool directLoRaHealthy = true;
int directFailureCount = 0;

struct CanState {
  uint32_t id;
  uint8_t data[8];
  uint8_t len;
};

#define CAN_CMD_STATE_QUERY 0x100
#define CAN_CMD_STATE_REPLY 0x101
#define CAN_BROADCAST_ID 0x7DF

#define STATE_BUFFER_CAPACITY 16
CanState stateBuffer[STATE_BUFFER_CAPACITY];
uint8_t stateCount = 0;

void saveHomeLocation(float lat, float lon) {
  preferences.begin("home", false);
  preferences.putFloat("lat", lat);
  preferences.putFloat("lon", lon);
  preferences.putBool("set", true);
  preferences.end();
  homeLocation.latitude = lat;
  homeLocation.longitude = lon;
  homeLocationSet = true;
}

void loadHomeLocation() {
  preferences.begin("home", true);
  homeLocationSet = preferences.getBool("set", false);
  if (homeLocationSet) {
    homeLocation.latitude = preferences.getFloat("lat", 0.0);
    homeLocation.longitude = preferences.getFloat("lon", 0.0);
  }
  preferences.end();
}

float toRadians(float deg) {
  return deg * PI / 180.0;
}

float haversineDistance(float lat1, float lon1, float lat2, float lon2) {
  const float earthRadius = 6371000.0; // meters
  float dLat = toRadians(lat2 - lat1);
  float dLon = toRadians(lon2 - lon1);
  float a = sin(dLat / 2) * sin(dLat / 2) +
            cos(toRadians(lat1)) * cos(toRadians(lat2)) *
            sin(dLon / 2) * sin(dLon / 2);
  float c = 2 * atan2(sqrt(a), sqrt(1 - a));
  return earthRadius * c;
}

bool initLoRa() {
  if (!LoRa.begin(LORA_FREQUENCY)) {
    Serial.println("LoRa initialization failed!");
    return false;
  }
  LoRa.setTxPower(LORA_TX_POWER);
  Serial.println("LoRa initialized.");
  return true;
}

bool initCanBus() {
  if (CAN0.begin(MCP_STDEXT, CAN_500KBPS, MCP_8MHZ) == CAN_OK) {
    CAN0.setMode(MCP_NORMAL);
    Serial.println("CAN bus initialized.");
    return true;
  }
  Serial.println("CAN bus initialization failed.");
  return false;
}

bool sendDirectLoRa(const String &payload, bool expectAck = true) {
  LoRa.beginPacket();
  LoRa.print(payload);
  LoRa.endPacket();

  if (!expectAck) {
    return true;
  }

  unsigned long start = millis();
  while (millis() - start < LORA_ACK_WAIT_MS) {
    int packetSize = LoRa.parsePacket();
    if (packetSize > 0) {
      String response = LoRa.readString();
      if (response.startsWith("ACK")) {
        return true;
      }
    }
  }
  return false;
}

bool shouldUseLoRaWAN(float currentDistance) {
  return currentDistance > HOME_DISTANCE_THRESHOLD_M || directFailureCount >= MAX_DIRECT_RETRIES;
}

void handleSerialCommand(const String &cmd) {
  if (cmd.startsWith("SET_HOME")) {
    float lat, lon;
    if (sscanf(cmd.c_str(), "SET_HOME %f %f", &lat, &lon) == 2) {
      saveHomeLocation(lat, lon);
      Serial.printf("Home location stored: %.6f, %.6f\n", lat, lon);
    } else {
      Serial.println("Usage: SET_HOME <lat> <lon>");
    }
    return;
  }

  if (cmd == "SHOW_HOME") {
    if (homeLocationSet) {
      Serial.printf("Home: %.6f, %.6f\n", homeLocation.latitude, homeLocation.longitude);
    } else {
      Serial.println("Home location is not set.");
    }
    return;
  }

  if (cmd == "TEST_DIRECT") {
    Serial.println("Sending direct LoRa ping...");
    bool ok = sendDirectLoRa("PING");
    Serial.printf("Direct LoRa ping %s\n", ok ? "succeeded" : "failed");
    if (!ok) directFailureCount++;
    return;
  }

  if (cmd == "TEST_CAN") {
    queryCanBus();
    printCanState();
    return;
  }

  if (cmd == "SEND_STATE") {
    queryCanBus();
    sendCanStateOverLoRa();
    return;
  }

  if (cmd == "SET_LORAWAN") {
    Serial.println("Manual switch to LoRaWAN requested.");
    directFailureCount = MAX_DIRECT_RETRIES;
    return;
  }

  Serial.println("Unknown command.");
}

Location getCurrentLocation() {
  // TODO: Implement actual location source.
  // In a production design this could come from an attached GPS module,
  // a BLE peer, or a separate location uplink.
  return homeLocation;
}

void queryCanBus() {
  stateCount = 0;
  const uint8_t queryData[1] = {0x01};
  CAN0.sendMsgBuf(CAN_BROADCAST_ID, 0, 1, queryData);
  unsigned long start = millis();
  while (millis() - start < 500) {
    if (CAN0.checkReceive() == CAN_MSGAVAIL) {
      uint32_t id;
      uint8_t len;
      uint8_t buf[8];
      CAN0.readMsgBuf(&id, &len, buf);
      if (id == CAN_CMD_STATE_REPLY && stateCount < STATE_BUFFER_CAPACITY) {
        stateBuffer[stateCount].id = id;
        stateBuffer[stateCount].len = len;
        memcpy(stateBuffer[stateCount].data, buf, len);
        stateCount++;
      }
    }
  }
  Serial.printf("CAN query complete, %u devices responded.\n", stateCount);
}

void printCanState() {
  for (uint8_t i = 0; i < stateCount; i++) {
    Serial.printf("Device %u: ID=0x%03X len=%u data=", i, stateBuffer[i].id, stateBuffer[i].len);
    for (uint8_t j = 0; j < stateBuffer[i].len; j++) {
      Serial.printf(" %02X", stateBuffer[i].data[j]);
    }
    Serial.println();
  }
}

void sendCanStateOverLoRa() {
  if (stateCount == 0) {
    Serial.println("No CAN state to send.");
    return;
  }

  Location current = getCurrentLocation();
  float dist = homeLocationSet ? haversineDistance(homeLocation.latitude, homeLocation.longitude, current.latitude, current.longitude) : 0;
  bool useLoraWan = shouldUseLoRaWAN(dist);

  String payload = "CAN_STATE:";
  for (uint8_t i = 0; i < stateCount; i++) {
    payload += String(stateBuffer[i].id, HEX);
    payload += ":";
    for (uint8_t j = 0; j < stateBuffer[i].len; j++) {
      payload += String(stateBuffer[i].data[j], HEX);
    }
    if (i + 1 < stateCount) payload += ",";
  }

  if (useLoraWan) {
    Serial.println("Sending CAN state over LoRaWAN fallback.");
    // TODO: implement LoRaWAN packet submission via LMIC or other library.
  } else {
    Serial.println("Sending CAN state over direct LoRa.");
    bool ok = sendDirectLoRa(payload, false);
    Serial.printf("CAN state send %s\n", ok ? "started" : "failed");
    if (!ok) {
      directFailureCount++;
    }
  }
}

void setup() {
  Serial.begin(115200);
  while (!Serial) {
    delay(10);
  }

  Serial.println("CubeCell LoRa + CAN gateway starting...");
  loadHomeLocation();

  if (!initLoRa()) {
    Serial.println("LoRa init failed, check hardware.");
  }

  if (!initCanBus()) {
    Serial.println("CAN init failed, check wiring and module power.");
  }
}

void loop() {
  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    if (!cmd.isEmpty()) {
      handleSerialCommand(cmd);
    }
  }

  int packetSize = LoRa.parsePacket();
  if (packetSize) {
    String packet = LoRa.readString();
    Serial.printf("Received LoRa packet: %s\n", packet.c_str());
    if (packet == "PING") {
      LoRa.beginPacket();
      LoRa.print("ACK");
      LoRa.endPacket();
    }
  }
}
