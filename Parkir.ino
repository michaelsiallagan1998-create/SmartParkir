// ======================================
// 0. KONFIGURASI BLYNK, WI-FI, MQTT & NTP
// ======================================
#define BLYNK_TEMPLATE_ID   "TMPL6G_XqqbaG"
#define BLYNK_TEMPLATE_NAME "Projek Parkiran"
#define BLYNK_AUTH_TOKEN    "X6OYCy_jlwRAaORlgswBKbGHD0IMoQY7"

#define BLYNK_PRINT Serial

char ssid[] = "Minta hotspottt";
char pass[] = "passwordnyaa";

const char* mqtt_server    = "broker.emqx.io";
const int   mqtt_port      = 1883;
const char* mqtt_client_id = "ESP32_Parkiran_01";
const char* mqtt_topic_json = "parkiran/esp32/telemetry";

const char* ntpServer1 = "pool.ntp.org";
const char* ntpServer2 = "time.nist.gov";

#include <WiFi.h>
#include <BlynkSimpleEsp32.h>
#include <PubSubClient.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <ESP32Servo.h>
#include <time.h>
#include <ArduinoJson.h>

// ======================================
// 1. KONFIGURASI PIN
// ======================================

#define IR1 13
#define IR2 14
#define IR3 25
#define IR4 26

#define TRIG_A 4
#define ECHO_A 18

#define TRIG_B 19
#define ECHO_B 23

#define SERVO_PIN 15

// 2 LED Hijau & 2 LED Merah (LED Merah A di pin 5 / D5)
#define LED_HIJAU_A 27
#define LED_HIJAU_B 32
#define LED_MERAH_A 5
#define LED_MERAH_B 2

// ======================================
// 2. PEMETAAN VIRTUAL PIN BLYNK
// ======================================
// V0: Slot Kosong (Integer)
// V1: Status Parkir / Slot Terisi (Integer)
// V2: Arah Kendaraan (String: "MASUK" / "KELUAR" / "-")
// V3: Status Portal (String: "TERBUKA" / "TERTUTUP")
// V4: Slot1 (Integer: 1 = Berisi, 0 = Kosong)
// V5: Slot2 (Integer: 1 = Berisi, 0 = Kosong)
// V6: Slot3 (Integer: 1 = Berisi, 0 = Kosong)
// V7: Slot4 (Integer: 1 = Berisi, 0 = Kosong)

#define VPIN_KOSONG          V0
#define VPIN_STATUS_PARKIR   V1
#define VPIN_ARAH_KENDARAAN  V2
#define VPIN_STATUS_PORTAL   V3
#define VPIN_SLOT1           V4
#define VPIN_SLOT2           V5
#define VPIN_SLOT3           V6
#define VPIN_SLOT4           V7

LiquidCrystal_I2C lcd(0x27, 16, 2);
Servo servoGerbang;
BlynkTimer timer;

WiFiClient espClient;
PubSubClient mqttClient(espClient);

// ======================================
// 3. PENGATURAN
// ======================================

const int TOTAL_SLOT = 4;

// IR 2, 3, 4 disamakan mengikuti IR 1 (true = LOW saat ada kendaraan, HIGH saat kosong)
const bool IR1_AKTIF_LOW = true;
const bool IR2_AKTIF_LOW = true;
const bool IR3_AKTIF_LOW = true;
const bool IR4_AKTIF_LOW = true;
const int AMBANG_SENTUH_IR = 1;

// Jarak dekat (2.0 cm - 7.0 cm) agar tidak mudah sensitif ke benda di depan ultrasonik
const float JARAK_MIN_SENTUH_CM = 2.0f;
const float JARAK_MAX_SENTUH_CM = 7.0f;

// Respon cepat: 3 sampel median tanpa delay, langsung aktif pada 1 kali deteksi valid
const int JUMLAH_SAMPEL_US = 3;
const int AMBANG_SENTUH_US = 1;

// Sudut servo
const int SERVO_TUTUP = 0;
const int SERVO_BUKA  = 90;

// Lama palang terbuka sebelum menutup otomatis: 5 detik (5000 ms)
const unsigned long DURASI_BUKA = 5000;

// Jeda setelah palang menutup agar tidak langsung terangkat terus
const unsigned long JEDA_DETEKSI_ULANG_MS = 1200;

// ======================================
// 4. VARIABEL
// ======================================

bool ir1Terisi = false;
bool ir2Terisi = false;
bool ir3Terisi = false;
bool ir4Terisi = false;

