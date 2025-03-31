#include "mbed.h"               // Mbed OS core library
#include "mbedtls/aes.h"        // Mbed TLS AES encryption library
#include <string>               // String manipulation functions

// Constants
#define BUFFERSIZE 128          // Size of buffer for XBee frames
#define XBEE_BAUD 9600          // Baud rate for XBee communication

// Serial interfaces and outputs
BufferedSerial pc(USBTX, USBRX, 115200);       // USB serial for debugging
BufferedSerial router(PA_11, PA_12, XBEE_BAUD); // Serial for XBee module
PwmOut servo(D9);               // Servo motor control (PWM output)
DigitalOut led(LED1);           // LED indicator (STOP state)

// 128-bit AES key for decryption (must match transmitter's key)
const uint8_t NETWORK_KEY[16] = {
    0x01, 0x23, 0x45, 0x67,
    0x89, 0xAB, 0xCD, 0xEF,
    0xFE, 0xDC, 0xBA, 0x98,
    0x76, 0x54, 0x32, 0x10
};

// AES context for decryption
mbedtls_aes_context aes;

/**
 * Decrypts data using AES-CBC mode
 * @param input Pointer to encrypted data
 * @param output Pointer to buffer for decrypted data
 * @param length Length of data to decrypt (must be multiple of 16)
 */
void decryptData(const uint8_t *input, uint8_t *output, size_t length) {
    uint8_t iv[16] = {0};  // Initialization vector (fixed for simplicity)
    // Perform AES-CBC decryption
    mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_DECRYPT, length, iv, input, output);
}

/**
 * Prints a visual speed meter to the console
 * @param speed Speed value (0-100%)
 */
void printSpeedBar(int speed) {
    const int barWidth = 20;    // Width of the speed bar in characters
    int blocks = speed * barWidth / 100;  // Calculate number of filled blocks
    
    printf("[");
    // Print filled blocks or spaces
    for (int i = 0; i < barWidth; i++) {
        printf(i < blocks ? "|" : " ");
    }
    printf("] %3d%%", speed);  // Print percentage
}

/**
 * Controls servo in POT mode with smooth acceleration curve
 * @param value Input value (0-255)
 */
void setPotentiometerServo(int value) {
    // Clamp value to valid range
    value = value < 0 ? 0 : value > 255 ? 255 : value;

    int pulse_us;       // PWM pulse width in microseconds
    const char* dir;    // Direction string
    int speed = 0;      // Calculated speed (0-100%)

    // Three operational zones:
    if (value < 120) {
        // Clockwise rotation (non-linear acceleration)
        float t = (120 - value) / 120.0f;
        pulse_us = 1500 - (int)(t * t * 500);  // Quadratic curve for smooth start
        dir = "CW ";
        speed = (1500 - pulse_us) / 5;  // Convert to speed percentage
        led = 0;  // LED off when moving
    } else if (value > 130) {
        // Counter-clockwise rotation (non-linear acceleration)
        float t = (value - 130) / 125.0f;
        pulse_us = 1500 + (int)(t * t * 500);  // Quadratic curve
        dir = "CCW";
        speed = (pulse_us - 1500) / 5;  // Convert to speed percentage
        led = 0;  // LED off when moving
    } else {
        // Neutral/stop position
        pulse_us = 1500;
        dir = "STOP";
        speed = 0;
        led = 1;  // LED on when stopped
    }

    // Apply PWM to servo
    servo.pulsewidth_us(pulse_us);
    // Print status
    printf("VAL:%3d → %4dμs %s | Speed: ", value, pulse_us, dir);
    printSpeedBar(speed);
    printf("\n");
}

/**
 * Controls servo in LDR mode with threshold-based operation
 * @param value Input value (0-255)
 */
void setLDRServo(int value) {
    const char* dir;    // Direction string
    int pulse_us;       // PWM pulse width in microseconds

    // Three operational zones with fixed positions:
    if (value > 230) {
        // Full clockwise
        pulse_us = 1000; dir = "CW "; led = 0;
    } else if (value < 120) {
        // Full counter-clockwise
        pulse_us = 2000; dir = "CCW"; led = 0;
    } else {
        // Neutral position
        pulse_us = 1500; dir = "STOP"; led = 1;
    }

    // Apply PWM to servo
    servo.pulsewidth_us(pulse_us);
    // Calculate and display speed
    int speed = (dir[0] == 'S') ? 0 : abs(pulse_us - 1500) / 5;
    printf("VAL:%3d → %4dμs %s | Speed: ", value, pulse_us, dir);
    printSpeedBar(speed);
    printf("\n");
}

