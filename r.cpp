#include "mbed.h"
#include <string>

#define BUFFERSIZE 128
#define XBEE_BAUD 9600

BufferedSerial pc(USBTX, USBRX, 115200);
BufferedSerial router(PA_11, PA_12, XBEE_BAUD);
PwmOut servo(D9);

void setServoMovement(int value) {
    value = value < 0 ? 0 : value > 255 ? 255 : value;

    // Improved servo mapping with better deadzone
    int pulse_us;
    if (value < 10) pulse_us = 1000;          // Full CW
    else if (value > 245) pulse_us = 2000;    // Full CCW
    else if (value < 128) pulse_us = 1000 + (value * 1000) / 127;  // CW range
    else pulse_us = 1500 + ((value - 128) * 500) / 127;            // CCW range

    servo.pulsewidth_us(pulse_us);

    const char* dir = pulse_us < 1400 ? "CW " : pulse_us > 1600 ? "CCW" : "STOP";
    printf("VAL:%3d → %4dμs %s\n", value, pulse_us, dir);
}

void processFrame(uint8_t* frame, uint16_t length) {
    if (frame[0] == 0x90 && length >= 12) { // RX (Receive Packet) Frame
        uint8_t payload_len = length - 12;
        uint8_t* payload = &frame[12];

        // Extract numeric value from payload
        int value = 0;
        bool valid = false;
        for (int i = 0; i < payload_len; i++) {
            if (payload[i] >= '0' && payload[i] <= '9') {
                value = value * 10 + (payload[i] - '0');
                valid = true;
            }
        }

        if (valid && value <= 255) {
            printf("Valid: %d\n", value);
            setServoMovement(value);
        } else {
            printf("Bad payload: ");
            for (int i = 0; i < payload_len; i++) printf("%02X ", payload[i]);
            printf("\n");
        }
    }
}

void parseXBeeData() {
    static enum { WAIT_START, IN_FRAME } state = WAIT_START;
    static uint16_t bytes_received = 0;
    static uint16_t frame_length = 0;
    static uint8_t frame[BUFFERSIZE];

    while (router.readable()) {
        uint8_t byte;
        if (router.read(&byte, 1) != 1) continue;

        switch (state) {
            case WAIT_START:
                if (byte == 0x7E) {
                    state = IN_FRAME;
                    bytes_received = 0;
                    frame_length = 0;
                }
                break;

            case IN_FRAME:
                frame[bytes_received++] = byte;

                if (bytes_received == 1) {
                    frame_length = byte << 8;
                } else if (bytes_received == 2) {
                    frame_length |= byte;
                    if (frame_length == 0 || frame_length > BUFFERSIZE - 4) {
                        state = WAIT_START;
                    }
                }

                // Frame complete: header (3) + data + checksum (1)
                if (bytes_received >= frame_length + 1 + 2) {
                    // Calculate checksum
                    uint8_t calc_checksum = 0;
                    for (int i = 0; i < frame_length; i++) {
                        calc_checksum += frame[i + 2]; // Frame data starts at index 2
                    }
                    uint8_t received_checksum = frame[frame_length + 2];

                    if ((uint8_t)(calc_checksum + received_checksum) == 0xFF) {
                        processFrame(&frame[2], frame_length);
                    } else {
                        printf("Checksum fail (calc: 0x%02X, recv: 0x%02X)\n",
                               (uint8_t)(0xFF - calc_checksum), received_checksum);
                    }

                    // Optional: dump frame for debugging
                    /*
                    printf("Raw frame: ");
                    for (int i = 0; i < frame_length + 3; i++) {
                        printf("%02X ", (i == 0) ? 0x7E : frame[i - 1]);
                    }
                    printf("\n");
                    */

                    state = WAIT_START;
                }
                break;
        }
    }
}

int main() {
    servo.period_ms(20);
    router.set_format(8, BufferedSerial::None, 1);
    printf("\nXBee Receiver v6.0 - FINAL (Checksum Fixed)\n");

    // Initialization test
    printf("Init...\n");
    setServoMovement(0);
    ThisThread::sleep_for(500ms);
    setServoMovement(255);
    ThisThread::sleep_for(500ms);
    setServoMovement(127);
    printf("Ready\n");

    while (true) {
        parseXBeeData();
        ThisThread::sleep_for(1ms);
    }
}