int hitungSentuhIR1 = 0;
int hitungSentuhIR2 = 0;
int hitungSentuhIR3 = 0;
int hitungSentuhIR4 = 0;

int jumlahTerisi = 0;
int jumlahKosong = TOTAL_SLOT;

int hitungSentuhA = 0;
int hitungSentuhB = 0;

bool gerbangTerbuka = false;
unsigned long waktuBuka = 0;
unsigned long waktuTutupTerakhir = 0;

bool kondisiA = false;
bool kondisiB = false;

// Menyimpan arah siklus palang yang sedang terbuka: "-", "MASUK", atau "KELUAR"
String arahSiklusAktif = "-";

// Menyimpan arah kendaraan terakhir: "-", "MASUK", atau "KELUAR"
String arahKendaraan = "-";

float jarakA = 999.0f;
float jarakB = 999.0f;

bool ntpTersinkron = false;
unsigned long seqMQTT = 0;
uint64_t waktuKirimTerakhirMs = 0;

void kirimDataMQTT();
void kirimJSONMQTT();

// ======================================
// 5. FUNGSI SERVO ANTI-TERANGKAT SENDIRI
// ======================================

void gerakkanServoKeSudut(int sudut, unsigned long durasiTahanMs = 550) {
  if (!servoGerbang.attached()) {
    servoGerbang.setPeriodHertz(50);
    servoGerbang.attach(SERVO_PIN, 500, 2400);
  }
  servoGerbang.write(sudut);
  delay(durasiTahanMs);
  servoGerbang.detach();
}

// ======================================
// 6. FUNGSI ULTRASONIK (RESPON CEPAT, TANPA DELAY)
// ======================================

float bacaSekaliCM(int trig, int echo) {
  digitalWrite(trig, LOW);
  delayMicroseconds(2);

  digitalWrite(trig, HIGH);
  delayMicroseconds(10);
  digitalWrite(trig, LOW);

  long durasi = pulseIn(echo, HIGH, 12000);
  if (durasi <= 0) {
    return 999.0f;
  }

  float jarak = (durasi * 0.0343f) / 2.0f;
  if (jarak < 2.0f || jarak > 400.0f) {
    return 999.0f;
  }
  return jarak;
}

float bacaMedianCM(int trig, int echo) {
  float data[JUMLAH_SAMPEL_US];

  for (int i = 0; i < JUMLAH_SAMPEL_US; i++) {
    data[i] = bacaSekaliCM(trig, echo);
  }

  for (int i = 0; i < JUMLAH_SAMPEL_US - 1; i++) {
    for (int j = i + 1; j < JUMLAH_SAMPEL_US; j++) {
      if (data[j] < data[i]) {
        float temp = data[i];
        data[i] = data[j];
        data[j] = temp;
      }
    }
  }

  return data[JUMLAH_SAMPEL_US / 2];
}

bool cekUltrasonikSentuh(int trig, int echo, int &counter, float &jarakStabil) {
  jarakStabil = bacaMedianCM(trig, echo);

  bool terdeteksi = (jarakStabil >= JARAK_MIN_SENTUH_CM && jarakStabil <= JARAK_MAX_SENTUH_CM);

  if (terdeteksi) {
    if (counter < AMBANG_SENTUH_US) {
      counter++;
    }
    if (counter >= AMBANG_SENTUH_US) {
      return true;
    }
  } else {
    counter = 0;
  }

  return false;
}

// ======================================
// 7. FUNGSI IR
// ======================================

bool cekIRSentuh(uint8_t pin, bool aktifLow, int &counter, bool &statusSaatIni) {
  int nilaiPin = digitalRead(pin);
  bool tersentuh = aktifLow ? (nilaiPin == LOW) : (nilaiPin == HIGH);

  if (tersentuh) {
    if (counter < AMBANG_SENTUH_IR) {
      counter++;
    }
    if (counter >= AMBANG_SENTUH_IR) {
      statusSaatIni = true;
    }
  } else {
    counter = 0;
    statusSaatIni = false;
  }

  return statusSaatIni;
}

void bacaInfrared() {
  ir1Terisi = cekIRSentuh(IR1, IR1_AKTIF_LOW, hitungSentuhIR1, ir1Terisi);
  ir2Terisi = cekIRSentuh(IR2, IR2_AKTIF_LOW, hitungSentuhIR2, ir2Terisi);
  ir3Terisi = cekIRSentuh(IR3, IR3_AKTIF_LOW, hitungSentuhIR3, ir3Terisi);
  ir4Terisi = cekIRSentuh(IR4, IR4_AKTIF_LOW, hitungSentuhIR4, ir4Terisi);

  jumlahTerisi = (ir1Terisi ? 1 : 0) +
                 (ir2Terisi ? 1 : 0) +
                 (ir3Terisi ? 1 : 0) +
                 (ir4Terisi ? 1 : 0);
  jumlahKosong = TOTAL_SLOT - jumlahTerisi;
}

