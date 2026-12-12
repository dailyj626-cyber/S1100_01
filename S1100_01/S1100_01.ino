// PROBO Arduino board: LEDs A0/A1/A4, vibration motor output A2, microphone A3.
const byte LED_PINS[] = {A0, A1, A4};
const byte MICROPHONE_PIN = A3;
const byte VIBRATION_MOTOR_PIN = A2; // PROBO board motor control: A2 (PIN 16).

// Tune these after watching micPeak in the measurement page.
const int MIC_LOUD_THRESHOLD = 90;       // Microphone peak-to-peak ADC value (0-1023).
const int MIC_RELEASE_THRESHOLD = 65;    // Hysteresis prevents rapid LED/motor flicker.
const unsigned long LOUD_HOLD_MS = 1500; // Sound must stay loud this long to activate outputs.
const unsigned long MIC_SAMPLE_WINDOW_MS = 40;
const int MIC_DISPLAY_MAX = 400;         // Maps the relative level meter to 0-100%.
const unsigned long TEST_DURATION_MS = 5000;

bool loudTracking = false;
bool alarmActive = false;
unsigned long loudStartedAt = 0;
bool testRequested = false;
unsigned long testStartedAt = 0;
char commandBuffer[8];
byte commandLength = 0;

int readMicPeakToPeak() {
  const unsigned long startedAt = millis();
  int signalMin = 1023;
  int signalMax = 0;

  while (millis() - startedAt < MIC_SAMPLE_WINDOW_MS) {
    const int sample = analogRead(MICROPHONE_PIN);
    if (sample < signalMin) signalMin = sample;
    if (sample > signalMax) signalMax = sample;
  }

  return signalMax - signalMin;
}

void setAlertOutputs(bool enabled) {
  for (byte i = 0; i < sizeof(LED_PINS) / sizeof(LED_PINS[0]); i++) {
    digitalWrite(LED_PINS[i], enabled ? HIGH : LOW);
  }
  digitalWrite(VIBRATION_MOTOR_PIN, enabled ? HIGH : LOW);
}

void readSerialCommands() {
  while (Serial.available() > 0) {
    const char incoming = Serial.read();
    if (incoming == '\r') continue;

    if (incoming == '\n') {
      commandBuffer[commandLength] = '\0';
      if (strcmp(commandBuffer, "TEST") == 0) {
        testStartedAt = millis();
        testRequested = true;
      } else if (strcmp(commandBuffer, "STOP") == 0) {
        testRequested = false;
      }
      commandLength = 0;
    } else if (commandLength < sizeof(commandBuffer) - 1) {
      commandBuffer[commandLength++] = incoming;
    } else {
      commandLength = 0;
    }
  }
}

void setup() {
  for (byte i = 0; i < sizeof(LED_PINS) / sizeof(LED_PINS[0]); i++) {
    pinMode(LED_PINS[i], OUTPUT);
    digitalWrite(LED_PINS[i], LOW);
  }
  pinMode(VIBRATION_MOTOR_PIN, OUTPUT);
  digitalWrite(VIBRATION_MOTOR_PIN, LOW);
  pinMode(MICROPHONE_PIN, INPUT);

  Serial.begin(9600);
}

void loop() {
  readSerialCommands();
  const int micPeak = readMicPeakToPeak();
  const unsigned long now = millis();
  const bool loud = micPeak >= MIC_LOUD_THRESHOLD;
  const bool testMode = testRequested && (unsigned long)(now - testStartedAt) < TEST_DURATION_MS;
  if (testRequested && !testMode) testRequested = false;

  if (loud) {
    if (!loudTracking) {
      loudTracking = true;
      loudStartedAt = now;
    }
    if (now - loudStartedAt >= LOUD_HOLD_MS) {
      alarmActive = true;
    }
  } else if (micPeak < MIC_RELEASE_THRESHOLD) {
    loudTracking = false;
    alarmActive = false;
  } else if (!alarmActive) {
    // Values between release and trigger thresholds must not accumulate time.
    loudTracking = false;
  }

  const bool outputsActive = alarmActive || testMode;
  setAlertOutputs(outputsActive);

  const int micPercent = constrain((micPeak * 100L) / MIC_DISPLAY_MAX, 0, 100);
  Serial.print(F("{\"micPeak\":"));
  Serial.print(micPeak);
  Serial.print(F(",\"micPercent\":"));
  Serial.print(micPercent);
  Serial.print(F(",\"loud\":"));
  Serial.print(loud ? F("true") : F("false"));
  Serial.print(F(",\"alarm\":"));
  Serial.print(outputsActive ? F("true") : F("false"));
  Serial.print(F(",\"motor\":"));
  Serial.print(outputsActive ? F("true") : F("false"));
  Serial.print(F(",\"test\":"));
  Serial.print(testMode ? F("true") : F("false"));
  Serial.println(F("}"));
}
