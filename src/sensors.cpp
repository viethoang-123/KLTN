#include "sensors.h"
#include <Arduino.h>
#include <Wire.h>
#include <DallasTemperature.h>
#include <MPU6050_light.h>
#include <math.h>

// ================= EXTERN CONFIG =================
extern const int ACS_PIN;
extern const int adcPin;
extern MPU6050 mpu;
extern DallasTemperature sensors;

// RMS buffer
extern float axBuf[], ayBuf[], azBuf[];
extern int bufIndex;
extern unsigned long lastSampleUs;
extern unsigned long sampleIntervalUs;
extern const int BUFFER_N;

// HPF
extern const float HPF_ALPHA;
extern float prevAx, prevAy, prevAz;
extern float filtAx, filtAy, filtAz;
extern int validSamples;

// ================= LOCAL STATE =================
static float offsetCurrent = 0.0f;
static bool offsetInit = false;
static float filteredCurrent = 0.0f;

static float lastTempValid = 25.0f;
static unsigned long lastTempRequest = 0;

// MPU state
static bool mpuReady = false;
static int mpuErrorCount = 0;
static int stuckCount = 0;
static unsigned long lastGoodMpuMs = 0;

static float lastAx = 0.0f;
static float lastAy = 0.0f;
static float lastAz = 0.0f;

// ================= MPU REGISTER =================
static const uint8_t MPU_ADDR         = 0x68;
static const uint8_t MPU_PWR_MGMT_1   = 0x6B;
static const uint8_t MPU_ACCEL_CONFIG = 0x1C;
static const uint8_t MPU_CONFIG       = 0x1A;
static const uint8_t MPU_SMPLRT_DIV   = 0x19;
static const uint8_t MPU_ACCEL_XOUT_H = 0x3B;

// ================= HELPER =================
static void clearVibrationState()
{
    for (int i = 0; i < BUFFER_N; i++)
    {
        axBuf[i] = 0.0f;
        ayBuf[i] = 0.0f;
        azBuf[i] = 0.0f;
    }

    bufIndex = 0;
    validSamples = 0;

    prevAx = prevAy = prevAz = 0.0f;
    filtAx = filtAy = filtAz = 0.0f;

    lastAx = lastAy = lastAz = 0.0f;
    stuckCount = 0;
}

static bool writeMPURegister(uint8_t reg, uint8_t value)
{
    Wire.beginTransmission(MPU_ADDR);
    Wire.write(reg);
    Wire.write(value);
    return (Wire.endTransmission(true) == 0);
}

static bool initMPU()
{
    delay(50);

    // Wake up MPU6050
    if (!writeMPURegister(MPU_PWR_MGMT_1, 0x00))
        return false;

    delay(10);

    // DLPF ~44Hz cho accel/gyro, giúp đỡ nhiễu hơn
    if (!writeMPURegister(MPU_CONFIG, 0x03))
        return false;

    // Sample divider
    if (!writeMPURegister(MPU_SMPLRT_DIV, 0x04))
        return false;

    // Accel range = ±2g
    if (!writeMPURegister(MPU_ACCEL_CONFIG, 0x00))
        return false;

    delay(20);
    return true;
}

static bool readMPURawAccel(float &ax, float &ay, float &az)
{
    ax = ay = az = 0.0f;

    Wire.beginTransmission(MPU_ADDR);
    Wire.write(MPU_ACCEL_XOUT_H);

    if (Wire.endTransmission(false) != 0)
        return false;

    int n = Wire.requestFrom((int)MPU_ADDR, 6, (int)true);
    if (n != 6)
        return false;

    int16_t rawAx = ((int16_t)Wire.read() << 8) | Wire.read();
    int16_t rawAy = ((int16_t)Wire.read() << 8) | Wire.read();
    int16_t rawAz = ((int16_t)Wire.read() << 8) | Wire.read();

    // ±2g => 16384 LSB/g
    ax = rawAx / 16384.0f;
    ay = rawAy / 16384.0f;
    az = rawAz / 16384.0f;

    return true;
}

static void tryRecoverMPU()
{
    Serial.println("MPU recover...");

    Wire.begin(21, 22);
    Wire.setClock(50000);

    mpuReady = initMPU();
    mpuErrorCount = 0;

    clearVibrationState();

    if (mpuReady)
        Serial.println("MPU recover OK");
    else
        Serial.println("MPU recover FAIL");
}

// ================= INIT =================
void sensors_init()
{
    // I2C
    Wire.begin(21, 22);
    Wire.setClock(50000);

    // DS18B20
    sensors.begin();
    sensors.setWaitForConversion(false);

    // MPU
    mpuReady = initMPU();
    if (mpuReady)
    {
        Serial.println("MPU6050 init OK");
    }
    else
    {
        Serial.println("MPU6050 init FAIL");
    }

    // ADC
    analogSetAttenuation(ADC_11db);

    // Reset state
    clearVibrationState();

    offsetCurrent = 0.0f;
    filteredCurrent = 0.0f;
    offsetInit = false;

    mpuErrorCount = 0;
    lastGoodMpuMs = millis();

    lastSampleUs = micros();

    // nhiệt độ
    lastTempRequest = millis();
    sensors.requestTemperatures();
}

