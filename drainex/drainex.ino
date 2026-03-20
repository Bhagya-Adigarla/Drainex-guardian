#include <SoftwareSerial.h>  // Talk to ESP-01 WiFi
#include <NewPing.h>          // Ultrasonic sensor

// ── Pin Definitions ────────────────────────
// HC-SR04 Ultrasonic Sensor
#define TRIG_PIN     9   // Arduino pin 9 → HC-SR04 Trig
#define ECHO_PIN    10   // Arduino pin 10 → HC-SR04 Echo
#define MAX_DIST   200   // Max range 200 cm

// YF-S201 Flow Sensor
#define FLOW_PIN     2   // Must use pin 2 or 3 (interrupt pins)

// FC-37 Rain Sensor
#define RAIN_DIG     3   // Digital out of rain sensor
#define RAIN_ANA    A0   // Analog out of rain sensor

// Output Components
#define BUZZER       7   // Buzzer positive pin
#define LED_RED      4   // Red LED (via 220 ohm resistor)
#define LED_YELLOW   5   // Yellow LED
#define LED_GREEN    6   // Green LED

// ESP-01 WiFi Module on SoftwareSerial
// Connect ESP-01: RX → pin 12, TX → pin 11
SoftwareSerial esp(11, 12);  // RX=11, TX=12

// ── Your Settings - CHANGE THESE ──────────
const char* WIFI_SSID  = "YOUR_WIFI_NAME";      // Your WiFi name
const char* WIFI_PASS  = "YOUR_WIFI_PASSWORD";  // Your WiFi password
const char* TS_WRITE  = "YOUR_WRITE_API_KEY";  // ThingSpeak Write Key

// ── Alert Thresholds (in cm) ───────────────
#define DRAIN_DEPTH   100.0  // Total depth of your drain
#define LVL_WARNING    30.0  // Water above 30cm = Warning
#define LVL_CRITICAL   50.0  // Water above 50cm = Critical
#define LVL_EMERGENCY  70.0  // Water above 70cm = Emergency
#define FLOW_LOW        1.5  // Flow below 1.5 L/min = possible blockage

// ── Sensor Variables ──────────────────────
float waterDepth  = 0;   // Water depth in cm
float waterPct    = 0;   // Water fill percent
float flowRate    = 0;   // Flow rate L/min
bool  rainDetected = false;
int   alertLevel  = 0;   // 0=Normal 1=Warn 2=Critical 3=Emergency
bool  blockage    = false;

// Flow sensor pulse counter
// 'volatile' needed because it's changed in interrupt
volatile unsigned long pulseCount = 0;

// Timing
unsigned long lastFlowCalc  = 0;
unsigned long lastCloudSend = 0;

// NewPing object for HC-SR04
NewPing sonar(TRIG_PIN, ECHO_PIN, MAX_DIST);

// ── Flow Sensor Interrupt ─────────────────
// This function runs every time flow sensor pulses
void flowPulse() {
  pulseCount++;  // Count each pulse
}

// ── SETUP (runs once at start) ────────────
void setup() {
  // Start Serial for debugging (open Serial Monitor)
  Serial.begin(9600);
  Serial.println("DrainEx Guardian Starting...");

  // Start ESP-01 communication
  esp.begin(115200);

  // Set pin modes
  pinMode(FLOW_PIN,   INPUT_PULLUP);  // Flow sensor input
  pinMode(RAIN_DIG,  INPUT);          // Rain sensor digital
  pinMode(BUZZER,    OUTPUT);         // Buzzer output
  pinMode(LED_RED,   OUTPUT);         // Red LED
  pinMode(LED_YELLOW,OUTPUT);         // Yellow LED
  pinMode(LED_GREEN, OUTPUT);         // Green LED

  // Attach interrupt to flow sensor pin
  // FALLING = trigger when signal goes HIGH to LOW
  attachInterrupt(digitalPinToInterrupt(FLOW_PIN), flowPulse, FALLING);

  // Boot LED blink test
  bootLEDs();

  // Connect to WiFi
  connectWiFi();

  Serial.println("Setup complete. Monitoring started.");
  setLED("green");  // Green = system OK
}

// ── LOOP (runs forever) ───────────────────
void loop() {
  unsigned long now = millis();  // Current time in ms

  // Read all sensors every loop
  readSensors(now);

  // Figure out what alert level we are at
  checkAlertLevel();

  // Update LEDs and buzzer
  updateOutputs();

  // Send data to ThingSpeak every 20 seconds
  if (now - lastCloudSend >= 20000) {
    lastCloudSend = now;
    sendToThingSpeak();
  }

  // Print status to Serial Monitor
  printStatus();

  delay(1000);  // Wait 1 second between readings
}

// ── READ ALL SENSORS ──────────────────────
void readSensors(unsigned long now) {

  // 1. HC-SR04 - Measure water depth
  unsigned int dist = sonar.ping_cm();  // Distance from sensor to water (cm)
  if (dist > 0) {
    // Sensor is at top, water rises from bottom
    // So: actual depth = drain depth - distance to water
    waterDepth = DRAIN_DEPTH - dist;
    waterDepth = constrain(waterDepth, 0, DRAIN_DEPTH);
    waterPct   = (waterDepth / DRAIN_DEPTH) * 100.0;
  }

  // 2. YF-S201 - Calculate flow rate
  // Count pulses for 1 second, then calculate L/min
  if (now - lastFlowCalc >= 1000) {
    noInterrupts();          // Pause interrupts while reading
    unsigned long p = pulseCount;
    pulseCount = 0;
    interrupts();            // Resume interrupts

    // YF-S201: 7.5 pulses per second = 1 L/min
    flowRate = (float)p / 7.5;
    lastFlowCalc = now;
  }

  // 3. FC-37 Rain Sensor
  // Digital pin is LOW when rain detected
  rainDetected = (digitalRead(RAIN_DIG) == LOW);

  // 4. Blockage detection logic
  // If water is high but flow is very low = something blocking
  blockage = (waterDepth > 20 && flowRate < FLOW_LOW);
}

