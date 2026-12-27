#include <WiFi.h>
#include <WebServer.h>
#include <ESP32Servo.h>

// Motorpins
const int in1 = 26;
const int in2 = 25;
const int in3 = 33;
const int in4 = 32;

// Ultrasonic
const int trigPin = 18;
const int echoPin = 19;

// Servo
Servo headServo;
const int servoPin = 4;
const int SERVO_STOP = 1530;
const int SERVO_LEFT = 1900;
const int SERVO_RIGHT = 800;
unsigned long previousServoTime = 0;
int servoState = 0;
const unsigned long servoMoveTime = 650;
const unsigned long servoStopTime = 1000;

// WiFi
const char* ssid = "ARMAN'S_CAR";
const char* password = "arman1234";
WebServer server(80);

// Modes
bool autoMode = false;
const int obstacleDistance = 18;   // cm

enum AutoState {
  DRIVING,
  REVERSING,
  SCAN_LEFT_MOVE,
  SCAN_LEFT_READ,
  SCAN_RIGHT_MOVE,
  SCAN_RIGHT_READ,
  SCAN_CENTER,
  TURNING
};
AutoState autoState = DRIVING;

unsigned long stateStartTime = 0;
unsigned long lastDistanceCheck = 0;
long distance = 0;
long leftDist = 0;
long rightDist = 0;
bool turnLeft = false;

void handleRoot();
void forward();
void backward();
void left();
void right();
void stopCar();
void startAuto();
void startManual();
void autoDrive();
long getDistance();

// Motor Helpers
// Speed is PWM duty 0-255. Lower = slower. If the car stalls, raise it.
const int SPEED_MANUAL = 255;   // full speed
const int SPEED_AUTO   = 190;   // ~75% of full speed
int motorSpeed = SPEED_MANUAL;

const int motorPins[4] = { in1, in2, in3, in4 };

// Manual mode uses plain on/off pins (like the original code, no PWM, no noise).
// PWM is switched on only while auto mode runs, and switched off again after.
bool pwmActive = false;
const int PWM_FREQ = 20000;   // above hearing range, keeps the motors quiet

void motorsInit() {
  for (int i = 0; i < 4; i++) {
    pinMode(motorPins[i], OUTPUT);
    digitalWrite(motorPins[i], LOW);
  }
}

// PWM duty when PWM is active, plain HIGH/LOW otherwise
void motorWrite(int i, int duty) {
  if (!pwmActive) {
    digitalWrite(motorPins[i], duty > 0 ? HIGH : LOW);
    return;
  }
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(motorPins[i], duty);
#else
  ledcWrite(4 + i, duty);
#endif
}

void pwmOn() {
  if (pwmActive) return;
  for (int i = 0; i < 4; i++) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcAttach(motorPins[i], PWM_FREQ, 8);
#else
    ledcSetup(4 + i, PWM_FREQ, 8);
    ledcAttachPin(motorPins[i], 4 + i);
#endif
  }
  pwmActive = true;
}

void pwmOff() {
  if (!pwmActive) return;
  for (int i = 0; i < 4; i++) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcDetach(motorPins[i]);
#else
    ledcDetachPin(motorPins[i]);
#endif
    pinMode(motorPins[i], OUTPUT);
    digitalWrite(motorPins[i], LOW);
  }
  pwmActive = false;
}

void drive(int a, int b, int c, int d) {
  motorWrite(0, a); motorWrite(1, b); motorWrite(2, c); motorWrite(3, d);
}

void motorsStop()     { drive(0, 0, 0, 0); }
void motorsForward()  { drive(0, motorSpeed, 0, motorSpeed); }
void motorsBackward() { drive(motorSpeed, 0, motorSpeed, 0); }
void motorsLeft()     { drive(motorSpeed, 0, 0, motorSpeed); }
void motorsRight()    { drive(0, motorSpeed, motorSpeed, 0); }

//Setup
void setup() {
  Serial.begin(115200);

  motorsInit();
  motorsStop();

  pinMode(trigPin, OUTPUT);
  pinMode(echoPin, INPUT);
  digitalWrite(trigPin, LOW);

  headServo.setPeriodHertz(50);
  headServo.attach(servoPin, 500, 2500);
  headServo.writeMicroseconds(SERVO_STOP);
  previousServoTime = millis();

  WiFi.softAP(ssid, password);
  Serial.println("WiFi AP Started");
  Serial.print("IP Address: ");
  Serial.println(WiFi.softAPIP());

  server.on("/", handleRoot);
  server.on("/F", forward);
  server.on("/B", backward);
  server.on("/L", left);
  server.on("/R", right);
  server.on("/S", stopCar);
  server.on("/AUTO", startAuto);
  server.on("/MANUAL", startManual);
  server.onNotFound([]() { server.send(404, "text/plain", "Not found"); });

  server.begin();
  Serial.println("Web Server Started");
}

