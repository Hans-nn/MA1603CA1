// Simple reference implementation for MCU-1.
// This file stays outside src/ so your current build is untouched.
//
// Keep the UART protocol simple:
// MCU2 -> MCU1 : '1', '2', 'c'
// MCU1 -> MCU2 : '1', '2', 'o'
//
// Meaning:
// - MCU2 sends '1' or '2' when the user presses a valid floor button inside the lift.
// - MCU2 sends 'c' when the door is fully closed.
// - MCU1 sends '1' or '2' just before the lift starts moving.
// - MCU1 sends 'o' when the door should open at the current floor.

#include <Arduino.h>
#include <SoftwareSerial.h>

// -------------------- Pins --------------------
constexpr uint8_t RxD = 9;
constexpr uint8_t TxD = 10;

constexpr uint8_t ledPin_1 = 12;
constexpr uint8_t ledPin_2 = 13;

constexpr uint8_t pushButtonPin = 7;
constexpr uint8_t limitSwitchPin = 6;

constexpr uint8_t pin1 = 5;
constexpr uint8_t pin2 = 11;
constexpr uint8_t encoderPinA = 2;
constexpr uint8_t encoderPinB = 3;

// -------------------- Motor values --------------------
constexpr long POS_LEVEL_1 = 0;
constexpr long POS_LEVEL_2 = 1400;
constexpr long RAMP_LIMIT = 350;
constexpr int ARRIVAL_TOLERANCE = 10;
constexpr int SLOW_SPEED = 77;   // about 30%
constexpr int FAST_SPEED = 230;  // about 90%

// -------------------- Globals --------------------
SoftwareSerial slave(RxD, TxD);

volatile long encoder_pos = 0;

int currentFloorNum = 1;
int targetFloorNum = 1;

bool busy = false;
bool doorClosed = true;
bool isMoving = false;
bool requestFromLobby = false;

long targetPos = POS_LEVEL_1;
long startPos = POS_LEVEL_1;

// -------------------- Prototypes --------------------
void handleUart();
void checkLobbyButtons();
void acceptLobbyRequest(int floor);
void acceptCabinRequest(int floor);
void startMoving();
void moveDcMotor();
void finishRequest();

int readLobbyRequest();
long floorToPosition(int floor);
void blinkFloorLed(int floor);

void encoderISR();
void motorClockwise(int power);
void motorCounterClockwise(int power);
void stopMotor();

// -------------------- Setup / Loop --------------------
void setup()
{
  pinMode(ledPin_1, OUTPUT);
  pinMode(ledPin_2, OUTPUT);
  pinMode(pushButtonPin, INPUT);
  pinMode(limitSwitchPin, INPUT);

  pinMode(RxD, INPUT);
  pinMode(TxD, OUTPUT);

  pinMode(encoderPinA, INPUT);
  pinMode(encoderPinB, INPUT);
  pinMode(pin1, OUTPUT);
  pinMode(pin2, OUTPUT);

  Serial.begin(9600);
  slave.begin(9600);
  attachInterrupt(digitalPinToInterrupt(encoderPinA), encoderISR, RISING);

  digitalWrite(ledPin_1, LOW);
  digitalWrite(ledPin_2, LOW);

  Serial.println("MCU1 simple reference ready");
}

void loop()
{
  handleUart();

  if (!busy)
  {
    checkLobbyButtons();
  }

  if (isMoving)
  {
    moveDcMotor();
  }
}

// -------------------- UART --------------------
void handleUart()
{
  while (slave.available() > 0)
  {
    char c = slave.read();
    Serial.print("MCU1 received: ");
    Serial.println(c);

    if (c == 'c')
    {
      // Door is now fully closed.
      doorClosed = true;

      // If we have a pending move request, start moving now.
      if (busy && !isMoving && (targetFloorNum != currentFloorNum))
      {
        startMoving();
      }
      // If we were just waiting for the door cycle to end, the request is done.
      else if (busy && !isMoving && (targetFloorNum == currentFloorNum))
      {
        finishRequest();
      }
    }
    else if ((c == '1') || (c == '2'))
    {
      // Cabin floor request from MCU2.
      if (!busy)
      {
        acceptCabinRequest(c - '0');
      }
    }
  }
}

// -------------------- Request handling --------------------
void checkLobbyButtons()
{
  int requestedFloor = readLobbyRequest();

  if (requestedFloor != 0)
  {
    acceptLobbyRequest(requestedFloor);
  }
}

