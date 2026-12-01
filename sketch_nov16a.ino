/*
 * SPACIUM-G SEVENGER (SGS-01)
 * ESP32 + L298N + MULTI-SENSOR + BLYNK + TELEGRAM + MQTT WEB DASHBOARD
 *
 * BLYNK:
 * V0 = Maju | V1 = Mundur | V2 = Kiri | V3 = Kanan | V4 = Status Gerakan
 * V5 = Api  | V6 = Suhu   | V7 = Kelembapan | V8 = Gas | V9 = Jarak | V10 = Buzzer
 *
 * MQTT:
 * Broker : broker.emqx.io (Port 1883)
 * Topic  : untidar/ti24/sgs01/telemetry & untidar/ti24/sgs01/status
 */

#define BLYNK_TEMPLATE_ID "TMPL6d3fT1-Ug"
#define BLYNK_TEMPLATE_NAME "Spacium-G Sevenger"
#define BLYNK_AUTH_TOKEN "Xy3HQ93z0bAtB7u7nyo366IPVWJfQV2R"
#define BLYNK_PRINT Serial

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <BlynkSimpleEsp32.h>
#include <PubSubClient.h>
#include <DHT.h>

// ================= WIFI =================
char ssid[] = "12345";
char pass[] = "1sampai8";

// ================= MQTT =================
const char* MQTT_BROKER          = "broker.emqx.io";
const int   MQTT_PORT            = 1883;
const char* TOPIC_TELEMETRY      = "untidar/ti24/sgs01/telemetry";
const char* TOPIC_STATUS         = "untidar/ti24/sgs01/status";

// ================= TELEGRAM =================
const char* TELEGRAM_BOT_TOKEN = "8904778379:AAEpIKZjPLxDQxffkR-JlX0mDiz4uOMMXx0";

const char* CHAT_IDS[] = {
  "5013415503",
  "8479006849"
};

const uint8_t JUMLAH_CHAT_ID = sizeof(CHAT_IDS) / sizeof(CHAT_IDS[0]);

// ================= PIN MOTOR L298N =================
#define IN1 26
#define IN2 25
#define IN3 32
#define IN4 33

// ================= PIN SENSOR =================
#define FLAME_PIN  35
#define BUZZER_PIN 23
#define DHTPIN     4
#define DHTTYPE    DHT22
#define MQ2_PIN    34
#define TRIG_PIN   5
#define ECHO_PIN   18
#define LED_PIN    2

// Ambang batas gas MQ-2 (sesuaikan saat kalibrasi)
#define GAS_THRESHOLD 1800

// ================= OBJEK =================
DHT dht(DHTPIN, DHTTYPE);
WiFiClient wifiClientMQTT;
PubSubClient mqttClient(wifiClientMQTT);

// ================= DATA ROBOT =================
bool btnMaju = false;
bool btnMundur = false;
bool btnKiri = false;
bool btnKanan = false;

String statusGerak = "STOP";

// ================= DATA SENSOR =================
bool adaApi = false;
bool statusBuzzer = false;

float suhu = NAN;
float kelembapan = NAN;

int nilaiGas = 0;
int jarakCM = -1;

bool statusApiSebelumnya = false;
bool statusGasSebelumnya = false;

unsigned long waktuBacaTerakhir = 0;
const unsigned long INTERVAL_SENSOR = 2000;

unsigned long waktuCobaBlynk = 0;
unsigned long waktuCobaWiFi = 0;
unsigned long waktuCobaMQTT = 0;

bool blynkSebelumnya = false;

// ================= PUBLISH DATA KE MQTT =================

