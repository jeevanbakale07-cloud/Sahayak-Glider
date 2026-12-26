#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <DHT.h>
#include <TinyGPSPlus.h>

// -------- WIFI SETTINGS --------
const char* ssid = "SAHAYAK_V1_DASHBOARD";
const char* password = "sahayak123";

// -------- SENSOR PINS --------
#define GPS_RX 26
#define GPS_TX 27

#define DHT_PIN 4
#define DHT_TYPE DHT11

#define MQ_PIN 34
#define MPU_ADDR 0x68

// -------- OBJECTS --------
WebServer server(80);
HardwareSerial GPSserial(2);
TinyGPSPlus gps;
DHT dht(DHT_PIN, DHT_TYPE);

// -------- SENSOR VARIABLES --------

// MPU6500 internal temperature
float mpuTemperature = NAN;
bool mpuTempOK = false;

// DHT11 humidity only
float humidity = NAN;
bool humidityOK = false;

// MQ135
int mqValue = 0;

// MPU accelerometer
int16_t ax = 0, ay = 0, az = 0;

// MPU gyroscope
int16_t gx = 0, gy = 0, gz = 0;

bool mpuOK = false;

unsigned long lastDHT = 0;
unsigned long lastMQ = 0;
unsigned long lastMPU = 0;

// -------- DASHBOARD HTML --------

const char webpage[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>

<meta name="viewport" content="width=device-width, initial-scale=1">

<title>SAHAYAK V1</title>

<style>

body {
  background:#08111f;
  color:white;
  font-family:Arial;
  padding:15px;
  margin:0;
}

h1 {
  text-align:center;
  color:#35d6e6;
}

h2 {
  color:#35d6e6;
  margin-top:25px;
}

.grid {
  display:grid;
  grid-template-columns:repeat(2,1fr);
  gap:12px;
}

.card {
  background:#172840;
  border:1px solid #29435f;
  border-radius:12px;
  padding:15px;
}

.card h3 {
  color:#35d6e6;
  margin-top:0;
}

.value {
  font-size:24px;
  font-weight:bold;
}

p {
  color:#c5d5e8;
}

.status {
  text-align:center;
  background:#172840;
  padding:15px;
  border-radius:12px;
}

@media(max-width:400px) {
  .value {font-size:19px;}
  body {padding:9px;}
}

</style>
</head>

<body>

<h1>SAHAYAK V1</h1>

<p style="text-align:center">
DISASTER MONITORING SYSTEM
</p>

<div class="status">

<h3 id="status">CONNECTING...</h3>
<p id="time">Waiting for sensor data</p>

</div>

<h2>ENVIRONMENTAL MONITORING</h2>

<div class="grid">

<div class="card">
<h3>MPU6500 Temperature</h3>
<div class="value" id="temp">-- °C</div>
<p>Internal sensor</p>
</div>

<div class="card">
<h3>DHT11 Humidity</h3>
<div class="value" id="hum">-- %</div>
</div>

<div class="card">
<h3>MQ-135 Gas</h3>
<div class="value" id="mq">--</div>
<p>Raw ADC value</p>
</div>

<div class="card">
<h3>GPS Satellites</h3>
<div class="value" id="sat">--</div>
<p id="gpsfix">Waiting for GPS</p>
</div>

</div>

<h2>MPU6500 MOTION DATA</h2>

<div class="grid">

<div class="card">

<h3>Accelerometer</h3>

<p>AX: <b id="ax">--</b></p>
<p>AY: <b id="ay">--</b></p>
<p>AZ: <b id="az">--</b></p>

</div>

<div class="card">

<h3>Gyroscope</h3>

<p>GX: <b id="gx">--</b></p>
<p>GY: <b id="gy">--</b></p>
<p>GZ: <b id="gz">--</b></p>

</div>

</div>

<h2>GPS LOCATION</h2>

<div class="card">

<p>Latitude: <b id="lat">--</b></p>
<p>Longitude: <b id="lon">--</b></p>
<p>Altitude: <b id="alt">--</b> m</p>
<p>Speed: <b id="speed">--</b> km/h</p>

</div>

<script>

async function updateData() {

  try {

    const response = await fetch('/api', {
      cache: 'no-store'
    });

    if (!response.ok)
      throw new Error('API error');

    const d = await response.json();

    document.getElementById('status').innerText =
      'SYSTEM ONLINE';

    document.getElementById('time').innerText =
      'Updated: ' + new Date().toLocaleTimeString();

    // MPU6500 TEMPERATURE

    document.getElementById('temp').innerText =
      d.mpuTempOK
      ? d.mpuTemp.toFixed(1) + ' °C'
      : '-- °C';

    // DHT11 HUMIDITY ONLY

    document.getElementById('hum').innerText =
      d.humOK
      ? d.hum.toFixed(1) + ' %'
      : '-- %';

    // MQ135

    document.getElementById('mq').innerText = d.mq;

    // GPS

    document.getElementById('sat').innerText = d.sat;

    document.getElementById('gpsfix').innerText =
      d.fix ? 'GPS FIX ACQUIRED' : 'NO GPS FIX';

    document.getElementById('lat').innerText =
      d.fix ? d.lat.toFixed(6) : '--';

    document.getElementById('lon').innerText =
      d.fix ? d.lon.toFixed(6) : '--';

    document.getElementById('alt').innerText =
      d.alt.toFixed(1);

    document.getElementById('speed').innerText =
      d.speed.toFixed(1);

    // MPU6500 ACCELEROMETER AND GYROSCOPE

    ['ax','ay','az','gx','gy','gz'].forEach(id => {
      document.getElementById(id).innerText = d[id];
    });

  } catch(error) {

    document.getElementById('status').innerText =
      'CONNECTION LOST';

  }

}

updateData();
setInterval(updateData, 1000);

</script>

</body>
</html>
)rawliteral";