// ======================================
// 8. KONTROL GERBANG SERVO & 4 LED
// ======================================

void updateIndikatorLED() {
  bool nyalaHijauA = gerbangTerbuka && (arahSiklusAktif == "MASUK");
  bool nyalaMerahB = gerbangTerbuka && (arahSiklusAktif == "MASUK");

  bool nyalaHijauB = gerbangTerbuka && (arahSiklusAktif == "KELUAR");
  bool nyalaMerahA = gerbangTerbuka && (arahSiklusAktif == "KELUAR");

  digitalWrite(LED_HIJAU_A, nyalaHijauA ? HIGH : LOW);
  digitalWrite(LED_HIJAU_B, nyalaHijauB ? HIGH : LOW);
  digitalWrite(LED_MERAH_A, nyalaMerahA ? HIGH : LOW);
  digitalWrite(LED_MERAH_B, nyalaMerahB ? HIGH : LOW);
}

void kirimStatusPortalBlynk() {
  if (Blynk.connected()) {
    Blynk.virtualWrite(VPIN_STATUS_PORTAL, gerbangTerbuka ? "TERBUKA" : "TERTUTUP");
  }
  kirimDataMQTT();
  kirimJSONMQTT();
}

void angkatPalang(const char* arahBaru, const char* pesan) {
  if (gerbangTerbuka) {
    return;
  }

  arahSiklusAktif = arahBaru;
  gerbangTerbuka = true;
  waktuBuka = millis();

  updateIndikatorLED();
  gerakkanServoKeSudut(SERVO_BUKA, 550);
  kirimStatusPortalBlynk();
  Serial.println(pesan);
}

void tutupPalangSekarang(const char* pesan) {
  gerbangTerbuka = false;
  arahSiklusAktif = "-";
  hitungSentuhA = 0;
  hitungSentuhB = 0;
  waktuTutupTerakhir = millis();

  updateIndikatorLED();
  gerakkanServoKeSudut(SERVO_TUTUP, 550);
  kirimStatusPortalBlynk();
  Serial.println(pesan);
}

void kirimArahKendaraanBlynk() {
  if (Blynk.connected()) {
    Blynk.virtualWrite(VPIN_ARAH_KENDARAAN, arahKendaraan);
  }
}

void prosesUltrasonikPalang() {
  if (gerbangTerbuka || (millis() - waktuTutupTerakhir < JEDA_DETEKSI_ULANG_MS)) {
    hitungSentuhA = 0;
    hitungSentuhB = 0;
    return;
  }

  if (kondisiA) {
    arahKendaraan = "MASUK";
    kirimArahKendaraanBlynk();

    if (jumlahKosong > 0) {
      angkatPalang("MASUK", "ULTRASONIK A (MASUK) -> HIJAU A & MERAH B ON, PALANG BUKA (5 DETIK)");
    } else {
      Serial.println("ULTRASONIK A (MASUK) TERDETEKSI - PARKIRAN PENUH!");
    }
  }

  if (kondisiB) {
    arahKendaraan = "KELUAR";
    kirimArahKendaraanBlynk();

    if (jumlahTerisi >= 1) {
      angkatPalang("KELUAR", "ULTRASONIK B (KELUAR) -> HIJAU B & MERAH A ON, PALANG BUKA (5 DETIK)");
    } else {
      Serial.println("ULTRASONIK B (KELUAR) TERDETEKSI - TIDAK ADA KENDARAAN TERPARKIR (ISI:0)!");
    }
  }
}

void kontrolServo() {
  if (gerbangTerbuka && (millis() - waktuBuka >= DURASI_BUKA)) {
    tutupPalangSekarang("JEDA 5 DETIK SELESAI - PALANG TUTUP & SEMUA LED MATI");
  }
}

// ======================================
// 9. TAMPILAN LCD, BLYNK, NTP & MQTT
// ======================================

void initNTP() {
  configTime(0, 0, ntpServer1, ntpServer2);
  struct tm timeinfo;
  int retry = 0;
  while (!getLocalTime(&timeinfo) && retry < 20) {
    delay(500);
    retry++;
  }
  ntpTersinkron = (retry < 20);
  Serial.println(ntpTersinkron ? "NTP TERSINKRON" : "NTP BELUM TERSINKRON");
}