void kirimDataMQTT() {
  if (!mqttClient.connected()) return;

  String statusSistem = "NORMAL";
  if (adaApi) {
    statusSistem = "KEBAKARAN";
  } else if (nilaiGas >= GAS_THRESHOLD || (!isnan(suhu) && suhu > 38.0)) {
    statusSistem = "WASPADA";
  }

  String json = "{";
  json += "\"api\":";
  json += adaApi ? "true" : "false";

  json += ",\"suhu\":";
  json += isnan(suhu) ? "null" : String(suhu, 1);

  json += ",\"kelembapan\":";
  json += isnan(kelembapan) ? "null" : String(kelembapan, 1);

  json += ",\"gas\":";
  json += String(nilaiGas);

  json += ",\"jarak\":";
  json += String(jarakCM);

  json += ",\"buzzer\":";
  json += statusBuzzer ? "true" : "false";

  json += ",\"gerak\":\"";
  json += statusGerak;
  json += "\"";

  json += ",\"blynk\":";
  json += Blynk.connected() ? "true" : "false";

  json += ",\"status\":\"";
  json += statusSistem;
  json += "\"}";

  mqttClient.publish(TOPIC_TELEMETRY, json.c_str());
}

// ================= MOTOR =================

void maju() {
  digitalWrite(IN1, HIGH);
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW);
  digitalWrite(IN4, HIGH);
}

void mundur() {
  digitalWrite(IN1, LOW);
  digitalWrite(IN2, HIGH);
  digitalWrite(IN3, HIGH);
  digitalWrite(IN4, LOW);
}

void belokKanan() {
  digitalWrite(IN1, LOW);
  digitalWrite(IN2, HIGH);
  digitalWrite(IN3, LOW);
  digitalWrite(IN4, HIGH);
}

void belokKiri() {
  digitalWrite(IN1, HIGH);
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, HIGH);
  digitalWrite(IN4, LOW);
}

void stopRobot() {
  digitalWrite(IN1, LOW);
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW);
  digitalWrite(IN4, LOW);
}

void resetTombol() {
  btnMaju = false;
  btnMundur = false;
  btnKiri = false;
  btnKanan = false;
}

void updateGerak() {
  String gerakan = "STOP";

  if (btnMaju) {
    maju();
    gerakan = "MAJU";
  }
  else if (btnMundur) {
    mundur();
    gerakan = "MUNDUR";
  }
  else if (btnKiri) {
    belokKiri();
    gerakan = "BELOK KIRI";
  }
  else if (btnKanan) {
    belokKanan();
    gerakan = "BELOK KANAN";
  }
  else {
    stopRobot();
  }

  if (gerakan != statusGerak) {
    statusGerak = gerakan;

    Serial.print("[ROBOT] ");
    Serial.println(statusGerak);

    if (Blynk.connected()) {
      Blynk.virtualWrite(V4, statusGerak);
    }

    // Langsung perbarui status gerakan di Web Dashboard via MQTT
    kirimDataMQTT();
  }
}

// ================= BLYNK =================

BLYNK_WRITE(V0) {
  btnMaju = param.asInt();
  updateGerak();
}

BLYNK_WRITE(V1) {
  btnMundur = param.asInt();
  updateGerak();
}

BLYNK_WRITE(V2) {
  btnKiri = param.asInt();
  updateGerak();
}

BLYNK_WRITE(V3) {
  btnKanan = param.asInt();
  updateGerak();
}

BLYNK_CONNECTED() {
  Serial.println("[BLYNK] TERHUBUNG");

  resetTombol();
  stopRobot();
  statusGerak = "STOP";

  Blynk.virtualWrite(V4, "ONLINE - STOP");
  kirimDataMQTT();
}

// ================= TELEGRAM =================

String urlEncode(const String &input) {
  const char *hex = "0123456789ABCDEF";
  String output;

  for (size_t i = 0; i < input.length(); i++) {
    uint8_t c = (uint8_t)input[i];

    if (
      (c >= 'a' && c <= 'z') ||
      (c >= 'A' && c <= 'Z') ||
      (c >= '0' && c <= '9') ||
      c == '-' || c == '_' ||
      c == '.' || c == '~'
    ) {
      output += (char)c;
    }
    else if (c == ' ') {
      output += "%20";
    }
    else {
      output += '%';
      output += hex[(c >> 4) & 0x0F];
      output += hex[c & 0x0F];
    }
  }

  return output;
}