// -------- MPU REGISTER READING --------

bool readMPU(uint8_t reg, uint8_t count, uint8_t *data) {

  Wire.beginTransmission(MPU_ADDR);
  Wire.write(reg);

  if (Wire.endTransmission(false) != 0)
    return false;

  if (Wire.requestFrom((uint8_t)MPU_ADDR, count) != count)
    return false;

  for (int i = 0; i < count; i++) {
    data[i] = Wire.read();
  }

  return true;
}

// -------- COMBINE TWO BYTES --------

int16_t combineBytes(uint8_t high, uint8_t low) {

  return (int16_t)(((uint16_t)high << 8) | low);

}

// -------- UPDATE MPU6500 --------

void updateMPU() {

  uint8_t data[14];

  if (!mpuOK) {
    mpuTempOK = false;
    return;
  }

  if (!readMPU(0x3B, 14, data)) {
    mpuTempOK = false;
    return;
  }

  // ACCELEROMETER

  ax = combineBytes(data[0], data[1]);
  ay = combineBytes(data[2], data[3]);
  az = combineBytes(data[4], data[5]);

  // INTERNAL TEMPERATURE REGISTER
  // Temperature bytes: data[6] and data[7]

  int16_t rawTemp = combineBytes(data[6], data[7]);

  // MPU6500 temperature conversion

  mpuTemperature = (rawTemp / 333.87) + 21.0;

  mpuTempOK = true;

  // GYROSCOPE

  gx = combineBytes(data[8], data[9]);
  gy = combineBytes(data[10], data[11]);
  gz = combineBytes(data[12], data[13]);

}

// -------- WEB API --------

void handleAPI() {

  bool fix = gps.location.isValid();

  String json = "{";

  // MPU6500 TEMPERATURE

  json += "\"mpuTempOK\":";
  json += mpuTempOK ? "true" : "false";

  json += ",\"mpuTemp\":";
  json += String(mpuTempOK ? mpuTemperature : 0, 1);

  // DHT11 HUMIDITY ONLY

  json += ",\"humOK\":";
  json += humidityOK ? "true" : "false";

  json += ",\"hum\":";
  json += String(humidityOK ? humidity : 0, 1);

  // MQ135

  json += ",\"mq\":";
  json += String(mqValue);

  // GPS FIX

  json += ",\"fix\":";
  json += fix ? "true" : "false";

  // SATELLITES

  json += ",\"sat\":";
  json += String(gps.satellites.isValid() ?
                 gps.satellites.value() : 0);

  // LATITUDE

  json += ",\"lat\":";
  json += String(fix ? gps.location.lat() : 0, 6);

  // LONGITUDE

  json += ",\"lon\":";
  json += String(fix ? gps.location.lng() : 0, 6);

  // ALTITUDE

  json += ",\"alt\":";
  json += String(gps.altitude.isValid() ?
                 gps.altitude.meters() : 0, 1);

  // SPEED

  json += ",\"speed\":";
  json += String(gps.speed.isValid() ?
                 gps.speed.kmph() : 0, 1);

  // ACCELEROMETER

  json += ",\"ax\":" + String(ax);
  json += ",\"ay\":" + String(ay);
  json += ",\"az\":" + String(az);

  // GYROSCOPE

  json += ",\"gx\":" + String(gx);
  json += ",\"gy\":" + String(gy);
  json += ",\"gz\":" + String(gz);

  json += "}";

  server.send(200, "application/json", json);

}