uint64_t getUnixTimestampMs() {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  return (uint64_t)(tv.tv_sec) * 1000ULL + (uint64_t)(tv.tv_usec / 1000ULL);
}

void tampilLCD() {
  lcd.setCursor(0, 0);
  lcd.print("KOSONG:");
  lcd.print(jumlahKosong);
  lcd.print(" ISI:");
  lcd.print(jumlahTerisi);
  lcd.print("   ");

  lcd.setCursor(0, 1);
  if (gerbangTerbuka) {
    lcd.print("GERBANG TERBUKA ");
  } else if (jumlahKosong == 0) {
    lcd.print("PARKIRAN PENUH  ");
  } else {
    lcd.print("PARKIR TERSEDIA ");
  }
}

void kirimDataBlynk() {
  if (!Blynk.connected()) {
    return;
  }

  Blynk.virtualWrite(VPIN_KOSONG, jumlahKosong);
  Blynk.virtualWrite(VPIN_STATUS_PARKIR, jumlahTerisi);

  Blynk.virtualWrite(VPIN_SLOT1, ir1Terisi ? 1 : 0);
  Blynk.virtualWrite(VPIN_SLOT2, ir2Terisi ? 1 : 0);
  Blynk.virtualWrite(VPIN_SLOT3, ir3Terisi ? 1 : 0);
  Blynk.virtualWrite(VPIN_SLOT4, ir4Terisi ? 1 : 0);

  Blynk.virtualWrite(VPIN_ARAH_KENDARAAN, arahKendaraan);
  Blynk.virtualWrite(VPIN_STATUS_PORTAL, gerbangTerbuka ? "TERBUKA" : "TERTUTUP");
}

void cekKoneksiMQTT() {
  if (WiFi.status() != WL_CONNECTED) {
    return;
  }
  if (!mqttClient.connected()) {
    mqttClient.connect(mqtt_client_id);
  }
}

void kirimDataMQTT() {
  if (WiFi.status() != WL_CONNECTED || !mqttClient.connected()) {
    return;
  }

  mqttClient.publish("parkiran/esp32/slot/kosong", String(jumlahKosong).c_str());
  mqttClient.publish("parkiran/esp32/slot/terisi", String(jumlahTerisi).c_str());
  mqttClient.publish("parkiran/esp32/arah", arahKendaraan.c_str());
  mqttClient.publish("parkiran/esp32/portal/status", gerbangTerbuka ? "TERBUKA" : "TERTUTUP");

  mqttClient.publish("parkiran/esp32/slot/1", ir1Terisi ? "1" : "0");
  mqttClient.publish("parkiran/esp32/slot/2", ir2Terisi ? "1" : "0");
  mqttClient.publish("parkiran/esp32/slot/3", ir3Terisi ? "1" : "0");
  mqttClient.publish("parkiran/esp32/slot/4", ir4Terisi ? "1" : "0");
}

void kirimJSONMQTT() {
  if (WiFi.status() != WL_CONNECTED || !mqttClient.connected()) {
    return;
  }

  seqMQTT++;
  uint64_t tsMs = getUnixTimestampMs();
  waktuKirimTerakhirMs = tsMs;

  JsonDocument doc;
  doc["seq"] = seqMQTT;
  doc["device_id"] = mqtt_client_id;
  doc["timestamp_ms"] = tsMs;
  doc["slot_kosong"] = jumlahKosong;
  doc["slot_terisi"] = jumlahTerisi;
  doc["arah"] = arahKendaraan;
  doc["portal"] = gerbangTerbuka ? "TERBUKA" : "TERTUTUP";
  doc["slot_1"] = ir1Terisi ? 1 : 0;
  doc["slot_2"] = ir2Terisi ? 1 : 0;
  doc["slot_3"] = ir3Terisi ? 1 : 0;
  doc["slot_4"] = ir4Terisi ? 1 : 0;

  char payloadJSON[320];
  serializeJson(doc, payloadJSON);

  mqttClient.publish(mqtt_topic_json, payloadJSON);

  Serial.print("[JSON_TX] seq:");
  Serial.print(seqMQTT);
  Serial.print(" timestamp_ms:");
  Serial.print((unsigned long long)tsMs);
  Serial.print(" payload:");
  Serial.println(payloadJSON);
}

void cekKoneksiJaringan() {
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.begin(ssid, pass);
    return;
  }

  if (!ntpTersinkron) {
    initNTP();
  }

  if (!Blynk.connected()) {
    Blynk.connect(2000);
  }

  cekKoneksiMQTT();
}