void kirimTelegramSatuChat(const char* chatId, const String &pesan) {
  if (WiFi.status() != WL_CONNECTED) return;

  if (
    String(TELEGRAM_BOT_TOKEN) == "" ||
    String(TELEGRAM_BOT_TOKEN) == "ISI_TOKEN_BOT_TELEGRAM"
  ) {
    return;
  }

  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient https;

  String url = "https://api.telegram.org/bot";
  url += TELEGRAM_BOT_TOKEN;
  url += "/sendMessage?chat_id=";
  url += chatId;
  url += "&text=";
  url += urlEncode(pesan);

  if (https.begin(client, url)) {
    int httpCode = https.GET();
    Serial.print("[TELEGRAM] HTTP: ");
    Serial.println(httpCode);
    https.end();
  }
}

void kirimTelegram(const String &pesan) {
  for (uint8_t i = 0; i < JUMLAH_CHAT_ID; i++) {
    kirimTelegramSatuChat(CHAT_IDS[i], pesan);
  }
}

// ================= SENSOR ULTRASONIC =================

int bacaJarakCM() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);

  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);

  digitalWrite(TRIG_PIN, LOW);

  unsigned long durasi = pulseIn(ECHO_PIN, HIGH, 30000UL);
  if (durasi == 0) return -1;

  return (int)(durasi * 0.0343f / 2.0f);
}

// ================= SENSOR MQ2 =================

int bacaGasMQ2() {
  uint32_t total = 0;
  for (int i = 0; i < 10; i++) {
    total += analogRead(MQ2_PIN);
    delay(2);
  }
  return total / 10;
}

// ================= BACA SEMUA SENSOR =================

void bacaSemuaSensor() {
  // Flame sensor aktif LOW
  adaApi = (digitalRead(FLAME_PIN) == LOW);

  suhu = dht.readTemperature();
  kelembapan = dht.readHumidity();

  nilaiGas = bacaGasMQ2();
  jarakCM = bacaJarakCM();

  // Alarm buzzer hanya saat ada api
  if (adaApi) {
    tone(BUZZER_PIN, 2500);
    digitalWrite(LED_PIN, HIGH);
    statusBuzzer = true;
  }
  else {
    noTone(BUZZER_PIN);
    digitalWrite(LED_PIN, LOW);
    statusBuzzer = false;
  }

  // Kirim data ke Web Dashboard via MQTT
  kirimDataMQTT();

  // Notifikasi Telegram jika status api berubah
  if (adaApi != statusApiSebelumnya) {
    if (adaApi) {
      kirimTelegram("PERINGATAN! Api terdeteksi oleh robot SPACIUM-G SEVENGER.");
    } else {
      kirimTelegram("INFO: Sensor api kembali aman.");
    }
    statusApiSebelumnya = adaApi;
  }

  // Notifikasi Telegram jika status gas berubah
  bool gasTinggi = (nilaiGas >= GAS_THRESHOLD);
  if (gasTinggi != statusGasSebelumnya) {
    if (gasTinggi) {
      kirimTelegram("PERINGATAN! Nilai MQ-2 melewati ambang. ADC: " + String(nilaiGas));
    } else {
      kirimTelegram("INFO: Nilai MQ-2 kembali normal. ADC: " + String(nilaiGas));
    }
    statusGasSebelumnya = gasTinggi;
  }

  // Kirim data ke Blynk
  if (Blynk.connected()) {
    Blynk.virtualWrite(V5, adaApi ? 1 : 0);
    if (!isnan(suhu)) Blynk.virtualWrite(V6, suhu);
    if (!isnan(kelembapan)) Blynk.virtualWrite(V7, kelembapan);
    Blynk.virtualWrite(V8, nilaiGas);
    Blynk.virtualWrite(V9, jarakCM);
    Blynk.virtualWrite(V10, statusBuzzer ? 1 : 0);
  }

  // Serial Monitor
  Serial.println("\n====== DATA SENSOR ======");
  Serial.print("Api        : "); Serial.println(adaApi ? "TERDETEKSI" : "AMAN");
  Serial.print("Suhu       : "); Serial.println(isnan(suhu) ? "GAGAL BACA" : String(suhu, 1) + " C");
  Serial.print("Kelembapan : "); Serial.println(isnan(kelembapan) ? "GAGAL BACA" : String(kelembapan, 1) + " %");
  Serial.print("Gas MQ-2   : "); Serial.println(nilaiGas);
  Serial.print("Jarak      : "); Serial.println(jarakCM < 0 ? "TIMEOUT" : String(jarakCM) + " cm");
  Serial.print("Buzzer     : "); Serial.println(statusBuzzer ? "ON" : "OFF");
  Serial.print("MQTT       : "); Serial.println(mqttClient.connected() ? "TERKIRIM" : "OFFLINE");
  Serial.println("=========================");
}

