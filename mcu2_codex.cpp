// Simple reference implementation for MCU-2.
// This file stays outside src/ so your current build is untouched.
//
// Keep the UART protocol simple:
// MCU2 -> MCU1 : '1', '2', 'c'
// MCU1 -> MCU2 : '1', '2', 'o'
//
// Simple idea used here:
// - MCU1 sends '1' or '2' when motion starts.
// - MCU2 compares target floor with current floor and shows "Going up" or "Going down".
// - MCU1 sends 'o' when the door should open.
// - MCU2 sends 'c' after the door closes.

#include <Arduino.h>
#include <SoftwareSerial.h>
#include <Wire.h>
#include <I2CKeyPad.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Fonts/FreeSans9pt7b.h>

// -------------------- Pins --------------------
constexpr uint8_t RxD = 10;
constexpr uint8_t TxD = 9;

constexpr uint8_t TCA_ADDR = 0x70;
constexpr uint8_t CH_KEYPAD = 0;
constexpr uint8_t CH_OLED = 1;

constexpr uint8_t SCREEN_WIDTH = 128;
constexpr uint8_t SCREEN_HEIGHT = 64;

constexpr uint8_t dirPin = 13;
constexpr uint8_t stepPin = 12;
constexpr uint8_t M0_Pin = 6;
constexpr uint8_t M1_Pin = 7;
constexpr uint8_t en_Pin = 8;

constexpr uint8_t sensorPin = 3;
constexpr uint8_t buzzerPin = 4;

constexpr int stepsToOpen = 150;
constexpr unsigned int stepDelayUs = 2500;
constexpr unsigned long doorOpenTime = 5000;

