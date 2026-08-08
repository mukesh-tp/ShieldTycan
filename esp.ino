#include <WiFi.h>
#include <esp_now.h>
#include <PubSubClient.h>
#include <DHT.h>

// ---------- User configuration (set per deployment) ----------
const char* ssid = "YOUR_WIFI_SSID";
const char* password = "YOUR_WIFI_PASSWORD";
const char* mqtt_server = "YOUR_MQTT_BROKER_IP";
const int mqtt_port = 1883;
const char* key = "YOUR_SHARED_ENCRYPTION_KEY"; // must match SHIELDTYCAN_KEY used by the backend

int espId = 3; // Unique ID for each ESP32 node (change per device before flashing)

#define DHTPIN 4
#define DHTTYPE DHT11
DHT dht(DHTPIN, DHTTYPE);

float temperature = 0.0;
float humidity = 0.0;

// ---------- ESP-NOW mesh ----------
// All election/data traffic between nodes goes over ESP-NOW broadcast; only the
// current leader also talks WiFi/MQTT, to relay the aggregated reading to the backend.
uint8_t broadcastAddress[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

enum MessageType : uint8_t {
  MSG_ELECTION = 1,
  MSG_ANSWER = 2,
  MSG_COORDINATOR = 3,
  MSG_HEARTBEAT = 4,
  MSG_DATA = 5
};

typedef struct __attribute__((packed)) {
  MessageType type;
  int senderId;
  float temperature;
  float humidity;
} MeshMessage;

// ---------- Bully algorithm state ----------
const unsigned long HEARTBEAT_INTERVAL = 5000;   // leader broadcasts a heartbeat this often
const unsigned long HEARTBEAT_TIMEOUT  = 15000;  // follower calls an election if the leader goes quiet
const unsigned long ANSWER_TIMEOUT     = 3000;   // how long to wait for a higher-ID node to answer

bool isLeader = false;
int leaderId = -1;
bool electionInProgress = false;
unsigned long electionStartTime = 0;
unsigned long lastHeartbeatReceived = 0;
unsigned long lastHeartbeatSent = 0;

// ---------- Leader-side aggregation ----------
float aggregatedTemperature = 0.0;
float aggregatedHumidity = 0.0;
int numNodes = 0;
unsigned long lastAggregationSent = 0;
unsigned long lastDataBroadcast = 0;

WiFiClient espClient;
PubSubClient mqttClient(espClient);

// ---------- WiFi / MQTT (leader's uplink to the backend gateway) ----------
void setupWifi() {
  delay(10);
  Serial.println();
  Serial.print("Connecting to ");
  Serial.println(ssid);

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println("");
  Serial.println("WiFi connected");
  Serial.println("IP address: ");
  Serial.println(WiFi.localIP());
}

void reconnectMqtt() {
  while (!mqttClient.connected()) {
    Serial.print("Attempting MQTT connection...");
    if (mqttClient.connect("ESP32Client")) {
      Serial.println("connected");
    } else {
      Serial.print("failed, rc=");
      Serial.print(mqttClient.state());
      Serial.println(" try again in 5 seconds");
      delay(5000);
    }
  }
}

// ---------- Shared XOR stream cipher (matches Backend/app.py and Backend/a.py) ----------
float modifyData(float data) {
  byte *byteData = (byte *)&data;
  int len = sizeof(data);

  for (int i = 0; i < len; i++) {
    byteData[i] ^= key[i % strlen(key)];
  }

  float floatData;
  memcpy(&floatData, byteData, sizeof(floatData));

  return floatData;
}

// ---------- ESP-NOW send helper ----------
void sendMeshMessage(MeshMessage &msg) {
  esp_now_send(broadcastAddress, (uint8_t *)&msg, sizeof(msg));
}

// ---------- Bully algorithm ----------
void startElection() {
  Serial.println("Starting election");
  electionInProgress = true;
  electionStartTime = millis();
  MeshMessage msg = { MSG_ELECTION, espId, 0, 0 };
  sendMeshMessage(msg);
}

void becomeLeader() {
  isLeader = true;
  leaderId = espId;
  electionInProgress = false;
  lastHeartbeatSent = millis();
  Serial.println("I am the leader");
  MeshMessage msg = { MSG_COORDINATOR, espId, 0, 0 };
  sendMeshMessage(msg);
}

void handleMeshMessage(const MeshMessage &msg) {
  switch (msg.type) {
    case MSG_ELECTION:
      // Bully rule: only a higher-ID node answers, telling the caller to back off.
      if (espId > msg.senderId) {
        MeshMessage answer = { MSG_ANSWER, espId, 0, 0 };
        sendMeshMessage(answer);
        if (!electionInProgress) {
          startElection();
        }
      }
      break;

    case MSG_ANSWER:
      if (msg.senderId > espId) {
        electionInProgress = false; // a higher-ID node is alive; let it take over
      }
      break;

    case MSG_COORDINATOR:
      leaderId = msg.senderId;
      isLeader = (leaderId == espId);
      electionInProgress = false;
      lastHeartbeatReceived = millis();
      Serial.print("New leader: ");
      Serial.println(leaderId);
      break;

    case MSG_HEARTBEAT:
      if (msg.senderId == leaderId) {
        lastHeartbeatReceived = millis();
      }
      break;

    case MSG_DATA:
      if (isLeader) {
        aggregatedTemperature += msg.temperature;
        aggregatedHumidity += msg.humidity;
        numNodes++;
      }
      break;
  }
}

void onDataRecv(const esp_now_recv_info_t *recvInfo, const uint8_t *incomingData, int len) {
  if (len != sizeof(MeshMessage)) return;
  MeshMessage msg;
  memcpy(&msg, incomingData, sizeof(msg));
  handleMeshMessage(msg);
}

void onDataSent(const wifi_tx_info_t *txInfo, esp_now_send_status_t status) {
  // no-op; kept as a hook for debugging delivery failures
}

void setupEspNow() {
  if (esp_now_init() != ESP_OK) {
    Serial.println("ESP-NOW init failed");
    return;
  }
  esp_now_register_recv_cb(onDataRecv);
  esp_now_register_send_cb(onDataSent);

  esp_now_peer_info_t peerInfo = {};
  memcpy(peerInfo.peer_addr, broadcastAddress, 6);
  peerInfo.channel = 0;
  peerInfo.encrypt = false;
  if (!esp_now_is_peer_exist(broadcastAddress)) {
    esp_now_add_peer(&peerInfo);
  }
}

// ---------- Sensor ----------
void readDHTSensor() {
  float h = dht.readHumidity();
  float t = dht.readTemperature();
  if (isnan(h) || isnan(t)) {
    Serial.println("Failed to read from DHT sensor!");
    return;
  }
  humidity = h;
  temperature = t;
  Serial.print("Humidity: ");
  Serial.print(humidity);
  Serial.print("% Temperature: ");
  Serial.print(temperature);
  Serial.println("C");
}

void setup() {
  Serial.begin(115200);
  setupWifi(); // needed so whichever node ends up leader can reach the MQTT broker
  mqttClient.setServer(mqtt_server, mqtt_port);
  dht.begin();
  setupEspNow();
  startElection(); // bootstrap: figure out a leader on boot
}

void loop() {
  unsigned long now = millis();

  readDHTSensor();

  // No higher-ID node answered in time -> I'm the leader.
  if (electionInProgress && (now - electionStartTime > ANSWER_TIMEOUT)) {
    becomeLeader();
  }

  // Fault tolerance: leader went quiet -> assume it's down and call a new election.
  if (!isLeader && leaderId != -1 && !electionInProgress &&
      (now - lastHeartbeatReceived > HEARTBEAT_TIMEOUT)) {
    Serial.println("Leader heartbeat lost, starting new election");
    leaderId = -1;
    startElection();
  }

  if (isLeader) {
    if (now - lastHeartbeatSent > HEARTBEAT_INTERVAL) {
      MeshMessage hb = { MSG_HEARTBEAT, espId, 0, 0 };
      sendMeshMessage(hb);
      lastHeartbeatSent = now;
    }

    if (numNodes > 0 && now - lastAggregationSent > 60000) {
      aggregatedTemperature /= numNodes;
      aggregatedHumidity /= numNodes;

      float encryptedTemperature = modifyData(aggregatedTemperature);
      encryptedTemperature *= 1000000000000000000.0;
      String aggregatedData = String(encryptedTemperature, 2) + "," + String(aggregatedHumidity, 2);

      if (WiFi.status() == WL_CONNECTED) {
        if (!mqttClient.connected()) {
          reconnectMqtt();
        }
        mqttClient.loop();
        mqttClient.publish("gateway/temperature_humidity", aggregatedData.c_str());
        Serial.print("Sent aggregated temperature and humidity to gateway: ");
        Serial.println(aggregatedData);
      }

      aggregatedTemperature = 0;
      aggregatedHumidity = 0;
      numNodes = 0;
      lastAggregationSent = now;
    }
  } else {
    if (now - lastDataBroadcast > 5000) {
      MeshMessage data = { MSG_DATA, espId, temperature, humidity };
      sendMeshMessage(data);
      lastDataBroadcast = now;
    }
  }

  delay(200);
}