// ================= KONEKSI MQTT NON-BLOCKING =================

void cobaKonekMQTT() {
  String clientId = "SGS01-ESP32-" + String(random(0xffff), HEX);
  Serial.print("[MQTT] Menghubungkan ke broker...");

  // LWT otomatis mengirim "OFFLINE" ke Web jika robot mati mendadak
  if (mqttClient.connect(clientId.c_str(), TOPIC_STATUS, 1, true, "OFFLINE")) {
    Serial.println(" TERHUBUNG");
    mqttClient.publish(TOPIC_STATUS, "ONLINE", true);
    kirimDataMQTT();
  } else {
    Serial.print(" GAGAL (rc=");
    Serial.print(mqttClient.state());
    Serial.println(")");
  }
}

// ================= SETUP =================

void setup() {
  Serial.begin(115200);

  // Motor
  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT);
  pinMode(IN4, OUTPUT);
  stopRobot();

  // Sensor
  pinMode(FLAME_PIN, INPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(LED_PIN, OUTPUT);

  digitalWrite(LED_PIN, LOW);
  noTone(BUZZER_PIN);

  dht.begin();
  analogReadResolution(12);

  Serial.println("\n=== SPACIUM-G SEVENGER (MQTT + BLYNK) ===");

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, pass);

  Blynk.config(BLYNK_AUTH_TOKEN);
  mqttClient.setServer(MQTT_BROKER, MQTT_PORT);

  bacaSemuaSensor();
  waktuBacaTerakhir = millis();
}

// ================= LOOP =================

void loop() {
  unsigned long sekarang = millis();

  if (WiFi.status() == WL_CONNECTED) {
    Blynk.run();

    // Reconnect Blynk tiap 5 detik jika belum terhubung
    if (!Blynk.connected() && sekarang - waktuCobaBlynk >= 5000) {
      waktuCobaBlynk = sekarang;
      Serial.println("[BLYNK] Mencoba menghubungkan...");
      Blynk.connect(1000);
    }

    // Jalankan & reconnect MQTT tiap 5 detik jika belum terhubung
    if (mqttClient.connected()) {
      mqttClient.loop();
    } else if (sekarang - waktuCobaMQTT >= 5000) {
      waktuCobaMQTT = sekarang;
      cobaKonekMQTT();
    }
  }
  else {
    resetTombol();
    stopRobot();
    statusGerak = "STOP";

    if (sekarang - waktuCobaWiFi >= 10000) {
      waktuCobaWiFi = sekarang;
      Serial.println("[WIFI] Mencoba menghubungkan...");
      WiFi.reconnect();
    }
  }

  // Deteksi putusnya Blynk untuk keamanan motor
  bool blynkSekarang = Blynk.connected();
  if (blynkSebelumnya && !blynkSekarang) {
    resetTombol();
    stopRobot();
    statusGerak = "STOP";
    Serial.println("[BLYNK] TERPUTUS - MOTOR STOP");
    kirimDataMQTT();
  }
  blynkSebelumnya = blynkSekarang;

  // Baca sensor & kirim MQTT setiap 2 detik
  if (sekarang - waktuBacaTerakhir >= INTERVAL_SENSOR) {
    waktuBacaTerakhir = sekarang;
    bacaSemuaSensor();
  }
}