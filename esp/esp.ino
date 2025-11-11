#include <Firebase_ESP_Client.h>
#include <SoftwareSerial.h>

// Insert your network credentials
#define WIFI_SSID "o.o"
#define WIFI_PASSWORD "mauapakamuw"

// Firebase
FirebaseData firebaseData;
FirebaseAuth auth;
FirebaseConfig config;

// ===== PIN DEFINITIONS =====
#define NODEMCU_RX_PIN D1  // GPIO4 - menerima dari Arduino TX
#define NODEMCU_TX_PIN D2  // GPIO5 - mengirim ke Arduino RX
#define LED_BUILTIN_PIN 2  // Built-in LED (inverted logic)

// ===== SERIAL COMMUNICATION =====
SoftwareSerial arduinoSerial(NODEMCU_RX_PIN, NODEMCU_TX_PIN);

// ===== DATA STRUCTURES =====
struct SensorData {
  float temperature;
  int tds;
  float pH;
  String KualitasAir;
  String statusP1;
  String statusP2;
  float waktuP1;
  float waktuP2;
  float KualitasAirOut;
  float P1Out;
  float P2Out;
  bool dataValid;
  int dataCount;
} sensorData;

struct SystemStatus {
  bool arduinoConnected;
  unsigned long lastDataReceived;
  unsigned long uptime;
  int totalPacketsReceived;
  int errorCount;
  String lastError;
  unsigned long startTime;
} systemStatus;

// ===== TIMING VARIABLES =====
unsigned long lastDataCheck = 0;
unsigned long lastStatsDisplay = 0;

const unsigned long DATA_TIMEOUT = 5000;        // 5 detik
const unsigned long STATS_INTERVAL = 15000;      // 15 detik

// ===== SETUP FUNCTION =====
void setup() {
  Serial.begin(9600);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected!");

  config.host = "hidroponik-f05fd-default-rtdb.firebaseio.com/";
  config.signer.tokens.legacy_token = "IqdpZsDmcJl54NzliVRxBiNV4xqhcR6hbowNdLZa";

  Firebase.begin(&config, &auth);
  Firebase.reconnectWiFi(true);

  // Debug
  Serial.println("=====================================");
  Serial.println("     NodeMCU Serial Data Receiver");
  Serial.println("=====================================");

  pinMode(LED_BUILTIN_PIN, OUTPUT);
  digitalWrite(LED_BUILTIN_PIN, HIGH);  // off

  arduinoSerial.begin(9600);
  Serial.println("SoftwareSerial initialized pada D2, D3");

  initializeData();

  Serial.println("System ready! Waiting for Arduino data...");

  blinkLED(3, 200);
}

// ===== LOOP =====
void loop() {
  handleArduinoData();

  if (millis() - lastDataCheck >= DATA_TIMEOUT) {
    checkArduinoConnection();
    firebase();
    lastDataCheck = millis();
  }

  if (millis() - lastStatsDisplay >= STATS_INTERVAL) {
    displayStatistics();
    lastStatsDisplay = millis();
  }

  updateSystemStatus();
  delay(10);
}

// ===== INITIALIZATION =====
void initializeData() {
  sensorData.temperature = 0.0;
  sensorData.tds = 0;
  sensorData.pH = 0.0;
  sensorData.KualitasAir = "";
  sensorData.statusP1 = "";
  sensorData.statusP2 = "";
  sensorData.waktuP1 = 0.0;
  sensorData.waktuP2 = 0.0;
  sensorData.KualitasAirOut = 0.0;
  sensorData.P1Out = 0.0;
  sensorData.P2Out = 0.0;
  sensorData.dataValid = false;
  sensorData.dataCount = 0;

  systemStatus.arduinoConnected = false;
  systemStatus.lastDataReceived = 0;
  systemStatus.startTime = millis();
  systemStatus.uptime = 0;
  systemStatus.totalPacketsReceived = 0;
  systemStatus.errorCount = 0;
  systemStatus.lastError = "";
}