// ---------- LOOP ----------
void loop() {
  server.handleClient();

  // Sensor test: print the distance every 4 seconds in any mode
  static unsigned long lastTestPrint = 0;
  if (millis() - lastTestPrint >= 4000) {
    lastTestPrint = millis();
    long d = getDistance();
    if (d == -1) Serial.println("TEST distance: no echo (-1)");
    else { Serial.print("TEST distance: "); Serial.print(d); Serial.println(" cm"); }
  }

  // Head stays still unless auto mode is scanning for a way around an obstacle
  if (autoMode) autoDrive();
  else headServo.writeMicroseconds(SERVO_STOP);
}

// ---------- ULTRASONIC ----------
// Returns distance in cm, or -1 if no echo (nothing within ~4 m)
long getDistance() {
  digitalWrite(trigPin, LOW);
  delayMicroseconds(2);
  digitalWrite(trigPin, HIGH);
  delayMicroseconds(10);
  digitalWrite(trigPin, LOW);

  long duration = pulseIn(echoPin, HIGH, 25000);
  if (duration == 0) return -1;

  return (long)(duration * 0.0343 / 2);
}

// Auto Mode
void autoDrive() {
  unsigned long now = millis();

  switch (autoState) {

    case DRIVING:
      headServo.writeMicroseconds(SERVO_STOP);   // sensor stays facing forward
      if (now - lastDistanceCheck >= 80) {
        lastDistanceCheck = now;
        distance = getDistance();
        Serial.print("Distance: ");
        Serial.println(distance);

        // FIX: -1 means "no echo" = nothing in range = path is clear.
        // The old code stopped the motors here, so the car never moved in open space.
        // If the sensor returns no echo many times in a row it is probably
        // miswired or unpowered, so stop instead of driving blind.
        static int failCount = 0;
        if (distance == -1) failCount++; else failCount = 0;
        if (failCount >= 10) {
          motorsStop();
          Serial.println("SENSOR ERROR: no echo. Check trig/echo wiring, 5V power and GND.");
          break;
        }

        // Ignore one-off false readings: need 2 close readings in a row
        static int closeCount = 0;
        if (distance != -1 && distance <= obstacleDistance) closeCount++; else closeCount = 0;
        bool obstacle = (closeCount >= 2);

        if (obstacle) {
          closeCount = 0;
          Serial.print("Obstacle detected at ");
          Serial.print(distance);
          Serial.println(" cm");
          motorsStop();
          autoState = REVERSING;
          stateStartTime = now;
        } else {
          motorsForward();
        }
      }
      break;

    case REVERSING:
      motorsBackward();
      if (now - stateStartTime >= 400) {
        motorsStop();
        Serial.println("Scanning...");
        autoState = SCAN_LEFT_MOVE;
        stateStartTime = now;
      }
      break;

    // Look left
    case SCAN_LEFT_MOVE:
      headServo.writeMicroseconds(SERVO_LEFT);
      if (now - stateStartTime >= servoMoveTime) {
        headServo.writeMicroseconds(SERVO_STOP);
        autoState = SCAN_LEFT_READ;
        stateStartTime = now;
      }
      break;

    case SCAN_LEFT_READ:
      if (now - stateStartTime >= 300) {          // let the head settle
        leftDist = getDistance();
        if (leftDist == -1) leftDist = 400;       // no echo = lots of space
        Serial.print("Left: "); Serial.println(leftDist);
        autoState = SCAN_RIGHT_MOVE;
        stateStartTime = now;
      }
      break;

    //Look right (passes through center, so twice the move time)
    case SCAN_RIGHT_MOVE:
      headServo.writeMicroseconds(SERVO_RIGHT);
      if (now - stateStartTime >= servoMoveTime * 2) {
        headServo.writeMicroseconds(SERVO_STOP);
        autoState = SCAN_RIGHT_READ;
        stateStartTime = now;
      }
      break;

    case SCAN_RIGHT_READ:
      if (now - stateStartTime >= 300) {
        rightDist = getDistance();
        if (rightDist == -1) rightDist = 400;
        Serial.print("Right: "); Serial.println(rightDist);
        turnLeft = (leftDist > rightDist);
        autoState = SCAN_CENTER;
        stateStartTime = now;
      }
      break;

    // Return head to the front
    case SCAN_CENTER:
      headServo.writeMicroseconds(SERVO_LEFT);
      if (now - stateStartTime >= servoMoveTime) {
        headServo.writeMicroseconds(SERVO_STOP);
        Serial.println(turnLeft ? "Turning left" : "Turning right");
        autoState = TURNING;
        stateStartTime = now;
      }
      break;

    case TURNING:
      if (turnLeft) motorsLeft(); else motorsRight();
      if (now - stateStartTime >= 500) {
        Serial.println("Moving forward again");
        motorsStop();
        autoState = DRIVING;
        lastDistanceCheck = 0;   // check immediately
      }
      break;
  }
}