// -------------------- Globals --------------------
SoftwareSerial master(RxD, TxD);
I2CKeyPad keypad(0x20);
Adafruit_SSD1306 oled(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

char keys[] = {'1', '2', '3', 'A', '4', '5', '6', 'B', '7', '8', '9', 'C', '*', '0', '#', 'D'};

int currentFloorNum = 1;
int targetFloorNum = 1;

bool isMoving = false;
bool doorClosed = true;
bool requestActive = false;

int doorPositionSteps = 0;
unsigned long doorOpenUntil = 0;

// -------------------- Prototypes --------------------
void handleUart();
void handleKeypad();
void serviceDoorTimer();

void selectMuxChannel(uint8_t ch);

void sendFloorRequest(int floor);
void openOrExtendDoor();
void openDoor();
bool closeDoor();

bool isDoorBlocked();
void pulseStepper();

void showCurrentFloor();
void showMovingText();
void showText(const char *line1);
void playAlarm();

// -------------------- Setup / Loop --------------------
void setup()
{
  Serial.begin(9600);

  pinMode(RxD, INPUT);
  pinMode(TxD, OUTPUT);
  master.begin(9600);

  pinMode(buzzerPin, OUTPUT);
  pinMode(sensorPin, INPUT);

  pinMode(en_Pin, OUTPUT);
  digitalWrite(en_Pin, LOW);
  pinMode(dirPin, OUTPUT);
  pinMode(stepPin, OUTPUT);
  pinMode(M0_Pin, OUTPUT);
  pinMode(M1_Pin, OUTPUT);
  digitalWrite(M0_Pin, LOW);
  digitalWrite(M1_Pin, LOW);

  Wire.begin();

  selectMuxChannel(CH_KEYPAD);
  keypad.begin();
  keypad.loadKeyMap(keys);

  selectMuxChannel(CH_OLED);
  if (!oled.begin(SSD1306_SWITCHCAPVCC, 0x3C))
  {
    Serial.println("OLED init failed");
    while (true)
    {
    }
  }

  oled.setFont(&FreeSans9pt7b);
  oled.setTextColor(SSD1306_WHITE);

  showCurrentFloor();
  Serial.println("MCU2 simple reference ready");
}

void loop()
{
  handleUart();
  handleKeypad();
  serviceDoorTimer();
}

// -------------------- UART --------------------
void handleUart()
{
  while (master.available() > 0)
  {
    char c = master.read();
    Serial.print("MCU2 received: ");
    Serial.println(c);

    if ((c == '1') || (c == '2'))
    {
      // MCU1 sends the target floor when the lift starts moving.
      targetFloorNum = c - '0';

      if (targetFloorNum != currentFloorNum)
      {
        isMoving = true;
        requestActive = true;
        showMovingText();
      }
    }
    else if (c == 'o')
    {
      // If we were moving, 'o' means we arrived and should open the door now.
      if (isMoving)
      {
        isMoving = false;
        currentFloorNum = targetFloorNum;
        requestActive = false;
      }

      openOrExtendDoor();
    }
  }
}

// -------------------- Keypad --------------------
void handleKeypad()
{
  selectMuxChannel(CH_KEYPAD);

  if (!keypad.isPressed())
  {
    return;
  }

  char k = keypad.getChar();

  if (k == 'A')
  {
    playAlarm();
    delay(250);
    return;
  }

  if (isMoving)
  {
    delay(250);
    return;
  }

  if ((k == '1') || (k == '2'))
  {
    int requestedFloor = k - '0';

    if ((requestedFloor != currentFloorNum) && !requestActive)
    {
      sendFloorRequest(requestedFloor);
    }
  }
  else if (k == '#')
  {
    openOrExtendDoor();
  }
  else if (k == '*')
  {
    if (!doorClosed && !isDoorBlocked())
    {
      if (closeDoor())
      {
        doorClosed = true;
        master.write('c');
        showCurrentFloor();
      }
    }
  }

  delay(250);
}

void sendFloorRequest(int floor)
{
  targetFloorNum = floor;
  requestActive = true;
  master.write(static_cast<uint8_t>('0' + floor));

  Serial.print("MCU2 sent floor request ");
  Serial.println(floor);
}

// -------------------- Door --------------------
void openOrExtendDoor()
{
  if (isMoving)
  {
    return;
  }

  if (doorClosed)
  {
    openDoor();
    doorClosed = false;
  }

  // Simple timer: every open request gives another 5 seconds.
  doorOpenUntil = millis() + doorOpenTime;
  showCurrentFloor();
}

void openDoor()
{
  digitalWrite(dirPin, LOW);

  while (doorPositionSteps < stepsToOpen)
  {
    pulseStepper();
    doorPositionSteps++;
  }
}

bool closeDoor()
{
  digitalWrite(dirPin, HIGH);

  while (doorPositionSteps > 0)
  {
    // Simple obstruction rule:
    // if blocked while closing, stop closing and reopen immediately.
    if (isDoorBlocked())
    {
      openDoor();
      doorOpenUntil = millis() + doorOpenTime;
      return false;
    }

    pulseStepper();
    doorPositionSteps--;
  }

  return true;
}

void serviceDoorTimer()
{
  if (isMoving)
  {
    return;
  }

  if (doorClosed)
  {
    return;
  }

  if (isDoorBlocked())
  {
    return;
  }

  if (millis() >= doorOpenUntil)
  {
    if (closeDoor())
    {
      doorClosed = true;
      master.write('c');
      showCurrentFloor();
    }
  }
}

bool isDoorBlocked()
{
  return (digitalRead(sensorPin) == HIGH);
}

void pulseStepper()
{
  digitalWrite(stepPin, HIGH);
  delayMicroseconds(stepDelayUs);
  digitalWrite(stepPin, LOW);
  delayMicroseconds(stepDelayUs);
}

// -------------------- Display / Alarm --------------------
void showCurrentFloor()
{
  if (currentFloorNum == 1)
  {
    showText("Level 1");
  }
  else
  {
    showText("Level 2");
  }
}

void showMovingText()
{
  if (targetFloorNum > currentFloorNum)
  {
    showText("Going up");
  }
  else
  {
    showText("Going down");
  }
}

void showText(const char *line1)
{
  selectMuxChannel(CH_OLED);
  oled.clearDisplay();
  oled.setFont(&FreeSans9pt7b);
  oled.setTextColor(SSD1306_WHITE);
  oled.setCursor(0, 20);
  oled.println(line1);
  oled.display();
}

void playAlarm()
{
  tone(buzzerPin, 1000);
  delay(1000);
  noTone(buzzerPin);
}

// -------------------- I2C Mux --------------------
void selectMuxChannel(uint8_t ch)
{
  Wire.beginTransmission(TCA_ADDR);
  Wire.write(1 << ch);
  Wire.endTransmission();
}