// ===== ARDUINO COMMUNICATION =====
void handleArduinoData() {
  if (arduinoSerial.available()) {
    String receivedData = arduinoSerial.readStringUntil(';');
    arduinoSerial.read(); // buang karakter '\n' jika ada
    receivedData.trim();

    if (receivedData.length() > 0) {
      Serial.println();
      Serial.println("<<< RECEIVED: " + receivedData);
      systemStatus.lastDataReceived = millis();
      systemStatus.totalPacketsReceived++;

      if (parseData(receivedData)) {
        arduinoSerial.print("OK\n");
        Serial.println(">>> SENT: OK");

        Serial.println(">> Data dari Arduino:");
        Serial.println("SUHU: " + String(sensorData.temperature));
        Serial.println("PPM : " + String(sensorData.tds));
        Serial.println("pH  : " + String(sensorData.pH));
        Serial.println("KA: " + sensorData.KualitasAir);
        Serial.println("P1 : " + sensorData.statusP1);
        Serial.println("P2 : " + sensorData.statusP2);
        Serial.println("WP1: " + String(sensorData.waktuP1));
        Serial.println("WP2: " + String(sensorData.waktuP2));
        Serial.println("OKA : " + String(sensorData.KualitasAirOut));
        Serial.println("OP1 : " + String(sensorData.P1Out));
        Serial.println("OP2 : " + String(sensorData.P2Out));
        systemStatus.arduinoConnected = true;
        blinkLED(1, 50);

      } else {
        arduinoSerial.print("ERROR:PARSE_FAILED\n");
        Serial.println(">>> SENT: ERROR:PARSE_FAILED");
        systemStatus.errorCount++;
        systemStatus.lastError = "Parse failed for: " + receivedData;
        blinkLED(3, 100);
      }
    }
  }
}

bool parseData(String data) {
  if (data.startsWith("SUHU:") || data.startsWith("PPM:") ||
      data.startsWith("pH:") || data.startsWith("KA:") ||
      data.startsWith("P1:") || data.startsWith("P2:") ||
      data.startsWith("WP1:") || data.startsWith("WP2:") ||
      data.startsWith("OKA:") || data.startsWith("OP1:") ||
      data.startsWith("OP2:")) {
    return parseSensorData(data);
  }
  Serial.println("✗ Unknown data format: " + data);
  return false;
}

bool parseSensorData(String data) {
  // SUHU
  int tempIndex = data.indexOf("SUHU:");
  if (tempIndex != -1) {
    int end = data.indexOf(",", tempIndex);
    sensorData.temperature = data.substring(tempIndex + 5, end).toFloat();
  }

  // PPM
  int ppmIndex = data.indexOf("PPM:");
  if (ppmIndex != -1) {
    int end = data.indexOf(",", ppmIndex);
    sensorData.tds = data.substring(ppmIndex + 4, end).toInt();
  }

  // pH
  int phIndex = data.indexOf("pH:");
  if (phIndex != -1) {
    int end = data.indexOf(",", phIndex);
    sensorData.pH = data.substring(phIndex + 3, end).toFloat();
  }

  // KUALITAS
  int kualitasIndex = data.indexOf("KA:");
  if (kualitasIndex != -1) {
    int end = data.indexOf(",", kualitasIndex);
    sensorData.KualitasAir = (end == -1)
      ? data.substring(kualitasIndex + 3)
      : data.substring(kualitasIndex + 3, end);
  }

  // POMPA1
  int p1Index = data.indexOf("P1:");
  if (p1Index != -1) {
    int end = data.indexOf(",", p1Index);
    sensorData.statusP1 = (end == -1)
      ? data.substring(p1Index + 3)
      : data.substring(p1Index + 3, end);
  }

  // POMPA2
  int p2Index = data.indexOf("P2:");
  if (p2Index != -1) {
    int end = data.indexOf(",", p2Index);
    sensorData.statusP2 = (end == -1)
      ? data.substring(p2Index + 3)
      : data.substring(p2Index + 3, end);
  }

  // WAKTUP1
  int w1Index = data.indexOf("WP1:");
  if (w1Index != -1) {
    int end = data.indexOf(",", w1Index);
    sensorData.waktuP1 = (end == -1)
      ? data.substring(w1Index + 4).toFloat()
      : data.substring(w1Index + 4, end).toFloat();
  }

  // WAKTUP2
  int w2Index = data.indexOf("WP2:");
  if (w2Index != -1) {
    int end = data.indexOf(",", w2Index);
    sensorData.waktuP2 = (end == -1)
      ? data.substring(w2Index + 4).toFloat()
      : data.substring(w2Index + 4, end).toFloat();
  }

  // OKA
  int OKAIndex = data.indexOf("OKA:");
  if (OKAIndex != -1) {
    int end = data.indexOf(",", OKAIndex);
    sensorData.KualitasAirOut = (end == -1)
      ? data.substring(OKAIndex + 4).toFloat()
      : data.substring(OKAIndex + 4, end).toFloat();
  }

  // OP1
  int OP1Index = data.indexOf("OP1:");
  if (OP1Index != -1) {
    int end = data.indexOf(",", OP1Index);
    sensorData.P1Out = (end == -1)
      ? data.substring(OP1Index + 4).toFloat()
      : data.substring(OP1Index + 4, end).toFloat();
  }

  // OP2
  int OP2Index = data.indexOf("OP2:");
  if (OP2Index != -1) {
    int end = data.indexOf(",", OP2Index);
    sensorData.P2Out = (end == -1)
      ? data.substring(OP2Index + 4).toFloat()
      : data.substring(OP2Index + 4, end).toFloat();
  }

  // valid karena minimal 1 berhasil
  sensorData.dataValid = true;
  sensorData.dataCount++;
  return true;
}

