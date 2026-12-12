// PROBO Arduino board: LEDs A0/A1/A4, vibration motor output A2, microphone A3.
const byte LED_PINS[] = {A0, A1, A4};
const byte MICROPHONE_PIN = A3;
const byte VIBRATION_MOTOR_PIN = A2; // PROBO board motor control: A2 (PIN 16).

// Provisional ADC equivalents, assuming 70 dBA corresponds to micPeak 90.
// Calibrate these three raw values against a sound level meter for this sensor.
// The analog microphone output is not an actual dBA measurement.
const int MIC_RAW_AT_55_DBA = 16;
const int MIC_RAW_AT_65_DBA = 51;
const int MIC_RAW_AT_70_DBA = 90;

const unsigned long MIC_SAMPLE_WINDOW_MS = 40;
const unsigned long HIGH_SOUND_HOLD_MS = 3000;
const unsigned long QUIET_RELEASE_HOLD_MS = 5000;
const unsigned long TEST_DURATION_MS = 5000;
const unsigned long SERIAL_REPORT_INTERVAL_MS = 200;
const int MIC_DISPLAY_MAX = 400;

bool highCandidate = false;
bool a4Active = false;
bool quietTracking = false;
unsigned long highStartedAt = 0;
unsigned long quietStartedAt = 0;
unsigned long lastReportAt = 0;

bool testRequested = false;
unsigned long testStartedAt = 0;
char commandBuffer[8];
byte commandLength = 0;

uint16_t soundEvents = 0;
uint16_t warnings = 0;
uint16_t penalties = 0;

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

void setOutputs(byte zone, bool testMode) {
  const bool allLedsForTest = testMode;
  digitalWrite(LED_PINS[0], allLedsForTest || zone == 0 ? HIGH : LOW);
  digitalWrite(LED_PINS[1], allLedsForTest || zone == 1 ? HIGH : LOW);
  digitalWrite(LED_PINS[2], allLedsForTest || zone == 4 ? HIGH : LOW);
  digitalWrite(VIBRATION_MOTOR_PIN, (a4Active || testMode) ? HIGH : LOW);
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
      } else if (strcmp(commandBuffer, "RESET") == 0) {
        soundEvents = 0;
        warnings = 0;
        penalties = 0;
      }
      commandLength = 0;
    } else if (commandLength < sizeof(commandBuffer) - 1) {
      commandBuffer[commandLength++] = incoming;
    } else {
      commandLength = 0;
    }
  }
}

void reportStatus(int micPeak, byte zone, bool highPending, bool testMode) {
  const int micPercent = constrain((micPeak * 100L) / MIC_DISPLAY_MAX, 0, 100);
  Serial.print(F("{\"micPeak\":"));
  Serial.print(micPeak);
  Serial.print(F(",\"micPercent\":"));
  Serial.print(micPercent);
  Serial.print(F(",\"zone\":"));
  Serial.print(zone);
  Serial.print(F(",\"highPending\":"));
  Serial.print(highPending ? F("true") : F("false"));
  Serial.print(F(",\"a4\":"));
  Serial.print(a4Active ? F("true") : F("false"));
  Serial.print(F(",\"alarm\":"));
  Serial.print(a4Active ? F("true") : F("false"));
  Serial.print(F(",\"motor\":"));
  Serial.print((a4Active || testMode) ? F("true") : F("false"));
  Serial.print(F(",\"test\":"));
  Serial.print(testMode ? F("true") : F("false"));
  Serial.print(F(",\"events\":"));
  Serial.print(soundEvents);
  Serial.print(F(",\"warnings\":"));
  Serial.print(warnings);
  Serial.print(F(",\"penalties\":"));
  Serial.print(penalties);
  Serial.println(F("}"));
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
  const bool testMode = testRequested && (unsigned long)(now - testStartedAt) < TEST_DURATION_MS;
  if (testRequested && !testMode) testRequested = false;

  if (!a4Active) {
    if (micPeak >= MIC_RAW_AT_70_DBA) {
      if (!highCandidate) {
        highCandidate = true;
        highStartedAt = now;
      }
      if (now - highStartedAt >= HIGH_SOUND_HOLD_MS) {
        a4Active = true;
        highCandidate = false;
        soundEvents++;
        if (soundEvents % 3 == 0) {
          warnings++;
          if (warnings % 3 == 0) penalties++;
        }
      }
    } else {
      highCandidate = false;
    }
  } else if (micPeak <= MIC_RAW_AT_65_DBA) {
    if (!quietTracking) {
      quietTracking = true;
      quietStartedAt = now;
    }
    if (now - quietStartedAt >= QUIET_RELEASE_HOLD_MS) {
      a4Active = false;
      quietTracking = false;
    }
  } else {
    quietTracking = false;
  }

  const byte zone = a4Active ? 4 : (micPeak >= MIC_RAW_AT_55_DBA ? 1 : 0);
  setOutputs(zone, testMode);

  if (now - lastReportAt >= SERIAL_REPORT_INTERVAL_MS) {
    lastReportAt = now;
    reportStatus(micPeak, zone, highCandidate, testMode);
  }
}
