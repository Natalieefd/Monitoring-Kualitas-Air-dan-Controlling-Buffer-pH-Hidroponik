#include <SoftwareSerial.h>
#include <LiquidCrystal_I2C.h>
#include <Wire.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include "GravityTDS.h"
#include <EEPROM.h>

// LCD
LiquidCrystal_I2C lcd(0x27, 16, 2);  // blink mode
bool tampilKualitas = false;
unsigned long lastBlinkTime = 0;
const unsigned long BLINK_INTERVAL = 3000;  // 3 detik bergantian

// Serial komunikasi ke NodeMCU
#define ARDUINO_TX_PIN 2
#define ARDUINO_RX_PIN 3
SoftwareSerial nodeSerial(ARDUINO_RX_PIN, ARDUINO_TX_PIN);

// TDS
#define TDS_SENSOR_PIN A1
float tdsValue = 0;
float tdsVoltage;
float tdsTemp = 25;
GravityTDS gravityTds;

// pH
#define PH_SENSOR_PIN A2
float calibration_value = 21.34 + 1.2;
unsigned long int avgval;
int buffer_arr[10], temp;
float pHValue;

// suhu
#define ONE_WIRE_BUS 4
OneWire oneWire(ONE_WIRE_BUS);
DallasTemperature suhuSensor(&oneWire);
float suhuAir;

// relay
#define RELAY_POMPA1 6
#define RELAY_POMPA2 7

// status pompa
String statusP1 = "OFF";
String statusP2 = "OFF";
unsigned long startPompa1 = 0;
unsigned long startPompa2 = 0;
unsigned long waktuP1 = 0;
unsigned long waktuP2 = 0;

// ===== FUZZY VARIABLE =====
String kualitasAir = "----";
float kualitas, up, down;
float kualitasOut, upOut, downOut;

// waktu
unsigned long lastSendTime = 0;
const unsigned long SEND_INTERVAL = 2000;

void setup() {
  Serial.begin(9600);
  nodeSerial.begin(9600);

  // relay
  pinMode(RELAY_POMPA1, OUTPUT);
  pinMode(RELAY_POMPA2, OUTPUT);

  // sensor
  suhuSensor.begin();

  gravityTds.setPin(TDS_SENSOR_PIN);
  gravityTds.setAref(5.0);  //reference voltage on ADC, default 5.0V on Arduino UNO
  gravityTds.setAdcRange(1024);  //1024 for 10bit ADC;4096 for 12bit ADC
  gravityTds.begin();  //initialization

  // LCD
  lcd.init();
  lcd.begin(16, 2);
  lcd.backlight();

  Serial.println("Sistem siap!");
}

void loop() {
  unsigned long now = millis();

  // baca sensor dan kirim data setiap interval
  if (now - lastSendTime >= SEND_INTERVAL) {
    bacaSensor();
    kirimData();
    lastSendTime = now;
  }

  // cek respon NodeMCU
  if (nodeSerial.available()) {
    String response = nodeSerial.readStringUntil('\n');
    response.trim();
    if (response.length() > 0) {
      Serial.println("<<< NodeMCU: " + response);
    }
  }
}

