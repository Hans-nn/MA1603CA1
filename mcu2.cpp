// Libraryies
#include <Arduino.h>
#include <SoftwareSerial.h>
#include <Wire.h>
#include <I2CKeyPad.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Fonts/FreeSans9pt7b.h>

// Pin Setup
#define RxD 10
#define TxD 9

#define TCA_ADDR 0x70
#define CH_KEYPAD 0
#define CH_OLED 1

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64

#define dirPin 13
#define stepPin 12
#define M0_Pin 6
#define M1_Pin 7
#define en_Pin 8
const int sensorPin = 3;
const int buzzerPin = 4;

// Stepper Motor Variables
const int stepsToOpen = 150;
const int stepDelay = 2500;
#define stepsPerRev 200

// Keypad Variable
I2CKeyPad keypad(0x20);
char keys[] = {'1','2','3','A','4','5','6','B','7','8','9','C','*','0','#','D'};

// UART Variable
char recvChar;
String recvStr;
SoftwareSerial master(RxD, TxD);

// OLED Variables
int currentLevel = 1;
Adafruit_SSD1306 oled(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// Variables
int currentFloorNum = 1;
int targetFloorNum = 1;

// States Variables
bool control_on_off = false;
bool isFloorNumPressed = false;
bool isDoorClosed = false;

// ------------------------------------------- Main -------------------------------------------
void setup()
{
  // Begin Serial
  Serial.begin(9600);

  // UART Pin Setup
  pinMode(RxD, INPUT);
  pinMode(TxD, OUTPUT);
  master.begin(9600);
  recvStr = "";

  // Buzzer Pin Setup
  pinMode(buzzerPin, OUTPUT);

  // Opto Switch Pin Setup
  pinMode(sensorPin, INPUT);

  // Keypad Setup
  Wire.begin();
  select(CH_KEYPAD);
  keypad.begin();
  keypad.loadKeyMap(keys);
  Serial.println("Waiting for keypad input");

  // Stepper Motor Setup
  pinMode(en_Pin, OUTPUT);
  digitalWrite(en_Pin, LOW);
  pinMode(dirPin, OUTPUT);
  pinMode(stepPin, OUTPUT);
  pinMode(M0_Pin, OUTPUT);
  pinMode(M1_Pin, OUTPUT);
  digitalWrite(M0_Pin, LOW);
  digitalWrite(M1_Pin, LOW);

  // OLED Screen Setup
  select(CH_OLED);
  if (!oled.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("OLED init failed");
    while (1);
  }
  oled.setFont(&FreeSans9pt7b);
  oled.setTextColor(SSD1306_WHITE);
  oled.clearDisplay();
  oled.display();
  show_oled("Level 1");
  Serial.println("OLED Level 1");
}

void loop()
{
  recvStr = "";

  // Listen for messages from MCU 1
  if (master.available())
  {
    recvChar = master.read();
    Serial.println(recvChar);

    if (recvChar == 't') {
      control_on_off = false;   // elevator moving
    }
    else if (recvChar == 'f') {
      control_on_off = true;    // elevator stopped / user input allowed
    }
    else if (recvChar == '1' || recvChar == '2') {
      currentFloorNum = recvChar - '0';
      if (targetFloorNum == currentFloorNum) {
        openDoor();
      }
    }
    else if (recvChar == 'o') {
      openDoor();
      isDoorClosed = false;
    }
  }

  // Main control logic
  if (control_on_off == true) {
    show_oled("Floor:", String(currentFloorNum));

    if (keypad.isPressed()) {
      char k = keypad.getChar();

      if (k == '1' || k == '2') {
        targetFloorNum = k - '0';

        Serial.print("Level selected: ");
        Serial.println(targetFloorNum);

        if (currentFloorNum != targetFloorNum) {
          master.write(k);
          isFloorNumPressed = true;
        }
      }
      else if (k == '#' || digitalRead(sensorPin) == HIGH) {
        Serial.println("Door Opening");
        openDoor();
        isDoorClosed = false;
      }
      else if (k == '*' && digitalRead(sensorPin) == LOW) {
        Serial.println("Door Closing");
        closeDoor();
        isDoorClosed = true;
      }
      else if (k == 'A') {
        Serial.println("Alarm triggered");
        tone(buzzerPin, 1000);
        delay(1000);
        noTone(buzzerPin);
      }
      else {
        Serial.println("Invalid function");
      }

      delay(300);
    }
  }

  // Send movement command only after door closed and floor selected
  if (isDoorClosed == true && isFloorNumPressed == true)
  {
    master.write('c');

    if (targetFloorNum > currentFloorNum) {
      show_oled("Going Up");
    }
    else {
      show_oled("Going Down");
    }

    isFloorNumPressed = false;   // reset after sending
  }
}

// ------------------------------------------- Helper Functions -------------------------------------------
void select(uint8_t ch) {
  Wire.end();
  delay(10);
  Wire.begin();
  Wire.setClock(100000);
  Wire.beginTransmission(TCA_ADDR);
  Wire.write(1 << ch);
  Wire.endTransmission();
  delay(50);
}

void openDoor() {
  Serial.println("Opening Door (270 CCW)...");
  digitalWrite(dirPin, LOW);

  for (int i = 0; i < stepsToOpen; i++) {
    digitalWrite(stepPin, HIGH);
    delayMicroseconds(stepDelay);
    digitalWrite(stepPin, LOW);
    delayMicroseconds(stepDelay);
  }
  delay(5000);
}

void closeDoor() {
  Serial.println("Closing Door (0 CW)...");
  digitalWrite(dirPin, HIGH);

  for (int i = 0; i < stepsToOpen; i++) {
    digitalWrite(stepPin, HIGH);
    delayMicroseconds(stepDelay);
    digitalWrite(stepPin, LOW);
    delayMicroseconds(stepDelay);
  }
}

void show_oled(String line1, String line2 = "") {
  select(CH_OLED);
  oled.clearDisplay();
  oled.setFont(&FreeSans9pt7b);
  oled.setTextColor(SSD1306_WHITE);
  oled.setCursor(0, 12);
  oled.println(line1);

  if (line2 != "") {
    oled.setCursor(0, 28);
    oled.println(line2);
  }

  oled.display();
}