void acceptLobbyRequest(int floor)
{
  busy = true;
  requestFromLobby = true;
  targetFloorNum = floor;

  // Turn on the hall LED immediately when that floor calls the lift.
  if (floor == 1)
  {
    digitalWrite(ledPin_1, HIGH);
  }
  else
  {
    digitalWrite(ledPin_2, HIGH);
  }

  Serial.print("Lobby request for floor ");
  Serial.println(targetFloorNum);

  if (targetFloorNum == currentFloorNum)
  {
    // Same floor: blink the LED, then ask MCU2 to open the door.
    blinkFloorLed(targetFloorNum);
    slave.write('o');
    doorClosed = false;
  }
  else
  {
    // Different floor: wait for the door to be closed, then move.
    if (doorClosed)
    {
      startMoving();
    }
  }
}

void acceptCabinRequest(int floor)
{
  if (floor == currentFloorNum)
  {
    // Pressing the current floor does nothing.
    return;
  }

  busy = true;
  requestFromLobby = false;
  targetFloorNum = floor;

  Serial.print("Cabin request for floor ");
  Serial.println(targetFloorNum);

  if (doorClosed)
  {
    startMoving();
  }
}

void startMoving()
{
  if (!doorClosed)
  {
    return;
  }

  if (targetFloorNum == currentFloorNum)
  {
    return;
  }

  // Tell MCU2 which floor we are moving to.
  slave.write(static_cast<uint8_t>('0' + targetFloorNum));

  targetPos = floorToPosition(targetFloorNum);
  startPos = encoder_pos;
  isMoving = true;

  Serial.print("MCU1 moving to floor ");
  Serial.println(targetFloorNum);
}

void finishRequest()
{
  busy = false;
  requestFromLobby = false;
  Serial.println("MCU1 request finished");
}

// -------------------- Motor --------------------
void moveDcMotor()
{
  long distanceRemaining = labs(targetPos - encoder_pos);
  long distanceTraveled = labs(encoder_pos - startPos);
  int speed = FAST_SPEED;

  if ((distanceTraveled <= RAMP_LIMIT) || (distanceRemaining <= RAMP_LIMIT))
  {
    speed = SLOW_SPEED;
  }

  if (targetPos > encoder_pos)
  {
    motorCounterClockwise(speed);
  }
  else
  {
    motorClockwise(speed);
  }

  if (distanceRemaining <= ARRIVAL_TOLERANCE)
  {
    stopMotor();
    isMoving = false;
    currentFloorNum = targetFloorNum;
    doorClosed = false;
    
    Serial.print("MCU1 arrived at floor ");
    Serial.println(currentFloorNum);

    // If this was a lobby call, blink the hall LED at the destination floor.
    if (requestFromLobby)
    {
      blinkFloorLed(currentFloorNum);
    }

    // Ask MCU2 to open the door now.
    slave.write('o');
  }
}

// -------------------- Helpers --------------------
int readLobbyRequest()
{
  if (digitalRead(pushButtonPin) == LOW)
  {
    return 1;
  }

  if (digitalRead(limitSwitchPin) == HIGH)
  {
    return 2;
  }

  return 0;
}

long floorToPosition(int floor)
{
  if (floor == 1)
  {
    return POS_LEVEL_1;
  }

  return POS_LEVEL_2;
}

void blinkFloorLed(int floor)
{
  int ledPin;

  if (floor == 1)
  {
    ledPin = ledPin_1;
  }
  else
  {
    ledPin = ledPin_2;
  }

  for (int i = 0; i < 2; i++)
  {
    digitalWrite(ledPin, LOW);
    delay(100);
    digitalWrite(ledPin, HIGH);
    delay(100);
  }

  digitalWrite(ledPin, LOW);
}

void encoderISR()
{
  if (digitalRead(encoderPinB) == HIGH)
  {
    encoder_pos--;
  }
  else
  {
    encoder_pos++;
  }
}

void motorClockwise(int power)
{
  if (power > 60)
  {
    analogWrite(pin1, power);
    digitalWrite(pin2, LOW);
  }
  else
  {
    stopMotor();
  }
}

void motorCounterClockwise(int power)
{
  if (power > 60)
  {
    digitalWrite(pin1, LOW);
    analogWrite(pin2, power);
  }
  else
  {
    stopMotor();
  }
}

void stopMotor()
{
  digitalWrite(pin1, LOW);
  digitalWrite(pin2, LOW);
}