void bacaSensor() {
  // SENSOR SUHU
  suhuSensor.requestTemperatures();
  float suhuBaca = suhuSensor.getTempCByIndex(0);
  if (suhuBaca == -127.0 || suhuBaca == DEVICE_DISCONNECTED_C) {
    Serial.println("⚠ Error: Sensor suhu gagal baca! Menggunakan suhu default 25°C");
    suhuAir = 25.0;  // Gunakan nilai default netral untuk perhitungan TDS
  } else {
    suhuAir = suhuBaca;
  }

  gravityTds.setTemperature(tdsTemp);  // set the temperature and execute temperature compensation
  gravityTds.update();  //sample and calculate
  tdsValue = gravityTds.getTdsValue();  // then get the value

  if (tdsValue < 0) {
    Serial.println("⚠ WARNING: Pembacaan PPM tidak normal. Cek sensor atau kalibrasi.");
  }

  // SENSOR pH
  // Baca data analog
  for (int i = 0; i < 10; i++) {
    buffer_arr[i] = analogRead(PH_SENSOR_PIN);
    delay(30);
  }

  // Urutkan data (bubble sort)
  for (int i = 0; i < 9; i++) {
    for (int j = i + 1; j < 10; j++) {
      if (buffer_arr[i] > buffer_arr[j]) {
        temp = buffer_arr[i];
        buffer_arr[i] = buffer_arr[j];
        buffer_arr[j] = temp;
      }
    }
  }

  // Ambil rata-rata dari data tengah
  avgval = 0;
  for (int i = 2; i < 8; i++)
    avgval += buffer_arr[i];

  // Konversi ke voltase ESP32
  float volt = (float)avgval * 5.0 / 1023.0 / 6;
  pHValue = -5.70 * volt + calibration_value;

  // FUZZY MAMDANI
  fuzzyLogic(pHValue, tdsValue, kualitas, up, down);

  // OUTPUT DATA LCD
  unsigned long now = millis();
  if (now - lastBlinkTime >= BLINK_INTERVAL) {
    tampilKualitas = !tampilKualitas;
    lastBlinkTime = now;
  }

  lcd.clear();
  if (tampilKualitas) {
    lcd.backlight();
    lcd.setCursor(2, 0);
    lcd.print("Kualitas Air");

    if (kualitasAir == "BURUK" || kualitasAir == "BAIK") {
      lcd.setCursor(5, 1);
      lcd.print(kualitasAir);
    } else {
      lcd.setCursor(3, 1);
      lcd.print(kualitasAir);
    }

  } else {
    lcd.backlight();
    lcd.setCursor(4, 0);
    lcd.print("PH:");
    lcd.print(pHValue, 2);

    if (tdsValue < 1000) {
      lcd.setCursor(4, 1);
      lcd.print(" PPM:");
      lcd.print(tdsValue, 0);
    } else {
      lcd.setCursor(3, 1);
      lcd.print(" PPM:");
      lcd.print(tdsValue, 0);
    }
  }

  // TAMPIL DATA PADA SERIAL
  Serial.print("Data: PPM > ");
  Serial.print(tdsValue, 0);
  Serial.print(" pH > ");
  Serial.print(pHValue, 2);
  Serial.print(" Suhu > ");
  Serial.print(suhuAir, 1);
  Serial.print(" Kualitas > ");
  Serial.print(kualitasAir);
  Serial.print(" Status P1 > ");
  Serial.print(statusP1);
  Serial.print(" Status P2 > ");
  Serial.print(statusP2);
  Serial.print(" Waktu P1 > ");
  Serial.print(waktuP1);
  Serial.print(" Waktu P2 > ");
  Serial.print(waktuP2);
}

void kirimData() {
  String packet = "SUHU:" + String(suhuAir, 1) +
                  ",PPM:" + String(tdsValue, 0) +
                  ",pH:" + String(pHValue, 2) + 
                  ",KA:" + kualitasAir + 
                  ",P1:" + statusP1 + 
                  ",P2:" + statusP2 + 
                  ",WP1:" + String(waktuP1 / 1000.0, 2) + 
                  ",WP2:" + String(waktuP2 / 1000.0, 2) + 
                  ",OKA:" + String(kualitasOut) + 
                  ",OP1:" + String(upOut) + 
                  ",OP2:" + String(downOut) + ";";

  nodeSerial.println(packet);
  Serial.println(">>> Kirim: " + packet);
}

// ===== FUNGI KEANGGOTAAN FUZZY =====
float FKtrapesium(float x, float a, float b, float c, float d) {
  if (x <= a || x >= d) return 0;
  if (x > a && x < b)   return (x - a) / (b - a);
  if (x >= b && x <= c) return 1;
  if (x > c && x < d)   return (d - x) / (d - c);
  return 0;
}

float FKsegitiga(float x, float a, float b, float c) {
  if (x <= a || x >= c) return 0;
  if (x > a && x < b) return (b - x) / (b - a);
  if (x == b) return 1;
  if (x > b && x < c) return (c - x) / (c - b);
  return 0;
}

// defuzzifikasi centroid
float defuzzifikasiCentroid(float mu[], float domain[], int size) {
  float sumNum = 0.0;
  float sumDen = 0.0;

  for (int i = 0; i < size; i++) {
    sumNum += mu[i] * domain[i];
    sumDen += mu[i];
  }

  if (sumDen == 0.0) return 0.0;
  return sumNum / sumDen;
}