void checkArduinoConnection() {
  if (millis() - systemStatus.lastDataReceived > DATA_TIMEOUT && systemStatus.arduinoConnected) {
    Serial.println("\n⚠ ARDUINO CONNECTION TIMEOUT!");
    systemStatus.arduinoConnected = false;
    sensorData.dataValid = false;
  }
}

void firebase() {
  if (Firebase.ready()) {
    Serial.println("FIREBASE IS READY!");

    if (Firebase.RTDB.setFloat(&firebaseData, "/SensorData/suhuAir", sensorData.temperature))
      Serial.println("suhuAir updated");

    Firebase.RTDB.setInt(&firebaseData, "/SensorData/PPM", sensorData.tds);
    Serial.println("PPM updated");

    if (Firebase.RTDB.setFloat(&firebaseData, "/SensorData/pH", sensorData.pH))
      Serial.println("pH updated");

    if (sensorData.KualitasAir != "")
      Firebase.RTDB.setString(&firebaseData, "/SensorData/Status", sensorData.KualitasAir);
      Serial.println("Status updated");

    if (sensorData.statusP1 != "")
      Firebase.RTDB.setString(&firebaseData, "/SensorData/statusP1", sensorData.statusP1);
      Serial.println("statusp1 updated");

    if (sensorData.statusP2 != "")
      Firebase.RTDB.setString(&firebaseData, "/SensorData/statusP2", sensorData.statusP2);
      Serial.println("statusp2 updated");

    if (sensorData.waktuP1 == 2000)
    sensorData.waktuP1 = 2.00;
    else if (sensorData.waktuP1 == 5000)
    sensorData.waktuP1 = 5.00;

    if (Firebase.RTDB.setFloat(&firebaseData, "/SensorData/waktuP1", sensorData.waktuP1))
      Serial.println("waktup1 updated");

    if (sensorData.waktuP2 == 2000)
    sensorData.waktuP2 = 2.00;
    else if (sensorData.waktuP2 == 5000)
    sensorData.waktuP2 = 5.00;
      
    if (Firebase.RTDB.setFloat(&firebaseData, "/SensorData/waktuP2", sensorData.waktuP2))
      Serial.println("waktup2 updated");

    if (Firebase.RTDB.setFloat(&firebaseData, "/SensorData/OutputKualitasAir", sensorData.KualitasAirOut))
      Serial.println("OutputKualitasAir updated");
      
    if (Firebase.RTDB.setFloat(&firebaseData, "/SensorData/OutputPompa1Up", sensorData.P1Out))
      Serial.println("OutputPompa1Up updated");

    if (Firebase.RTDB.setFloat(&firebaseData, "/SensorData/OutputPompa2Down", sensorData.P2Out))
      Serial.println("OutputPompa2Down updated");

  } else {
    Serial.println("FIREBASE NOT READY!");
  }
}

void displayStatistics() {
  unsigned long uptime = millis() - systemStatus.startTime;
  Serial.println("\n╔════════════════════════════════════╗");
  Serial.printf ("║ Uptime:        %8lu ms       ║\n", uptime);
  Serial.printf ("║ Total Packets: %8d          ║\n", systemStatus.totalPacketsReceived);
  Serial.printf ("║ Valid Data:    %8d          ║\n", sensorData.dataCount);
  Serial.printf ("║ Errors:        %8d          ║\n", systemStatus.errorCount);
  Serial.printf ("║ Arduino: %s                ║\n", systemStatus.arduinoConnected ? "CONNECTED" : "DISCONNECTED");
  Serial.println("╚════════════════════════════════════╝");
}

void updateSystemStatus() {
  systemStatus.uptime = millis() - systemStatus.startTime;
}

void blinkLED(int times, int delayMs) {
  for (int i = 0; i < times; i++) {
    digitalWrite(LED_BUILTIN_PIN, LOW);
    delay(delayMs);
    digitalWrite(LED_BUILTIN_PIN, HIGH);
    if (i < times - 1) delay(delayMs);
  }
}
