
/*
  IoT ROOM OCCUPANCY SYSTEM + ROOMSENSE WEBSITE

  Board: Arduino Nano ESP32

  OUTSIDE PIR = D2
  INSIDE PIR  = D7
  LED         = D5
  DHT11       = D4

  D2 followed by D7 = ENTRY (+1)
  D7 followed by D2 = EXIT  (-1)

  Sends:
  - Occupancy
  - Temperature
  - Humidity
  - Event type

  To the RoomSense Flask API.
*/

#include <WiFi.h>
#include <HTTPClient.h>
#include <DHT.h>

// =============== 1. WIFI SETTINGS ===============

const char* WIFI_SSID = "Dara";
const char* WIFI_PASSWORD = "dara1234";

const char* API_URL =
  "http://172.20.10.5:5000/api/sensors";

const char* API_KEY =
  "RoomSense_Project_2026_Secret";

const unsigned long WIFI_CONNECT_TIMEOUT = 30000;

// =============== 2. HARDWARE PINS ===============

const int OUTSIDE_PIR = D2;
const int INSIDE_PIR = D7;
const int LED_PIN = D5;
const int DHT_PIN = D4;

const int MAX_OCCUPANCY = 10;

int peopleCount = 0;

int previousOutsideState = LOW;
int previousInsideState = LOW;

// =============== 3. DHT11 SETTINGS ===============

#define DHTTYPE DHT11

DHT dht(DHT_PIN, DHTTYPE);

float temperature = NAN;
float humidity = NAN;

// Send an automatic update every 30 seconds.
unsigned long lastPeriodicSend = 0;

const unsigned long SEND_INTERVAL = 30000;

// =============== 4. DIRECTION DETECTION ===============

int sequenceState = 0;

// 0 = waiting for first sensor
// 1 = outside activated first
// 2 = inside activated first

unsigned long sequenceStart = 0;

const unsigned long SEQUENCE_TIMEOUT = 5000;

// =============== 5. LED CONTROL ===============

int blinkCount = 0;

bool ledState = LOW;

unsigned long lastBlinkTime = 0;

const unsigned long BLINK_INTERVAL = 200;

// =============== 6. FUNCTION DECLARATIONS ===============

bool connectWiFi();

void readDHT();

void sendReading(const char* eventName);

void printOccupancy();

void startLED();

void updateLED();

// =============== 7. SETUP ===============

void setup() {

  Serial.begin(115200);

  delay(1000);

  pinMode(OUTSIDE_PIR, INPUT);
  pinMode(INSIDE_PIR, INPUT);
  pinMode(LED_PIN, OUTPUT);

  digitalWrite(LED_PIN, LOW);

  // Start DHT11 sensor.
  dht.begin();

  Serial.println();
  Serial.println("====================================");
  Serial.println("   IOT ROOM OCCUPANCY - ROOMSENSE");
  Serial.println("====================================");

  Serial.println("Outside PIR: D2");
  Serial.println("Inside PIR:  D7");
  Serial.println("LED:         D5");
  Serial.println("DHT11:       D4");

  // Connect to Wi-Fi.
  connectWiFi();

  Serial.println();
  Serial.println("PIR sensors warming up for 60 seconds...");

  delay(60000);

  // Ignore sensor states already HIGH after warm-up.
  previousOutsideState = digitalRead(OUTSIDE_PIR);
  previousInsideState = digitalRead(INSIDE_PIR);

  Serial.println();
  Serial.println("SYSTEM READY");
  Serial.println("Waiting for movement...");

  printOccupancy();

  // Send initial reading.
  sendReading("startup");

  lastPeriodicSend = millis();
}

// =============== 8. MAIN LOOP ===============

void loop() {

  int outsideState = digitalRead(OUTSIDE_PIR);
  int insideState = digitalRead(INSIDE_PIR);

  unsigned long currentTime = millis();

  bool outsideTriggered =
    (outsideState == HIGH &&
     previousOutsideState == LOW);

  bool insideTriggered =
    (insideState == HIGH &&
     previousInsideState == LOW);

  // FIRST SENSOR ACTIVATION
  if (sequenceState == 0) {

    if (outsideTriggered && !insideTriggered) {

      sequenceState = 1;

      sequenceStart = currentTime;

      Serial.println("Outside PIR activated.");
      Serial.println("Waiting for inside PIR...");
    }

    else if (insideTriggered && !outsideTriggered) {

      sequenceState = 2;

      sequenceStart = currentTime;

      Serial.println("Inside PIR activated.");
      Serial.println("Waiting for outside PIR...");
    }
  }

  // ENTRY: OUTSIDE THEN INSIDE
  else if (sequenceState == 1 && insideTriggered) {

    peopleCount++;

    Serial.println();
    Serial.println("ENTRY CONFIRMED!");
    Serial.println("Direction: Outside -> Inside");

    printOccupancy();

    startLED();

    sendReading("entry");

    sequenceState = 0;
  }

  // EXIT: INSIDE THEN OUTSIDE
  else if (sequenceState == 2 && outsideTriggered) {

    if (peopleCount > 0) {

      peopleCount--;

      Serial.println();
      Serial.println("EXIT CONFIRMED!");
      Serial.println("Direction: Inside -> Outside");

      printOccupancy();

      startLED();

      sendReading("exit");

    } else {

      Serial.println("Exit detected, but occupancy is already zero.");
    }

    sequenceState = 0;
  }

  // CANCEL INCOMPLETE SEQUENCE
  if (sequenceState != 0 &&
      currentTime - sequenceStart > SEQUENCE_TIMEOUT) {

    Serial.println("Movement sequence timed out.");
    Serial.println("Occupancy unchanged.");

    sequenceState = 0;
  }

  // SAVE PREVIOUS SENSOR STATES
  previousOutsideState = outsideState;
  previousInsideState = insideState;

  // PERIODIC SENSOR UPDATE
  if (millis() - lastPeriodicSend >= SEND_INTERVAL) {

    Serial.println();
    Serial.println("Sending periodic RoomSense update...");

    sendReading("update");

    lastPeriodicSend = millis();
  }

  updateLED();

  delay(20);
}