//Mode switching
void startAuto() {
  pwmOn();
  motorSpeed = SPEED_AUTO;
  motorsStop();
  autoState = DRIVING;
  lastDistanceCheck = 0;
  autoMode = true;
  Serial.println("AUTO MODE ACTIVATED");
  server.send(200, "text/plain", "Auto Mode");
}

void startManual() {
  autoMode = false;
  pwmOff();
  motorSpeed = SPEED_MANUAL;
  motorsStop();
  Serial.println("MANUAL MODE ACTIVATED");
  server.send(200, "text/plain", "Manual Mode");
}

// Webpage
void handleRoot() {
  String html = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta charset="UTF-8">
<title>ESP32 Car Control</title>
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<style>
* { box-sizing: border-box; }
body { text-align: center; font-family: 'Segoe UI', sans-serif; background: #E9DFCE; color: #465650; margin: 0; padding: 35px 15px; }
h2 { color: #795D48; font-size: 26px; margin-bottom: 8px; letter-spacing: 0.5px; }
.subtitle { color: #64736F; font-size: 14px; margin-bottom: 35px; }
.controller { background: #F6F0E5; max-width: 360px; margin: auto; padding: 30px 15px; border-radius: 22px; box-shadow: 0 10px 30px rgba(80,60,40,0.12); border: 1px solid #D6C8B4; }
.controls { display: flex; flex-direction: column; align-items: center; gap: 12px; }
.middle { display: flex; justify-content: center; gap: 18px; }
button { width: 105px; height: 58px; font-size: 15px; font-weight: 600; letter-spacing: 0.4px; color: #F6F0E5; background: #64736F; border: none; border-radius: 13px; box-shadow: 0 5px 10px rgba(60,75,68,0.16); cursor: pointer; transition: 0.15s ease; touch-action: none; user-select: none; -webkit-user-select: none; }
button:hover { background: #465650; transform: translateY(-2px); }
button:active { background: #795D48; transform: scale(0.95); box-shadow: none; }
#forward, #backward { background: #795D48; }
#forward:hover, #backward:hover { background: #604733; }
.modeButtons { display: flex; justify-content: center; gap: 12px; margin-bottom: 25px; }
#auto, #manual { width: 125px; height: 48px; }
#auto { background: #477D62; }
#manual { background: #64736F; }
@media (max-width: 400px) { .controller { padding: 25px 8px; } button { width: 95px; } }
</style>
<script>
function sendCommand(cmd) { fetch("/" + cmd).catch(() => {}); }

function setupButton(id, command) {
  const btn = document.getElementById(id);
  btn.addEventListener('mousedown', () => sendCommand(command));
  btn.addEventListener('mouseup', () => sendCommand('S'));
  btn.addEventListener('touchstart', (e) => { e.preventDefault(); sendCommand(command); });
  btn.addEventListener('touchend', (e) => { e.preventDefault(); sendCommand('S'); });
  // FIX: only stop on leave while the button is actually held,
  // so moving the mouse around never cancels AUTO mode
  btn.addEventListener('mouseleave', (e) => { if (e.buttons === 1) sendCommand('S'); });
}

window.onload = () => {
  setupButton("forward", "F");
  setupButton("backward", "B");
  setupButton("left", "L");
  setupButton("right", "R");
  document.getElementById("auto").onclick = () => sendCommand("AUTO");
  document.getElementById("manual").onclick = () => sendCommand("MANUAL");
};
</script>
</head>
<body>
<h2>ESP32 Car Control</h2>
<p class="subtitle">Remote Driving Interface</p>
<div class="controller">
  <div class="modeButtons">
    <button id="manual">MANUAL</button>
    <button id="auto">AUTO</button>
  </div>
  <div class="controls">
    <button id="forward">&#9650; Forward</button>
    <div class="middle">
      <button id="left">&#9664; Left</button>
      <button id="right">Right &#9654;</button>
    </div>
    <button id="backward">&#9660; Backward</button>
  </div>
</div>
</body>
</html>
)rawliteral";

  server.send(200, "text/html", html);
}


void forward()  { autoMode = false; pwmOff(); motorSpeed = SPEED_MANUAL; motorsForward();  server.send(200, "text/plain", "Forward"); }
void backward() { autoMode = false; pwmOff(); motorSpeed = SPEED_MANUAL; motorsBackward(); server.send(200, "text/plain", "Backward"); }
void left()     { autoMode = false; pwmOff(); motorSpeed = SPEED_MANUAL; motorsLeft();     server.send(200, "text/plain", "Left"); }
void right()    { autoMode = false; pwmOff(); motorSpeed = SPEED_MANUAL; motorsRight();    server.send(200, "text/plain", "Right"); }
void stopCar()  { autoMode = false; pwmOff(); motorsStop(); server.send(200, "text/plain", "Stop"); }