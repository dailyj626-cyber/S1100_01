// PROBO Arduino board: LEDs A0/A1/A4, vibration motor output A2, microphone A3.
const byte LED_PINS[] = {A0, A1, A4};
const byte MICROPHONE_PIN = A3;
const byte VIBRATION_MOTOR_PIN = A2; // PROBO board motor control: A2 (PIN 16).

// Provisional ADC equivalents, assuming 70 dBA corresponds to micPeak 90.
// Calibrate these three raw values against a sound level meter for this sensor.
// The analog microphone output is not an actual dBA measurement.
const int MIC_RAW_AT_A1_TEACHER = 18;    // Slightly raised from the previous value of 16.
const int MIC_RAW_AT_A1_DISCUSSION = 24; // Allow more room noise during discussion/presentations.
const int MIC_RAW_AT_65_DBA = 51;
const int MIC_RAW_AT_70_DBA = 90;

const unsigned long MIC_SAMPLE_WINDOW_MS = 40;
const unsigned long A1_VISIBLE_HOLD_MS = 1000;
const unsigned long HIGH_SOUND_HOLD_MS = 3000;
const unsigned long A4_TEST_INPUT_MS = HIGH_SOUND_HOLD_MS + 500;
const unsigned long QUIET_RELEASE_HOLD_MS = 5000;
const unsigned long TEST_DURATION_MS = 5000;
const unsigned long SERIAL_REPORT_INTERVAL_MS = 200;
const int MIC_DISPLAY_MAX = 400;

bool highCandidate = false;
bool a4Active = false;
bool quietTracking = false;
bool a1Latched = false;
bool discussionMode = false;
unsigned long highStartedAt = 0;
unsigned long quietStartedAt = 0;
unsigned long lastA1DetectionAt = 0;
unsigned long lastReportAt = 0;

bool testRequested = false;
unsigned long testStartedAt = 0;
bool a4TestRequested = false;
bool a4TestSession = false;
unsigned long a4TestStartedAt = 0;
char commandBuffer[12];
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
      } else if (strcmp(commandBuffer, "A4TEST") == 0) {
        if (!a4Active && !a4TestSession) {
          a4TestStartedAt = millis();
          a4TestRequested = true;
          a4TestSession = true;
          highCandidate = false;
        }
      } else if (strcmp(commandBuffer, "STOP") == 0) {
        testRequested = false;
        a4TestRequested = false;
      } else if (strcmp(commandBuffer, "RESET") == 0) {
        soundEvents = 0;
        warnings = 0;
        penalties = 0;
      } else if (strcmp(commandBuffer, "TEACH") == 0) {
        discussionMode = false;
      } else if (strcmp(commandBuffer, "DISCUSS") == 0) {
        discussionMode = true;
      }
      commandLength = 0;
    } else if (commandLength < sizeof(commandBuffer) - 1) {
      commandBuffer[commandLength++] = incoming;
    } else {
      commandLength = 0;
    }
  }
}

void reportStatus(int micPeak, byte zone, bool highPending, bool testMode, bool a4Test, bool a4TestInput) {
  const int micPercent = constrain((micPeak * 100L) / MIC_DISPLAY_MAX, 0, 100);
  Serial.print(F("{\"micPeak\":"));
  Serial.print(micPeak);
  Serial.print(F(",\"micPercent\":"));
  Serial.print(micPercent);
  Serial.print(F(",\"zone\":"));
  Serial.print(zone);
  Serial.print(F(",\"activity\":"));
  Serial.print(discussionMode ? 1 : 0);
  Serial.print(F(",\"a1Threshold\":"));
  Serial.print(discussionMode ? MIC_RAW_AT_A1_DISCUSSION : MIC_RAW_AT_A1_TEACHER);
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
  Serial.print(F(",\"a4Test\":"));
  Serial.print(a4Test ? F("true") : F("false"));
  Serial.print(F(",\"a4TestInput\":"));
  Serial.print(a4TestInput ? F("true") : F("false"));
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
  const bool a4TestInput = a4TestRequested && (unsigned long)(now - a4TestStartedAt) < A4_TEST_INPUT_MS;
  if (testRequested && !testMode) testRequested = false;
  if (a4TestRequested && !a4TestInput) a4TestRequested = false;
  const int decisionPeak = a4TestInput ? MIC_RAW_AT_70_DBA : micPeak;

  const int a1Threshold = discussionMode ? MIC_RAW_AT_A1_DISCUSSION : MIC_RAW_AT_A1_TEACHER;
  if (decisionPeak >= a1Threshold) {
    a1Latched = true;
    lastA1DetectionAt = now;
  } else if (a1Latched && now - lastA1DetectionAt >= A1_VISIBLE_HOLD_MS) {
    a1Latched = false;
  }

  if (!a4Active) {
    if (decisionPeak >= MIC_RAW_AT_70_DBA) {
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
  } else if (decisionPeak <= MIC_RAW_AT_65_DBA) {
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
  if (a4TestSession && !a4Active && !a4TestRequested) a4TestSession = false;

  const byte zone = a4Active ? 4 : (a1Latched ? 1 : 0);
  setOutputs(zone, testMode);

  if (now - lastReportAt >= SERIAL_REPORT_INTERVAL_MS) {
    lastReportAt = now;
    reportStatus(micPeak, zone, highCandidate, testMode, a4TestSession, a4TestInput);
  }
}