// ================= CURRENT OFFSET =================
float calibrateOffset()
{
    const int N = 300;
    double sum = 0.0;

    for (int i = 0; i < N; i++)
    {
        sum += analogRead(ACS_PIN) * (3.3 / 4095.0);
        delay(2);
    }

    offsetCurrent = sum / N;
    offsetInit = true;

    Serial.print("ACS offset = ");
    Serial.println(offsetCurrent, 4);

    return offsetCurrent;
}

// ================= MPU UPDATE =================
void sensors_update()
{
    unsigned long nowUs = micros();

    if (nowUs - lastSampleUs < sampleIntervalUs)
        return;

    lastSampleUs += sampleIntervalUs;

    if (!mpuReady)
    {
        tryRecoverMPU();
        return;
    }

    float ax, ay, az;
    bool ok = readMPURawAccel(ax, ay, az);

    if (!ok)
    {
        mpuErrorCount++;

        if (mpuErrorCount >= 5)
        {
            Serial.println("MPU I2C error too many times");
            tryRecoverMPU();
        }
        return;
    }

    // dữ liệu đọc thành công
    mpuErrorCount = 0;
    lastGoodMpuMs = millis();

    // reject NaN / quá giới hạn
    if (isnan(ax) || isnan(ay) || isnan(az))
        return;

    // vượt quá mức này thường là lỗi đọc
    if (fabs(ax) > 8.0f || fabs(ay) > 8.0f || fabs(az) > 8.0f)
        return;

    // phát hiện dữ liệu bị "kẹt y nguyên" quá lâu
    if (fabs(ax - lastAx) < 0.00001f &&
        fabs(ay - lastAy) < 0.00001f &&
        fabs(az - lastAz) < 0.00001f)
    {
        stuckCount++;
    }
    else
    {
        stuckCount = 0;
    }

    lastAx = ax;
    lastAy = ay;
    lastAz = az;

    if (stuckCount > 200)
    {
        Serial.println("MPU data stuck -> recover");
        tryRecoverMPU();
        return;
    }

    // High-pass filter để bỏ thành phần DC / gravity chậm
    filtAx = HPF_ALPHA * (filtAx + ax - prevAx);
    filtAy = HPF_ALPHA * (filtAy + ay - prevAy);
    filtAz = HPF_ALPHA * (filtAz + az - prevAz);

    prevAx = ax;
    prevAy = ay;
    prevAz = az;

    // chống giá trị rất nhỏ do nhiễu số học
    if (fabs(filtAx) < 0.0005f) filtAx = 0.0f;
    if (fabs(filtAy) < 0.0005f) filtAy = 0.0f;
    if (fabs(filtAz) < 0.0005f) filtAz = 0.0f;

    axBuf[bufIndex] = filtAx;
    ayBuf[bufIndex] = filtAy;
    azBuf[bufIndex] = filtAz;

    bufIndex = (bufIndex + 1) % BUFFER_N;

    if (validSamples < BUFFER_N)
        validSamples++;

    // nếu quá lâu không có mẫu tốt thì recover
    if (millis() - lastGoodMpuMs > 1500)
    {
        Serial.println("MPU timeout -> recover");
        tryRecoverMPU();
        return;
    }
}

// ================= CURRENT =================
float readCurrent()
{
    const int N = 20;
    long sum = 0;

    for (int i = 0; i < N; i++)
    {
        sum += analogRead(ACS_PIN);
    }

    float v_adc = (sum / (float)N) * (3.3f / 4095.0f);

    // khởi tạo offset lần đầu
    if (!offsetInit)
    {
        offsetCurrent = v_adc;
        offsetInit = true;
    }

    // chỉ tự cập nhật offset khi gần như không có dòng
    if (fabs(v_adc - offsetCurrent) < 0.008f)
    {
        offsetCurrent = 0.995f * offsetCurrent + 0.005f * v_adc;
    }

    float current = (v_adc - offsetCurrent) / 0.100f;

    // lọc bám nhanh
    filteredCurrent = 0.2f * filteredCurrent + 0.8f * current;

    // khử vùng chết nhỏ
    if (fabs(filteredCurrent) < 0.03f)
        filteredCurrent = 0.0f;

    return filteredCurrent;
}

// ================= VOLTAGE =================
float readVoltage()
{
    const int N = 20;
    long sum = 0;

    for (int i = 0; i < N; i++)
    {
        sum += analogRead(adcPin);
    }

    float adc = sum / (float)N;

    // Tỉ lệ đang theo mạch chia áp hiện tại của cậu
    return adc * (3.49f / 4095.0f) * 11.1f;
}

// ================= TEMPERATURE =================
float readTemperature()
{
    if (millis() - lastTempRequest > 500)
    {
        lastTempRequest = millis();
        sensors.requestTemperatures();
    }

    float t = sensors.getTempCByIndex(0);

    if (t == -127.0f || t == 85.0f || isnan(t))
        return lastTempValid;

    lastTempValid = t;
    return t;
}

// ================= RMS =================
float readVibrationRMS()
{
    int n = (validSamples < BUFFER_N) ? validSamples : BUFFER_N;

    // chưa đủ mẫu thì trả tạm theo số mẫu hiện có
    if (n < 20)
        return 0.0f;

    double sum = 0.0;

    for (int i = 0; i < n; i++)
    {
        float x = axBuf[i];
        float y = ayBuf[i];
        float z = azBuf[i];

        sum += (x * x + y * y + z * z);
    }

    float rms = sqrt(sum / n);

    // chống số âm rất nhỏ / nan
    if (isnan(rms) || rms < 0.0f)
        return 0.0f;

    return rms;
}