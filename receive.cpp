#include "mbed.h"
#include <chrono>

#define BUFFERSIZE 64

BufferedSerial pc(USBTX, USBRX, 9600);  // Changed to 9600 baud
BufferedSerial router(PA_11, PA_12, 9600);
PwmOut servo(D9);

void setServoMovement(int value) {
    // Convert 0-255 to pulse width (1000-2000μs) with deadzone
    value = (value < 0) ? 0 : (value > 255) ? 255 : value;
    
    int pulse_us;
    if (value < 126) {        // Clockwise (1000-1492μs)
        pulse_us = 1000 + (value * 492) / 125;
    } 
    else if (value > 130) {   // Counter-clockwise (1508-2000μs)
        pulse_us = 1508 + ((value - 131) * 492) / 124;
    }
    else {                    // Deadzone (stop)
        pulse_us = 1500;
    }
    
    // Apply limits and set pulse
    pulse_us = (pulse_us < 1000) ? 1000 : (pulse_us > 2000) ? 2000 : pulse_us;
    servo.pulsewidth_us(pulse_us);
    
    // Debug output
    const char* dir = (pulse_us < 1450) ? "CW " : (pulse_us > 1550) ? "CCW" : "STOP";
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
                if (byte == 0x7E) {  // Start delimiter
                    state = WAIT_LEN_MSB;
                    checksum = 0;
                }
                break;
                
            case WAIT_LEN_MSB:
                frame_len = byte << 8;
                state = WAIT_LEN_LSB;
                break;
                
            case WAIT_LEN_LSB:
                frame_len |= byte;
                if (frame_len > 0 && frame_len < BUFFERSIZE-4) {
                    bytes_read = 0;
                    state = WAIT_DATA;
                } else {
                    printf("ERR: Bad len %d\n", frame_len);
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
                        if (frame[0] == 0x90 && frame_len >= 12) {  // Valid RX packet
                            char payload[frame_len - 11];
                            memcpy(payload, &frame[12], frame_len - 12);
                            payload[frame_len - 12] = '\0';
                            
                            int val = atoi(payload);
                            setServoMovement(val);
                        }
                    } else {
                        printf("ERR: Bad checksum\n");
                    }
                    state = WAIT_START;
                }
                break;
        }
    }
    return false;
}

int main() {
    servo.period_ms(20);  // 50Hz servo pulse
    printf("\n360° SERVO CONTROLLER (9600 BAUD)\n");
    
    // Quick test sequence
    setServoMovement(0);   ThisThread::sleep_for(500ms);
    setServoMovement(128); ThisThread::sleep_for(500ms);
    setServoMovement(255); ThisThread::sleep_for(500ms);
    setServoMovement(128);
    printf("Ready\n");
    
    while (true) {
        parseXBeeFrame();
        ThisThread::sleep_for(10ms);
    }
}