// -------- SETUP --------

void setup() {

  Serial.begin(115200);
  delay(1000);

  Serial.println();
  Serial.println("SAHAYAK V1 STARTING");

  // I2C

  Wire.begin(21, 22);
  Wire.setClock(100000);

  // GPS

  GPSserial.begin(9600, SERIAL_8N1, GPS_RX, GPS_TX);

  // DHT11

  dht.begin();

  // MQ135 ADC

  analogReadResolution(12);
  analogSetPinAttenuation(MQ_PIN, ADC_11db);

  // MPU6500 INITIALIZATION

  uint8_t who = 0;

  if (readMPU(0x75, 1, &who)) {

    Serial.print("MPU WHO_AM_I: 0x");
    Serial.println(who, HEX);

    Wire.beginTransmission(MPU_ADDR);
    Wire.write(0x6B);
    Wire.write(0x00);

    mpuOK = (Wire.endTransmission() == 0);

  }

  // WIFI ACCESS POINT

  WiFi.mode(WIFI_AP);
  WiFi.setSleep(false);

  delay(300);

  bool apStarted = WiFi.softAP(ssid, password, 6, 0, 4);

  delay(500);

  Serial.println();
  Serial.println("========== WIFI STATUS ==========");

  Serial.print("Access Point: ");
  Serial.println(apStarted ? "STARTED" : "FAILED");

  Serial.print("Wi-Fi Name: ");
  Serial.println(ssid);

  Serial.print("Password: ");
  Serial.println(password);

  Serial.print("IP Address: ");
  Serial.println(WiFi.softAPIP());

  // WEB SERVER

  server.on("/", HTTP_GET, []() {
    server.send_P(200, "text/html", webpage);
  });

  server.on("/api", HTTP_GET, handleAPI);

  server.onNotFound([]() {
    server.send(404, "text/plain", "Page not found");
  });

  server.begin();

  Serial.println("WEB SERVER: STARTED");
  Serial.println("================================");

  // INITIAL READINGS

  humidity = dht.readHumidity();
  humidityOK = !isnan(humidity);

  mqValue = analogRead(MQ_PIN);

  updateMPU();

}

// -------- MAIN LOOP --------

void loop() {

  // GPS DATA READING

  while (GPSserial.available()) {
    gps.encode(GPSserial.read());
  }

  unsigned long now = millis();

  // MPU6500 EVERY 100ms

  if (now - lastMPU >= 100) {

    lastMPU = now;
    updateMPU();

  }

  // DHT11 HUMIDITY EVERY 2 SECONDS

  if (now - lastDHT >= 2000) {

    lastDHT = now;

    humidity = dht.readHumidity();

    humidityOK = !isnan(humidity);

  }

  // MQ135 EVERY 500ms

  if (now - lastMQ >= 500) {

    lastMQ = now;

    mqValue = analogRead(MQ_PIN);

  }

  // WEB SERVER

  server.handleClient();

  // SERIAL MONITOR OUTPUT

  static unsigned long lastPrint = 0;

  if (now - lastPrint >= 2000) {

    lastPrint = now;

    Serial.printf(
      "GPS fix:%d sats:%lu | MPU Temp:%.1f C | DHT Humidity:%.1f %% | MQ135:%d | MPU:%s\n",
      gps.location.isValid(),
      gps.satellites.isValid() ?
        gps.satellites.value() : 0,
      mpuTemperature,
      humidity,
      mqValue,
      mpuOK ? "OK" : "NOT DETECTED"
    );

  }

}