// =============== 9. WIFI CONNECTION ===============

bool connectWiFi() {

  if (WiFi.status() == WL_CONNECTED) {
    return true;
  }

  Serial.println();
  Serial.println("Connecting to Wi-Fi...");

  WiFi.mode(WIFI_STA);

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  unsigned long startTime = millis();

  while (WiFi.status() != WL_CONNECTED &&
         millis() - startTime < WIFI_CONNECT_TIMEOUT) {

    delay(1000);

    Serial.print("Wi-Fi status: ");
    Serial.println((int)WiFi.status());
  }

  if (WiFi.status() == WL_CONNECTED) {

    Serial.println("WIFI CONNECTED!");

    Serial.print("ESP32 IP address: ");
    Serial.println(WiFi.localIP());

    return true;
  }

  Serial.println("WIFI CONNECTION FAILED");

  return false;
}

// =============== 10. READ DHT11 ===============

void readDHT() {

  humidity = dht.readHumidity();

  temperature = dht.readTemperature();

  if (isnan(temperature) || isnan(humidity)) {

    Serial.println("DHT11 reading failed!");

    temperature = NAN;
    humidity = NAN;

    return;
  }

  Serial.print("Temperature: ");
  Serial.print(temperature);
  Serial.println(" °C");

  Serial.print("Humidity: ");
  Serial.print(humidity);
  Serial.println(" %");
}

// =============== 11. SEND DATA TO FLASK ===============

void sendReading(const char* eventName) {

  if (!connectWiFi()) {

    Serial.println("Reading not sent: Wi-Fi unavailable.");

    return;
  }

  // Get fresh temperature and humidity readings.
  readDHT();

  WiFiClient client;

  HTTPClient http;

  Serial.println();
  Serial.println("Connecting to RoomSense Flask API...");

  if (!http.begin(client, API_URL)) {

    Serial.println("Could not initialise HTTP connection.");

    return;
  }

  http.setTimeout(5000);

  http.addHeader("Content-Type", "application/json");

  http.addHeader("X-API-Key", API_KEY);

  // Build JSON payload.
  String payload = "{";

  payload += "\"temperature\":";

  if (isnan(temperature)) {
    payload += "null";
  } else {
    payload += String(temperature, 1);
  }

  payload += ",\"humidity\":";

  if (isnan(humidity)) {
    payload += "null";
  } else {
    payload += String(humidity, 1);
  }

  payload += ",\"occupancy\":";

  payload += String(peopleCount);

  payload += ",\"lights\":null";

  payload += ",\"event\":\"";

  payload += eventName;

  payload += "\"}";

  Serial.print("Sending JSON: ");

  Serial.println(payload);

  int responseCode = http.POST(payload);

  if (responseCode > 0) {

    Serial.print("Flask HTTP response: ");

    Serial.println(responseCode);

    String responseBody = http.getString();

    Serial.println("Flask response:");

    Serial.println(responseBody);

    if (responseCode == 201) {

      Serial.println("SUCCESS: RoomSense saved the reading.");

    } else if (responseCode == 401) {

      Serial.println("ERROR: API key rejected.");

    } else if (responseCode == 400) {

      Serial.println("ERROR: Flask rejected the JSON.");

    }

  } else {

    Serial.print("HTTP request failed: ");

    Serial.println(http.errorToString(responseCode));
  }

  http.end();
}

// =============== 12. OCCUPANCY OUTPUT ===============

void printOccupancy() {

  Serial.print("People currently in room: ");

  Serial.print(peopleCount);

  Serial.print(" / ");

  Serial.println(MAX_OCCUPANCY);

  if (peopleCount == MAX_OCCUPANCY) {

    Serial.println("ROOM AT MAXIMUM CAPACITY!");
  }

  if (peopleCount > MAX_OCCUPANCY) {

    Serial.println("WARNING: ROOM CAPACITY EXCEEDED!");
  }

  Serial.println("------------------------------------");
}

// =============== 13. LED FUNCTIONS ===============

void startLED() {

  if (blinkCount == 0) {

    blinkCount = 6;

    ledState = LOW;

    lastBlinkTime = millis();
  }
}

void updateLED() {

  if (blinkCount > 0 &&
      millis() - lastBlinkTime >= BLINK_INTERVAL) {

    lastBlinkTime = millis();

    ledState = !ledState;

    digitalWrite(LED_PIN, ledState);

    blinkCount--;

    if (blinkCount == 0) {

      digitalWrite(LED_PIN, LOW);
    }
  }
}
