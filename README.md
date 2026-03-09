# Glasshouse Core Project

## Overview
A smart greenhouse controller with the following features:  
- **RTC Day/Night Scheduling**  
- **PTC Heater Control**  
- **Pure Data Monitoring and Logging**  

This project uses an Arduino UNO R3 to control sensors, relays, and actuators for a small glasshouse setup.

---

## Components

### Microcontroller & Modules
- Arduino UNO R3  
- DS3231 RTC Module  
- M5Stack Unit CO2  
- M5Stack 1-to-3 HUB Expansion Unit  
- M5Stack 4-Relay Unit  

### Sensors & Actuators
- HW-101 Soil Moisture Sensor V1.2 (analog capacitive, connect to A0, +3.3 V, GND)  
- Philips Ultinon Pro3000 LED W5W 12V, 6000 K  
- Noctua NF-A4x10 FLX Quiet Fan  
- WSDMAVIS Miniature Solenoid Valve, 12V DC, Normally Closed  
- DBK HP05-1/04-24 PTC Heater (04 = 40°C)  
- 1N4007 Rectifier Diode (for valve coil EMF suppression)  

---

## Wiring & Connections

### Analog Sensor
- Soil Moisture Sensor: **A0** → analog output, **+3.3 V** → power, **GND** → ground  

### I2C Devices
- Connect CO2 unit, RTC module, and 4-Relay Unit via **M5Stack 1-to-3 HUB Expansion Unit**:  
  - **SCL** → A5  
  - **SDA** → A4  
  - **+5 V**, **GND** → power  

### 12V Loads (Controlled via 4-Channel Relay)
- LED, fan, solenoid valve, and PTC heater connected to relay outputs  
- Place a **1N4007 diode across the solenoid coil**:  
  - **Cathode → +12 V**  
  - **Anode → GND**  

---

## Arduino Libraries
Add the following libraries to the Arduino IDE:  
- [Sensirion I2C SCD4x](https://github.com/Sensirion/arduino-i2c-scd4x) by Sensirion  
- [M5Unit-4RELAY](https://github.com/m5stack/M5Unit-RELAY/) by M5Stack  
- [RTClib](https://github.com/adafruit/RTClib) by Adafruit  

---

## RTC Initialization
- On first start or after a power loss, **initialize the RTC date and time** using the DS3231 module and the `ds3231.ino` example from RTClib.  

---

## M5Unit-4RELAY AVR Compatibility
The **M5Unit-4RELAY library** is compatible with ESP32 architectures.  
To use it with **AVR-based Arduino boards**, a few modifications are needed.  

Option 1 – Modify `Unit_4RELAY.cpp` in the `begin` function:
```cpp
#if defined(ARDUINO_ARCH_AVR)
    _wire->begin();
    return true;
#else
    return _wire->begin((int)_sda, (int)_scl, (uint32_t)0U);
#endif
```

Option 2 – Simply place the attached `Unit_4RELAY.cpp` and `Unit_4RELAY.h` files in the same folder as your main sketch.  

**Original source files:** [Unit_4RELAY.cpp & Unit_4RELAY.h](https://github.com/m5stack/M5Unit-RELAY/)  

---

## Pure Data Monitoring Patch
- Built with **Pure Data 0.56-2**  
- Add external libraries:  
  - **comport** by iembot  
  - **cyclone** by porres  

### Instructions
1. `comport [devices]` prints a list of available serial ports to the Pure Data console.  
2. Toggle Edit/Run Mode: Cmd + E (macOS) / Ctrl + E (Windows/Linux).
3. Open a port by editing the `[open n]` object with the desired port index and click `[open]`.  

### Notes
- The SensirionI2cScd4x sensor samples every 5 s.  
- The Pure Data patch uses **ssm (Seconds Since Midnight)** with:  
``` 
expr floor($f1) / 5
```  
to index display arrays at 5-second intervals.

---

## Usage Summary
1. Wire the sensors and actuators as described above.  
2. Install the required Arduino libraries.  
3. Initialize the RTC if needed.  
4. Upload the main sketch to the Arduino UNO.  
5. Open the Pure Data patch to monitor sensor data and system status.  
6. Ensure relays, heater, fan, and valve are operating as expected.  

---

## License
This project is licensed under the MIT License. You are free to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the project, provided the original copyright notice and this license are included in all copies or substantial portions of the software. See the [LICENSE](LICENSE) file for details.