// fuzzyLogic
void fuzzyLogic(float varpH, float varTDS, float& kualitasOutputRef, float& upOutputRef, float& downOutputRef) {
  // Fuzzifikasi
  float pH_SA = FKtrapesium(varpH, 0.0, 0.0, 4.0, 5.0);
  float pH_A  = FKsegitiga(varpH, 4.0, 5.5, 6.0);
  float pH_N  = FKsegitiga(varpH, 5.5, 6.5, 7.0);
  float pH_B  = FKsegitiga(varpH, 6.5, 7.5, 8.5);
  float pH_SB = FKtrapesium(varpH, 8.0, 11.0, 14.0, 14.0);

  float ppm_R = FKtrapesium(varTDS, 0.0, 0.0, 200.0, 570.0);
  float ppm_N = FKsegitiga(varTDS, 560.0, 680.0, 840.0);
  float ppm_T = FKtrapesium(varTDS, 830.0, 1100.0, 1400.0, 1400.0);

  // Fuzzy Rule (Implikasi metode MIN)
  float r1 = min(pH_SA, ppm_R); //pH = Sangat Asam, PPM = Rendah Maka Buruk,       Pompa Up Lama,     Pompa Down Mati
  float r2 = min(pH_A, ppm_R);  //pH = Asam,        PPM = Rendah Maka Buruk,       Pompa Up Sebentar, Pompa Down Mati
  float r3 = min(pH_N, ppm_R);  //pH = Normal,      PPM = Rendah Maka Cukup Baik,  Pompa Up Mati,     Pompa Down Mati
  float r4 = min(pH_B, ppm_R);  //pH = Basa,        PPM = Rendah Maka Buruk,       Pompa Up Mati,     Pompa Down Sebentar
  float r5 = min(pH_SB, ppm_R); //pH = Sangat Basa, PPM = Rendah Maka Buruk,       Pompa Up Mati,     Pompa Down Lama
  
  float r6 = min(pH_SA, ppm_N);  //pH = Sangat Asam, PPM = Normal Maka Buruk,      Pompa Up Lama,     Pompa Down Mati
  float r7 = min(pH_A, ppm_N);   //pH = Asam,        PPM = Normal Maka Buruk,      Pompa Up Sebentar, Pompa Down Mati
  float r8 = min(pH_N, ppm_N);   //pH = Normal,      PPM = Normal Maka Baik,       Pompa Up Mati,     Pompa Down Mati
  float r9 = min(pH_B, ppm_N);   //pH = Basa,        PPM = Normal Maka Buruk,      Pompa Up Mati,     Pompa Down Sebentar
  float r10 = min(pH_SB, ppm_N); //pH = Sangat Basa, PPM = Normal Maka Buruk,      Pompa Up Mati,     Pompa Down Lama
  
  float r11 = min(pH_SA, ppm_T); //pH = Sangat Asam, PPM = Tinggi Maka Buruk,      Pompa Up Lama,     Pompa Down Mati
  float r12 = min(pH_A, ppm_T);  //pH = Asam,        PPM = Tinggi Maka Buruk,      Pompa Up Sebentar, Pompa Down Mati
  float r13 = min(pH_N, ppm_T);  //pH = Normal,      PPM = Tinggi Maka Cukup Baik, Pompa Up Mati,     Pompa Down Mati
  float r14 = min(pH_B, ppm_T);  //pH = Basa,        PPM = Tinggi Maka Buruk,      Pompa Up Mati,     Pompa Down Sebentar
  float r15 = min(pH_SB, ppm_T); //pH = Sangat Basa, PPM = Tinggi Maka Buruk,      Pompa Up Mati,     Pompa Down Lama

  //Komposisi Aturan (Agregasi menggunakan metode MAX)
  //Kualitas Air
  float mu_Buruk = max( max( 
                   max( max(r1, r2), max(r4, r5) ), 
                   max( max(r6, r7), max(r9, r10) ) ),
                   max( max(r11, r12), max(r14, r15) ) );
  float mu_CukupBaik = max(r3, r13);
  float mu_Baik = r8;

  //Pompa Up
  float mu_UpMati = max(max(
                    max(max(r3, r4), max(r5, r8)), 
                    max(max(r9, r10), max(r13, r14))), r15);
  float mu_UpSebentar = max(max(r2, r7), r12);
  float mu_UpLama = max(max(r1, r6), r11);

  //Pompa Down
  float mu_DownMati = max(max(
                      max(max(r1, r2), max(r3, r6)), 
                      max(max(r7, r8), max(r11, r12))), r13);
  float mu_DownSebentar = max(max(r4, r9), r14);
  float mu_DownLama = max(max(r5, r10), r15);

  float mu_Kualitas[3] = {mu_Buruk, mu_CukupBaik, mu_Baik};
  float mu_Up[3] = {mu_UpMati, mu_UpSebentar, mu_UpLama};
  float mu_Down[3] = {mu_DownMati, mu_DownSebentar, mu_DownLama};

  // Defuzzifikasi
  float kualitas_domain[3] = {0.0, 1.0, 2.0};
  float up_domain[3] = {0.0, 1.0, 2.0};     // 0=Mati, 1=Sebentar, 2=Laju
  float down_domain[3] = {0.0, 1.0, 2.0};   // 0=Mati, 1=Sebentar, 2=Laju

  kualitasOut = defuzzifikasiCentroid(mu_Kualitas, kualitas_domain, 3);
  upOut       = defuzzifikasiCentroid(mu_Up, up_domain, 3);
  downOut     = defuzzifikasiCentroid(mu_Down, down_domain, 3);

  kualitasOutputRef = kualitasOut;
  upOutputRef = upOut;
  downOutputRef = downOut;

  if (kualitasOut < 0.5) {
    kualitasAir = "BURUK";
  } else if (kualitasOut >= 0.5 && kualitasOut <= 1) {
    kualitasAir = "CUKUP BAIK";
  } else {
    kualitasAir = "BAIK";
  }

  Serial.print("Output Kategori = "); Serial.println(kualitasOut);
  Serial.print("Output Pompa Up = "); Serial.println(upOut);
  Serial.print("Output Pompa Down = "); Serial.println(downOut);

  //Kontrol Pompa Up & Pompa Down
  unsigned long now = millis();

  //Konisi netral
  //Pompa Up mati & Pompa Down mati
  if (upOutputRef < 0.5 && downOutputRef < 0.5) {
    statusP1 = "OFF";
    waktuP1 = 0;
    digitalWrite(RELAY_POMPA1, HIGH);
    statusP2 = "OFF";
    waktuP2 = 0;
    digitalWrite(RELAY_POMPA2, HIGH);
    Serial.println("POMPA 1 MATI & POMPA 2 MATI");
  }
  
  //Kondisi asam
  //Pompa Up nyala sebentar & Pompa Down mati
  if (upOutputRef >= 0.5 && upOutputRef <= 1.5) {
    statusP1 = "ON";
    waktuP1 = 2000;
    startPompa1 = now;
    digitalWrite(RELAY_POMPA1, LOW);
    statusP2 = "OFF";
    waktuP2 = 0;
    digitalWrite(RELAY_POMPA2, HIGH);
    Serial.println("POMPA 1 NYALA 2 DETIK & POMPA 2 MATI");

  //kondisi sangat asam
  //Pompa Up nyala lama & Pompa Down mati
  } else if (upOutputRef >= 1.5) {
    statusP1 = "ON";
    waktuP1 = 5000;
    startPompa1 = now;
    digitalWrite(RELAY_POMPA1, LOW);
    statusP2 = "OFF";
    waktuP2 = 0;
    digitalWrite(RELAY_POMPA2, HIGH);
    Serial.println("POMPA 1 NYALA 5 DETIK & POMPA 2 MATI");
  }

  //kondisi basa
  //Pompa Up mati & Pompa Down nyala sebentar
  if (downOutputRef >= 0.5 && downOutputRef < 1.5) {
    statusP2 = "ON";
    waktuP2 = 2000;
    startPompa2 = now;
    digitalWrite(RELAY_POMPA2, LOW);
    statusP1 = "OFF";
    waktuP1 = 0;
    digitalWrite(RELAY_POMPA1, HIGH);
    Serial.println("POMPA 1 MATI & POMPA 2 NYALA 2 DETIK");

  //kondisi sangat basa
  //Pompa Up mati & Pompa Down nyala Lama
  } else if (downOutputRef >= 1.5) {
    statusP2 = "ON";
    waktuP2 = 5000;
    startPompa2 = now;
    digitalWrite(RELAY_POMPA2, LOW);
    statusP1 = "OFF";
    waktuP1 = 0;
    digitalWrite(RELAY_POMPA1, HIGH);
    Serial.println("POMPA 1 MATI & POMPA 2 NYALA 5 DETIK");
  }
    
  Serial.println("--- End line");
} 