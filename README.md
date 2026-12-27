# Autonomous-Obstacle-Avoidance-ESP-32-Manual-Mode-Car
ESP32 Wi-Fi robot car with phone-based web control and ultrasonic obstacle avoidance.
# ESP32 Wi-Fi Car with Obstacle Avoidance

A small robot car built on the ESP32. Drive it from your phone's browser, or switch to auto mode and let it find its way around obstacles. The ESP32 creates its own Wi-Fi network, so no router or internet connection is needed.

## Features

- **Web remote control:** hold a button to move, release to stop
- **Auto mode:** drives forward, detects obstacles, scans left and right, and turns toward the side with more space
- **Self-hosted access point:** works anywhere
- **Two speeds:** full speed in manual, about 75% PWM duty in auto
- **Sensor error detection:** stops in auto mode after 10 readings in a row with no echo
- Supports ESP32 Arduino core 2.x and 3.x

## Hardware

- ESP32 development board
- Dual H-bridge motor driver (such as the L298N)
- DC gear motors and car chassis
- Ultrasonic sensor (such as the HC-SR04)
- **Continuous rotation** servo to turn the sensor
- Battery pack suitable for your motors

## Wiring

| Component | Signal | ESP32 GPIO |
|---|---|---|
| Motor driver | IN1 | 26 |
| Motor driver | IN2 | 25 |
| Motor driver | IN3 | 33 |
| Motor driver | IN4 | 32 |
| Ultrasonic sensor | TRIG | 18 |
| Ultrasonic sensor | ECHO | 19 |
| Servo | Signal | 4 |

> **Warning:** The HC-SR04 ECHO pin outputs 5 V, but ESP32 pins are rated for 3.3 V. Use a voltage divider (for example, 1 kΩ from ECHO to GPIO 19 and 2 kΩ from GPIO 19 to GND).

Power the motors from their own supply rather than the ESP32, and connect all grounds together.

## Installation

1. Install the [Arduino IDE](https://www.arduino.cc/en/software).
2. Add the ESP32 board package through the Boards Manager.
3. Install the **ESP32Servo** library through the Library Manager. `WiFi` and `WebServer` come with the board package.
4. Open the sketch and set your own network name and password (at least 8 characters):
   ```cpp
   const char* ssid = "YOUR_CAR_NAME";
   const char* password = "YOUR_PASSWORD";
   ```
5. Select your board and port, then upload.

## Usage

1. Power on the car.
2. Connect your phone or laptop to the car's Wi-Fi network.
3. Open `http://192.168.4.1` in a browser.
4. Use the arrow buttons to drive, or tap **AUTO**. Tap **MANUAL** to stop auto mode.

The Serial Monitor (115200 baud) shows distance readings and auto mode activity.

## How Auto Mode Works

1. Drive forward, checking the distance about every 80 ms.
2. If two readings in a row are 18 cm or less, stop.
3. Reverse for 400 ms.
4. Turn the sensor left and measure, then right and measure.
5. Return the sensor to the front.
6. Turn toward the side with more space for 500 ms (right if both are equal).
7. Drive forward again.

## HTTP Endpoints

| Path | Action |
|---|---|
| `/` | Control page |
| `/F` `/B` `/L` `/R` | Forward, backward, left, right |
| `/S` | Stop |
| `/AUTO` | Start auto mode |
| `/MANUAL` | Return to manual mode |

## Tuning

| Constant | Default | Purpose |
|---|---|---|
| `obstacleDistance` | 18 | Obstacle threshold (cm) |
| `SPEED_AUTO` | 190 | Auto mode speed (0–255) |
| `SERVO_STOP` | 1530 | Pulse width (µs) at which the servo holds still |
| `SERVO_LEFT` / `SERVO_RIGHT` | 1900 / 800 | Servo rotation pulse widths (µs) |
| `servoMoveTime` | 650 | Time to turn the sensor to one side (ms) |

The reverse (400 ms) and turn (500 ms) durations are set in `autoDrive()`.

## Known Limitations

- In manual mode, the car keeps moving if the connection drops while a button is held.
- The servo has no position feedback, so the sensor can drift off center.
- Leaving auto mode during a scan can leave the sensor facing sideways.
- In very open spaces with nothing in sensor range, auto mode treats the missing echo as a sensor error and stops.
- Anyone with the Wi-Fi password can control the car.
