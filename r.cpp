#include "mbed.h"
#include "mbedtls/aes.h"
#include <string>

#define BUFFERSIZE 128
#define XBEE_BAUD 9600

BufferedSerial pc(USBTX, USBRX, 115200);
BufferedSerial router(PA_11, PA_12, XBEE_BAUD);
PwmOut servo(D9);
DigitalOut led(LED1); // Onboard LED

const uint8_t NETWORK_KEY[16] = {
    0x01, 0x23, 0x45, 0x67,
    0x89, 0xAB, 0xCD, 0xEF,
    0xFE, 0xDC, 0xBA, 0x98,
    0x76, 0x54, 0x32, 0x10
};

mbedtls_aes_context aes;

void decryptData(const uint8_t *input, uint8_t *output, size_t length) {
    uint8_t iv[16] = {0};
    mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_DECRYPT, length, iv, input, output);
}

void printSpeedBar(int speed) {
    const int barWidth = 20;
    int blocks = speed * barWidth / 100;
    printf("[");
    for (int i = 0; i < barWidth; i++) {
        if (i < blocks) printf("|");
        else printf(" ");
    }
    printf("] %3d%%", speed);
}

void setServoMovement(int value) {
    value = value < 0 ? 0 : value > 255 ? 255 : value;

    int pulse_us;
    if (value < 10) pulse_us = 1000;
    else if (value > 245) pulse_us = 2000;
    else if (value < 128) pulse_us = 1000 + (value * 1000) / 127;
    else pulse_us = 1500 + ((value - 128) * 500) / 127;

    servo.pulsewidth_us(pulse_us);

    const char* dir;
    int speed = 0;

    if (pulse_us <= 1400) {
        dir = "CW ";
        speed = (1400 - pulse_us) / 4; // up to ~100%
        led = 0;
    } else if (pulse_us >= 1600) {
        dir = "CCW";
        speed = (pulse_us - 1600) / 4;
        led = 0;
    } else {
        dir = "STOP";
        speed = 0;
        led = 1;
    }

    printf("VAL:%3d → %4dμs %s | Speed: ", value, pulse_us, dir);
    printSpeedBar(speed);
    printf("\n");
}

void processFrame(uint8_t* frame, uint16_t length) {
    if (frame[0] == 0x90 && length >= 28) {
        uint8_t* encrypted_payload = &frame[12];
        uint8_t decrypted[16] = {0};

        decryptData(encrypted_payload, decrypted, 16);

        int value = 0;
        bool valid = false;
        for (int i = 0; i < 3; i++) {
            if (decrypted[i] >= '0' && decrypted[i] <= '9') {
                value = value * 10 + (decrypted[i] - '0');
                valid = true;
            }
        }

        if (valid && value <= 255) {
            printf("Decrypted Payload: %s\n", decrypted);
            setServoMovement(value);
        } else {
            printf("Invalid decrypted data: ");
            for (int i = 0; i < 16; i++) printf("%02X ", decrypted[i]);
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

                if (bytes_received >= frame_length + 3) {
                    uint8_t calc_checksum = 0;
                    for (int i = 0; i < frame_length; i++) {
                        calc_checksum += frame[i + 2];
                    }
                    uint8_t received_checksum = frame[frame_length + 2];

                    if ((uint8_t)(calc_checksum + received_checksum) == 0xFF) {
                        processFrame(&frame[2], frame_length);
                    } else {
                        printf("Checksum fail (calc: 0x%02X, recv: 0x%02X)\n",
                               (uint8_t)(0xFF - calc_checksum), received_checksum);
                    }
                    state = WAIT_START;
                }
                break;
        }
    }
}

int main() {
    servo.period_ms(20);
    router.set_format(8, BufferedSerial::None, 1);
    mbedtls_aes_init(&aes);
    mbedtls_aes_setkey_dec(&aes, NETWORK_KEY, 128);

    printf("\nXBee Secure Receiver v4.0\n");
    printf("AES + Direction + Speed Meter + LED\n");

    setServoMovement(0);
    ThisThread::sleep_for(500ms);
    setServoMovement(255);
    ThisThread::sleep_for(500ms);
    setServoMovement(127);
    printf("Ready.\n");

    while (true) {
        parseXBeeData();
        ThisThread::sleep_for(1ms);
    }

    mbedtls_aes_free(&aes);
}