/**
 * Processes incoming Zigbee frame and extracts payload
 * @param frame Pointer to frame data (starting after length bytes)
 * @param length Length of frame data
 */
void processFrame(uint8_t* frame, uint16_t length) {
    // Check for RX Indicator frame type (0x90) and minimum length
    if (frame[0] == 0x90 && length >= 28) {
        // Extract encrypted payload (starts at byte 12)
        uint8_t* encrypted_payload = &frame[12];
        uint8_t decrypted[16] = {0};
        
        // Decrypt the payload
        decryptData(encrypted_payload, decrypted, 16);

        // Extract value (first 3 ASCII digits) and mode (4th character)
        int value = 0;
        bool valid = false;
        for (int i = 0; i < 3; i++) {
            if (decrypted[i] >= '0' && decrypted[i] <= '9') {
                value = value * 10 + (decrypted[i] - '0');
                valid = true;
            }
        }

        char mode = decrypted[3];  // 'P' for POT or 'L' for LDR

        // Validate decrypted data
        if (!valid || value > 255 || (mode != 'P' && mode != 'L')) {
            printf("Invalid decrypted data: ");
            for (int i = 0; i < 16; i++) printf("%02X ", decrypted[i]);
            printf("\n");
            return;
        }

        printf("Decrypted Payload: %s  [%s Mode]  ", decrypted, mode == 'P' ? "POT" : "LDR");

        // Control servo based on mode
        if (mode == 'P') setPotentiometerServo(value);
        else setLDRServo(value);
    }
}

/**
 * Parses API frames from continuous XBee data stream
 * Uses state machine to handle frame boundaries
 */
void parseXBeeData() {
    // State machine states
    static enum { WAIT_START, IN_FRAME } state = WAIT_START;
    static uint16_t bytes_received = 0;  // Bytes received in current frame
    static uint16_t frame_length = 0;    // Expected frame length
    static uint8_t frame[BUFFERSIZE];    // Frame buffer

    while (router.readable()) {
        uint8_t byte;
        if (router.read(&byte, 1) != 1) continue;

        switch (state) {
            case WAIT_START:
                // Look for start delimiter (0x7E)
                if (byte == 0x7E) {
                    state = IN_FRAME;
                    bytes_received = 0;
                    frame_length = 0;
                }
                break;

            case IN_FRAME:
                // Store byte in frame buffer
                frame[bytes_received++] = byte;

                // First two bytes after delimiter are frame length
                if (bytes_received == 1) {
                    frame_length = byte << 8;  // High byte
                } else if (bytes_received == 2) {
                    frame_length |= byte;       // Low byte
                    // Validate length
                    if (frame_length == 0 || frame_length > BUFFERSIZE - 4) {
                        state = WAIT_START;  // Invalid length, discard
                    }
                }

                // Check if complete frame received
                if (bytes_received >= frame_length + 3) {
                    // Calculate checksum (sum of all bytes except start and checksum)
                    uint8_t calc_checksum = 0;
                    for (int i = 0; i < frame_length; i++) {
                        calc_checksum += frame[i + 2];
                    }
                    uint8_t received_checksum = frame[frame_length + 2];

                    // Verify checksum (sum + checksum should equal 0xFF)
                    if ((uint8_t)(calc_checksum + received_checksum) == 0xFF) {
                        processFrame(&frame[2], frame_length);
                    } else {
                        printf("Checksum fail (calc: 0x%02X, recv: 0x%02X)\n",
                               (uint8_t)(0xFF - calc_checksum), received_checksum);
                    }
                    state = WAIT_START;  // Reset for next frame
                }
                break;
        }
    }
}

/**
 * Main program entry point
 */
int main() {
    // Setup PWM for servo (20ms period = 50Hz standard servo frequency)
    servo.period_ms(20);
    
    // Configure XBee serial port (8 data bits, no parity, 1 stop bit)
    router.set_format(8, BufferedSerial::None, 1);
    
    // Initialize AES context for decryption
    mbedtls_aes_init(&aes);
    mbedtls_aes_setkey_dec(&aes, NETWORK_KEY, 128);

    printf("\nXBee Secure Receiver v6.0\n");
    printf("AES + Realigned POT + LDR + LED + Speed Meter\n");

    // Servo test sequence
    setPotentiometerServo(0);   ThisThread::sleep_for(500ms);
    setPotentiometerServo(255); ThisThread::sleep_for(500ms);
    setPotentiometerServo(127); printf("Ready.\n");

    // Main loop
    while (true) {
        parseXBeeData();        // Process incoming XBee data
        ThisThread::sleep_for(1ms);  // Small delay to prevent CPU overload
    }

    // Clean up AES context (unreachable in this case)
    mbedtls_aes_free(&aes);
}
