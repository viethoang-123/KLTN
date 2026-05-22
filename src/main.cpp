
// #include "sensors.h"
// #include "alarm.h"
// #include "sensors_config.h"

// HardwareSerial loraSerial(2);

// void setup()
// {
//     Serial.begin(115200);

//     // UART2 cho AS32
//     loraSerial.begin(9600, SERIAL_8N1, 16, 17);

//     pinMode(LED_PIN, OUTPUT);
//     pinMode(BUZZER_PIN, OUTPUT);
//     pinMode(RELAY_PIN, OUTPUT);

//     sensors_init();

//     Serial.println("Node ready");
// }

// void loop()
// {
  
//     sensors_update();
//     // ===== RECEIVE COMMAND FROM GATEWAY =====
// if (loraSerial.available())
// {
//     String cmd = loraSerial.readStringUntil('\n');
//     cmd.trim();
//     Serial.print("CMD RX: ");
//     Serial.println(cmd);

//     if (cmd == "esp32/relay/control,ON")
//     {
//         digitalWrite(RELAY_PIN, LOW);
//         Serial.println("Relay ON");
//     }

//     else if (cmd == "esp32/relay/control,OFF")
//     {
//         digitalWrite(RELAY_PIN, HIGH);
//         Serial.println("Relay OFF");
//     }

//     else if (cmd == "esp32/led/control,OFF")
//     {
//         digitalWrite(LED_PIN, LOW);
//         Serial.println("LED OFF");
//     }

//     else if (cmd == "esp32/reset/alarm,ON")
//     {
//         alarmLatched = false;
//         digitalWrite(BUZZER_PIN, LOW);
//         digitalWrite(RELAY_PIN, LOW);

//         Serial.println("Alarm reset");
//     }
// }

//     static unsigned long lastSend = 0;

//     if (millis() - lastSend < 2000)
//         return;

//     lastSend = millis();

//     float tempC   = readTemperature();
//     float current = readCurrent();
//     float power   = current * 24.0;
//     float Vin     = readVoltage();
//     float rms     = readVibrationRMS();

//     bool alarmGlobal = checkAlarms(tempC, current, power, rms, Vin);
//     applyAlarmLogic(alarmGlobal);

//     // ===== packet =====
//     String data =
//         String(Vin) + "," +
//         String(current) + "," +
//         String(power) + "," +
//         String(tempC) + "," +
//         String(rms);

//     // ===== send via AS32 =====
//     loraSerial.println(data);

//     Serial.println("Send:");
//     Serial.println(data);
// }#include "sensors.h"
#include "alarm.h"
#include "sensors_config.h"
#include "sensors.h"
HardwareSerial loraSerial(2);

void setup()
{
    Serial.begin(115200);

    loraSerial.begin(9600, SERIAL_8N1, 16, 17);

    pinMode(LED_PIN, OUTPUT);
    pinMode(BUZZER_PIN, OUTPUT);
    pinMode(RELAY_PIN, OUTPUT);

    sensors_init();

    Serial.println("Node ready");
    
    // offsetVoltage = calibrateOffset();
    // Serial.print("Offset = ");
    // Serial.println(offsetVoltage, 4);
}

void loop()
{
    sensors_update();

    if (loraSerial.available())
    {
        String cmd = loraSerial.readStringUntil('\n');
        cmd.trim();

        Serial.print("CMD RX: ");
        Serial.println(cmd);

        if (cmd == "esp32/relay/control,ON")
        {
            relayState = true;
            digitalWrite(RELAY_PIN, LOW);
            Serial.println("Relay ON");
        }
        else if (cmd == "esp32/relay/control,OFF")
        {
            relayState = false;
            digitalWrite(RELAY_PIN, HIGH);
            Serial.println("Relay OFF");
        }
        else if (cmd == "esp32/led/control,OFF")
        {
            userLedOff = true;
            digitalWrite(LED_PIN, LOW);
            Serial.println("LED OFF");
        }
        else if (cmd == "esp32/reset/alarm,ON")
        {
            alarmLatched = false;

            alarmTemp = false;
            alarmCurrent = false;
            alarmPower = false;
            alarmRMS = false;
            alarmVin = false;

            relayState = true;
            buzzerState = false;
            userLedOff = false;

            digitalWrite(BUZZER_PIN, LOW);
            digitalWrite(RELAY_PIN, LOW);
            digitalWrite(LED_PIN, LOW);

            Serial.println("Alarm reset");
        }
    }

    static unsigned long lastSend = 0;
    if (millis() - lastSend < 2000) return;
    lastSend = millis();

    float tempC   = readTemperature();
    float current = readCurrent();
    float power   = current * 24.0;
    float Vin     = readVoltage();
    float rms     = readVibrationRMS();

    bool alarmGlobal = checkAlarms(tempC, current, power, rms, Vin);
    applyAlarmLogic(alarmGlobal);
    //Serial.print("validSamples = ");
    //Serial.println(validSamples);
    String data =
        String(Vin) + "," +
        String(current) + "," +
        String(power) + "," +
        String(tempC) + "," +
        String(rms);

    loraSerial.println(data);

    // Serial.println("Send:");
    // Serial.println(data);
    //In từng thông số ra Serial Monitor
    // Serial.println("----- Sensor Data -----");

    // Serial.print("Input Voltage (Vin): ");
    // Serial.print(Vin, 2);
    // Serial.println(" V");

    // Serial.print("Current: ");
    // Serial.print(current, 3);
    // Serial.println(" A");

    // Serial.print("Power: ");
    // Serial.print(power, 2);
    // Serial.println(" W");

    Serial.print("Temperature: ");
    Serial.print(tempC, 2);
    Serial.println(" °C");

    // Serial.print("Vibration RMS: ");
    // Serial.print(rms, 3);
    // Serial.println(" g");  // hoặc m/s^2 nếu dùng đơn vị chuẩn

    Serial.println("-----------------------");
}