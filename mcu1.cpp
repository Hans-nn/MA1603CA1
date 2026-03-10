//MCU 1

#include <Arduino.h>
#include <SoftwareSerial.h>
#define RxD 9 // CHANGE ACCORDINGLY
#define TxD 10 // CHANGE ACCORDINGLY

// ----------------------------------- PINS -----------------------------------
// LED 
const int ledPin_1 = 12;
const int ledPin_2 = 13;

// BUTTON
const int pushButtonPin = 7;
const int limitSwitchPin = 6;

//DC MOTOR
const int pin1 = 5;       
const int pin2 = 11;      
const int encoderPinA = 2;
const int encoderPinB = 3;

// ----------------------------------- UART -----------------------------------
char recvChar;
char is_elevator_moving{};  // 't' 'f' if (targetFloorNum == 1)


// ----------------------------------- STATE -----------------------------------
int currentFloorNum = 1;
int targetFloorNum{};
bool busy{};
bool doorClosed = true;


// ----------------------------------- DC MOTOR SUPPORT -----------------------------------
volatile long int encoder_pos = 0; 
int motor_speed;
// PPR is 700 -> 700 is for 360 deg
const long POS_0 = 0;
const long POS_1400 = 1400;
const long RAMP_LIMIT = 350;  
const int error = 10;
long targetPos = 0;
long startPos = 0;
bool isMoving = false;

SoftwareSerial slave(RxD, TxD);                       //Slave arduino acts as a serial communication device

void setup() {
  //LED + Buttons Setup
  pinMode(ledPin_1, OUTPUT);
  pinMode(ledPin_2, OUTPUT);
  pinMode(pushButtonPin, INPUT);
  pinMode(limitSwitchPin, INPUT);
  
  pinMode(RxD, INPUT);                               //set mode of receive pin (from bluetooth)
  pinMode(TxD, OUTPUT);                              //set mode of transmit pin (to bluetooth)
  pinMode(13, OUTPUT);                               //set led pin to output //blink when receive

  //Standard UART Comms Initillization
  Serial.begin(9600);                                //start serial monitor, for communicating with the PC
  slave.begin(9600);                                 //start the bluetooth serial "port"

  //DC MOTOR
  pinMode(encoderPinA, INPUT);
  pinMode(encoderPinB, INPUT);
  pinMode(pin1, OUTPUT);
  pinMode(pin2, OUTPUT);
  attachInterrupt(digitalPinToInterrupt(encoderPinA), encoder, RISING);
}

void loop() 
{
  // put your main code here, to run repeatedly:
  handle_uart();

  if (!busy)
  {
    int requestedFloor = call_button_floor();

    if (requestedFloor != 0)
    {
      targetFloorNum = requestedFloor;
      busy = true;

      blink_led();
      Serial.print("New request for floor ");
      Serial.println(targetFloorNum);

      //If already at floor
      if (!is_floor_diff()) //if floor same, also blink the targeted LED twice
      {
        Serial.println("Lift already at requested floor");

        //Open Door
        slave.write('o');
        doorClosed = false;
        Serial.println("Sent 'o' to MCU-2 (Open Door)");
      }
      else
      {
      //Need to move
        if (doorClosed)
        {
          movement_setup();
          slave.write('o');
          doorClosed = false;
          Serial.println("Sent 'o' to MCU-2 (Open Door)");
        }
      }
    }
  }
  if (isMoving)
  {
    move_dc_motor();
  }
}
  

// ----------------------------------- HELPER -----------------------------------
void handle_uart()
{
  //Assumes "if door is open, then system is busy"
  //Handle all uart receives
  if (slave.available() > 0)
  { 
    recvChar = slave.read();

    //Debug
    Serial.print("Received UART: ");
    Serial.println(recvChar);

    //'c'  = door closed, safe to move
    if (recvChar == 'c')
    {
      doorClosed = true;
      busy = false;
    }
    // else //default case 
    // {
    //   // //flexible parsing to receive any number of floors 
      
    //   // if (recvChar >= '0' && recvChar <= '9')
    //   // {
    //   //   targetFloorNum = a * 10 + (recvChar - '0');
    //   // }
    //   // targetFloorNum = a;
    // }
    
  }
}

bool is_going_up()
{
  if (currentFloorNum < targetFloorNum)
  {
    return true;
  }
  return false;
}

// Check for call button and return the target floor number
int call_button_floor()
{
  if(digitalRead(pushButtonPin) == HIGH)
    {
    digitalWrite(ledPin_1, HIGH);
    return 1;
    }
  //Floor 2
  else if(digitalRead(limitSwitchPin) == HIGH)
  {
    digitalWrite(ledPin_2, HIGH);
    return 2;
  }
  else
  {
    return 0;
  }
}
 
bool is_floor_diff(){
  if (targetFloorNum == currentFloorNum){
    // If current floor, blink led twice
    blink_led();
    return false;
  }
  else{
    return true;
  }
}

// Blind led twice then off
void blink_led(){
  int ledPin{};
  if(targetFloorNum == 1)
  {
    ledPin = ledPin_1;
  }
  else
  {
    ledPin = ledPin_2;
  }
  
  for (int i = 2; i > 0; i--)
  {
    digitalWrite(ledPin, LOW);
    delay(100);
    digitalWrite(ledPin, HIGH);
    delay(100);
  }
  digitalWrite(ledPin, LOW);
}

// check to go up or down and move the motor
void movement_setup()
{
  targetPos = POS_1400 * (targetFloorNum - 1); 
  startPos = encoder_pos; 
  isMoving = true;
}

void move_dc_motor()
{
  long distanceRemaining = abs(targetPos - encoder_pos);
  long distanceTraveled = abs(encoder_pos - startPos);
      
  // Traveled < 350 pulses -> 30% speed
  // Remaining < 350 pulses -> 30% speed
  // Other -> 90% speed
  if (distanceTraveled <= RAMP_LIMIT || distanceRemaining <= RAMP_LIMIT) 
  {
    motor_speed = 77; // 30% Duty Cycle
  } 
  else 
  {
    motor_speed = 230; // 90% Duty Cycle
  }

  // Move
  if (targetPos > encoder_pos) MotorCounterClockwise(motor_speed);
  else MotorClockwise(motor_speed);
  Serial.println(distanceRemaining);

  // Arrive
  if (distanceRemaining <= error) 
  {
  MotorClockwise(0);
  isMoving = false;
  Serial.println("Arrived at Target");

  currentFloorNum = targetFloorNum;

  slave.write('o');
  Serial.println("Sent command 'o' to MCU-2");
  doorClosed = false;
  }
}
void encoder() {
  if (digitalRead(encoderPinB) == HIGH) encoder_pos--;
  else encoder_pos++;
}

void MotorClockwise(int power) {
  if (power > 60) {
    analogWrite(pin1, power);
    digitalWrite(pin2, LOW);
  } else {
    digitalWrite(pin1, LOW);
    digitalWrite(pin2, LOW);
  }
}


void MotorCounterClockwise(int power) {
  if (power > 60) {
    digitalWrite(pin1, LOW);
    analogWrite(pin2, power);
  } else {
    digitalWrite(pin1, LOW);
    digitalWrite(pin2, LOW);
  }
}