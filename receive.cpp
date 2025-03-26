#include "mbed.h"
#include <chrono>

#define BUFFERSIZE 64

BufferedSerial pc(USBTX, USBRX, 9600);
BufferedSerial router(PA_11, PA_12, 9600);
PwmOut servo(D9);

void setServoMovement(int value) {
    // 1. Input validation
    value = (value < 0) ? 0 : (value > 255) ? 255 : value;
    
    // 2. Perfect linear mapping with calibrated deadzone
    int pulse_us;
    if (value < 125) {        // Clockwise range (1000-1490μs)
        pulse_us = 1000 + (value * 490)/124;
    } 
    else if (value > 131) {   // Counter-clockwise range (1510-2000μs)
        pulse_us = 1510 + ((value - 132) * 490)/123;
    }
    else {                    // Deadzone (stop)
        pulse_us = 1500;      // Exact stop position
    }
    
    // 3. Apply limits and set pulse
    pulse_us = (pulse_us < 1000) ? 1000 : (pulse_us > 2000) ? 2000 : pulse_us;
    servo.pulsewidth_us(pulse_us);
    
    // 4. Enhanced diagnostics
    const char* dir;
    if (pulse_us < 1470)       dir = "CW ";
    else if (pulse_us > 1530)  dir = "CCW";
    else                       dir = "STOP";
    
    printf("VAL:%3d → %4dμs %s\n", value, pulse_us, dir);
}

bool parseXBeeFrame() {
    static enum {WAIT_START, WAIT_LEN_MSB, WAIT_LEN_LSB, WAIT_DATA} state = WAIT_START;
    static uint16_t frame_len = 0;
    static uint16_t bytes_read = 0;
    static uint8_t checksum = 0;
    static uint8_t frame[BUFFERSIZE];
    
    while (router.readable()) {
        uint8_t byte;
        if (router.read(&byte, 1) != 1) continue;
        
        switch (state) {
            case WAIT_START:
                if (byte == 0x7E) {
                    state = WAIT_LEN_MSB;
                    checksum = 0;
                    frame_len = 0;
                    bytes_read = 0;
                }
                break;
                
            case WAIT_LEN_MSB:
                frame_len = byte << 8;
                state = WAIT_LEN_LSB;
                break;
                
            case WAIT_LEN_LSB:
                frame_len |= byte;
                if (frame_len > 0 && frame_len < BUFFERSIZE-4) {
                    state = WAIT_DATA;
                } else {
                    printf("FRAME_ERR: Bad length %d\n", frame_len);
                    state = WAIT_START;
                }
                break;
                
            case WAIT_DATA:
                frame[bytes_read++] = byte;
                
                if (bytes_read <= frame_len) {
                    checksum += byte;
                }
                
                if (bytes_read == frame_len + 1) {
                    if ((0xFF - checksum) == byte) {
                        if (frame[0] == 0x90 && frame_len >= 12) {
                            char payload[frame_len - 11];
                            memcpy(payload, &frame[12], frame_len - 12);
                            payload[frame_len - 12] = '\0';
                            
                            int val = atoi(payload);
                            setServoMovement(val);
                        }
                    } else {
                        printf("CHECKSUM_ERR\n");
                    }
                    state = WAIT_START;
                }
                break;
        }
    }
    return false;
}

int main() {
    servo.period_ms(20);
    printf("\n360° SERVO CONTROLLER v3.0\n");
    
    // Calibration test
    printf("Running calibration...\n");
    for (int i = 120; i <= 136; i++) {
        setServoMovement(i);
        ThisThread::sleep_for(300ms);
    }
    printf("Calibration complete\n");
    
    while (true) {
        parseXBeeFrame();
        ThisThread::sleep_for(10ms);
    }
}