void cetakSerialMonitor() {
  Serial.print("IR1:");
  Serial.print(ir1Terisi ? "BERISI " : "KOSONG ");
  Serial.print("IR2:");
  Serial.print(ir2Terisi ? "BERISI " : "KOSONG ");
  Serial.print("IR3:");
  Serial.print(ir3Terisi ? "BERISI " : "KOSONG ");
  Serial.print("IR4:");
  Serial.print(ir4Terisi ? "BERISI " : "KOSONG ");
  Serial.print("| KOSONG:");
  Serial.print(jumlahKosong);
  Serial.print(" ISI:");
  Serial.print(jumlahTerisi);
  Serial.print(" ARAH:");
  Serial.print(arahKendaraan);
  Serial.print(" PORTAL:");
  Serial.print(gerbangTerbuka ? "TERBUKA" : "TERTUTUP");
  Serial.print(" | A:");
  Serial.print(kondisiA ? "ON  " : "OFF ");
  Serial.print("(");
  Serial.print(jarakA);
  Serial.print(") B:");
  Serial.print(kondisiB ? "ON  " : "OFF ");
  Serial.print("(");
  Serial.print(jarakB);
  Serial.print(") | TS_MS:");
  Serial.print((unsigned long long)waktuKirimTerakhirMs);
  Serial.print(" | WIFI:");
  Serial.print(WiFi.status() == WL_CONNECTED ? "OK" : "NO");
  Serial.print(" BLYNK:");
  Serial.print(Blynk.connected() ? "OK" : "OFFLINE");
  Serial.print(" MQTT:");
  Serial.println(mqttClient.connected() ? "OK" : "OFFLINE");
}

// ======================================
// 10. SETUP & LOOP
// ======================================

void setup() {
  Serial.begin(115200);

  pinMode(IR1, INPUT_PULLUP);
  pinMode(IR2, INPUT_PULLUP);
  pinMode(IR3, INPUT_PULLUP);
  pinMode(IR4, INPUT_PULLUP);

  pinMode(TRIG_A, OUTPUT);
  pinMode(ECHO_A, INPUT);

  pinMode(TRIG_B, OUTPUT);
  pinMode(ECHO_B, INPUT);

  pinMode(LED_HIJAU_A, OUTPUT);
  pinMode(LED_HIJAU_B, OUTPUT);
  pinMode(LED_MERAH_A, OUTPUT);
  pinMode(LED_MERAH_B, OUTPUT);

  digitalWrite(LED_HIJAU_A, LOW);
  digitalWrite(LED_HIJAU_B, LOW);
  digitalWrite(LED_MERAH_A, LOW);
  digitalWrite(LED_MERAH_B, LOW);

  digitalWrite(TRIG_A, LOW);
  digitalWrite(TRIG_B, LOW);

  Wire.begin(21, 22);
  lcd.init();
  lcd.backlight();
  lcd.clear();

  lcd.setCursor(0, 0);
  lcd.print("SISTEM PARKIR");
  lcd.setCursor(0, 1);
  lcd.print("KONEK WIFI/BLYNK");

  gerakkanServoKeSudut(SERVO_TUTUP, 550);

  mqttClient.setServer(mqtt_server, mqtt_port);

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, pass);
  Blynk.config(BLYNK_AUTH_TOKEN);

  unsigned long mulaiKonek = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - mulaiKonek < 15000) {
    delay(300);
  }
  if (WiFi.status() == WL_CONNECTED) {
    initNTP();
    Blynk.connect(5000);
    cekKoneksiMQTT();
  }

  timer.setInterval(5000L, cekKoneksiJaringan);
  timer.setInterval(1500L, kirimDataBlynk);
  timer.setInterval(2000L, kirimDataMQTT);
  timer.setInterval(2000L, kirimJSONMQTT);
  timer.setInterval(500L, cetakSerialMonitor);

  lcd.clear();
  Serial.println("SISTEM PARKIR + BLYNK + MQTT + NTP JSON AKTIF");
}

void loop() {
  if (WiFi.status() == WL_CONNECTED) {
    Blynk.run();
    if (mqttClient.connected()) {
      mqttClient.loop();
    }
  }
  timer.run();

  bacaInfrared();

  jarakA = 999.0f;
  jarakB = 999.0f;
  kondisiA = cekUltrasonikSentuh(TRIG_A, ECHO_A, hitungSentuhA, jarakA);
  kondisiB = cekUltrasonikSentuh(TRIG_B, ECHO_B, hitungSentuhB, jarakB);

  prosesUltrasonikPalang();
  kontrolServo();
  updateIndikatorLED();
  tampilLCD();
}