// ── CHECK ALERT LEVEL ─────────────────────
void checkAlertLevel() {
  if (waterDepth > LVL_EMERGENCY) {
    alertLevel = 3;  // EMERGENCY - overflow coming!
  }
  else if (waterDepth > LVL_CRITICAL || blockage) {
    alertLevel = 2;  // CRITICAL
  }
  else if (waterDepth > LVL_WARNING) {
    alertLevel = 1;  // WARNING
  }
  else {
    alertLevel = 0;  // NORMAL - all good
  }
}

// ── UPDATE LEDs AND BUZZER ────────────────
void updateOutputs() {
  switch (alertLevel) {
    case 0:  // Normal
      setLED("green");
      digitalWrite(BUZZER, LOW);
      break;

    case 1:  // Warning
      setLED("yellow");
      digitalWrite(BUZZER, LOW);
      break;

    case 2:  // Critical - 3 beeps
      setLED("red");
      beep(3, 200);
      break;

    case 3:  // Emergency - fast beeps
      setLED("red");
      beep(5, 100);
      break;
  }
}

// ── LED CONTROL ───────────────────────────
void setLED(String color) {
  digitalWrite(LED_RED,    LOW);
  digitalWrite(LED_YELLOW, LOW);
  digitalWrite(LED_GREEN,  LOW);

  if (color == "red")    digitalWrite(LED_RED,    HIGH);
  if (color == "yellow") digitalWrite(LED_YELLOW, HIGH);
  if (color == "green")  digitalWrite(LED_GREEN,  HIGH);
}

// ── BUZZER BEEP ───────────────────────────
void beep(int times, int ms) {
  for (int i = 0; i < times; i++) {
    digitalWrite(BUZZER, HIGH);  delay(ms);
    digitalWrite(BUZZER, LOW);   delay(ms/2);
  }
}

// ── BOOT LED TEST ─────────────────────────
void bootLEDs() {
  for (int i=0; i<3; i++) {
    setLED("red");    delay(200);
    setLED("yellow"); delay(200);
    setLED("green");  delay(200);
  }
}

// ── WIFI CONNECT ──────────────────────────
void connectWiFi() {
  Serial.print("Connecting to WiFi: ");
  Serial.println(WIFI_SSID);

  sendAT("AT", 1000);                  // Test ESP-01
  sendAT("AT+CWMODE=1", 1000);          // Station mode

  String cmd = String("AT+CWJAP=\"") +
               WIFI_SSID + "\",\"" +
               WIFI_PASS + "\"";
  sendAT(cmd, 8000);                     // Connect to WiFi

  Serial.println("WiFi connected!");
}

// ── SEND DATA TO THINGSPEAK ───────────────
void sendToThingSpeak() {
  Serial.println("Sending to ThingSpeak...");

  // Build the data string
  // field1=water depth, field2=percent, field3=flow
  // field4=rain, field5=alert level, field6=blockage
  String data = "field1=" + String(waterDepth, 1) +
                "&field2=" + String(waterPct, 1) +
                "&field3=" + String(flowRate, 2) +
                "&field4=" + (rainDetected ? "1" : "0") +
                "&field5=" + String(alertLevel) +
                "&field6=" + (blockage ? "1" : "0") +
                "&key="    + TS_WRITE;

  // Connect to ThingSpeak server
  sendAT("AT+CIPSTART=\"TCP\",\"api.thingspeak.com\",80", 5000);

  // Build the HTTP GET request
  String req = "GET /update?" + data +
               " HTTP/1.1\r\nHost: api.thingspeak.com\r\nConnection: close\r\n\r\n";

  // Tell ESP-01 how many bytes to send
  sendAT("AT+CIPSEND=" + String(req.length()), 2000);

  // Send the actual request
  esp.print(req);
  delay(3000);

  // Close connection
  sendAT("AT+CIPCLOSE", 1000);

  Serial.println("ThingSpeak updated!");
}

// ── SEND AT COMMAND TO ESP-01 ─────────────
void sendAT(String cmd, int timeout) {
  esp.println(cmd);    // Send command
  delay(timeout);      // Wait for response
  while (esp.available()) {
    Serial.write(esp.read());  // Print response to Serial Monitor
  }
}

// ── PRINT STATUS TO SERIAL MONITOR ───────
void printStatus() {
  String aText[] = {"NORMAL", "WARNING", "CRITICAL", "EMERGENCY"};
  Serial.println("--- DrainEx Status ---");
  Serial.print("Water Depth : "); Serial.print(waterDepth); Serial.println(" cm");
  Serial.print("Fill Level  : "); Serial.print(waterPct);   Serial.println("%");
  Serial.print("Flow Rate   : "); Serial.print(flowRate);   Serial.println(" L/min");
  Serial.print("Rain        : "); Serial.println(rainDetected ? "YES" : "No");
  Serial.print("Blockage    : "); Serial.println(blockage    ? "YES!" : "No");
  Serial.print("Alert Level : "); Serial.println(aText[alertLevel]);
  Serial.println("----------------------");
}
