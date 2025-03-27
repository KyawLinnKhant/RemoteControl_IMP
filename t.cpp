#include "mbed.h"
#include "mbedtls/aes.h"
#include <cstdio>
#include <cstring>

#define BUFFSIZE 64
#define XBEE_BAUD 9600

BufferedSerial pc(USBTX, USBRX, 115200);
BufferedSerial router(PA_11, PA_12, XBEE_BAUD);

AnalogIn pot(A5);
AnalogIn ldr(A4);
DigitalIn button(USER_BUTTON);
char xbeeBuff[BUFFSIZE] = {0};

const uint8_t NETWORK_KEY[16] = {
    0x01, 0x23, 0x45, 0x67,
    0x89, 0xAB, 0xCD, 0xEF,
    0xFE, 0xDC, 0xBA, 0x98,
    0x76, 0x54, 0x32, 0x10
};

mbedtls_aes_context aes;

enum Mode { POT_MODE, LDR_MODE };
Mode currentMode = POT_MODE;

Timer buttonTimer;
bool buttonPrev = false;

void encryptData(const uint8_t *input, uint8_t *output, size_t length) {
    uint8_t iv[16] = {0};  // Use fixed IV (for now)
    mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_ENCRYPT, length, iv, input, output);
}

void CreateSecureMessage(char *xbeeMsg, uint16_t sensorValue) {
    const uint8_t startByte = 0x7E;
    const uint8_t type = 0x10;  // Transmit Request
    const uint8_t frameID = 0x01;
    const uint8_t destAdd1[8] = {0x00, 0x13, 0xA2, 0x00, 0x42, 0x34, 0x71, 0xAF};
    const uint8_t destAdd2[2] = {0xFF, 0xFE};
    const uint8_t broadcastRad = 0x00;
    const uint8_t options = 0x02; // encryption

    char plaintext[16] = {0};
    snprintf(plaintext, sizeof(plaintext), "%03u%c", sensorValue,
             currentMode == POT_MODE ? 'P' : 'L');  // Add mode identifier

    uint8_t encrypted[16] = {0};
    encryptData((const uint8_t *)plaintext, encrypted, 16);

    uint16_t length = 14 + 16;
    uint8_t checksum = 0;

    checksum += type + frameID;
    for (int i = 0; i < 8; i++) checksum += destAdd1[i];
    checksum += destAdd2[0] + destAdd2[1];
    checksum += broadcastRad + options;
    for (int i = 0; i < 16; i++) checksum += encrypted[i];
    checksum = 0xFF - checksum;

    int offset = 0;
    xbeeMsg[offset++] = startByte;
    xbeeMsg[offset++] = (length >> 8) & 0xFF;
    xbeeMsg[offset++] = length & 0xFF;
    xbeeMsg[offset++] = type;
    xbeeMsg[offset++] = frameID;
    for (int i = 0; i < 8; i++) xbeeMsg[offset++] = destAdd1[i];
    xbeeMsg[offset++] = destAdd2[0];
    xbeeMsg[offset++] = destAdd2[1];
    xbeeMsg[offset++] = broadcastRad;
    xbeeMsg[offset++] = options;
    for (int i = 0; i < 16; i++) xbeeMsg[offset++] = encrypted[i];
    xbeeMsg[offset++] = checksum;
}

void checkButtonHold() {
    bool pressed = !button.read();  // Active LOW

    if (pressed && !buttonPrev) {
        buttonTimer.reset();
        buttonTimer.start();
    } else if (!pressed && buttonPrev) {
        buttonTimer.stop();
    }

    if (pressed && buttonTimer.read() >= 3.0f) {
        // Toggle mode
        currentMode = (currentMode == POT_MODE) ? LDR_MODE : POT_MODE;
        printf("Mode switched to: %s\n", currentMode == POT_MODE ? "POT" : "LDR");
        ThisThread::sleep_for(500ms);  // Debounce + prevent multiple toggles
        buttonTimer.stop();
        buttonTimer.reset();
    }

    buttonPrev = pressed;
}

int main() {
    mbedtls_aes_init(&aes);
    mbedtls_aes_setkey_enc(&aes, NETWORK_KEY, 128);

    printf("\nSecure XBee Transmitter - Potentiometer + LDR\n");
    printf("Hold button for 3s to switch mode.\n");

    while (true) {
        checkButtonHold();

        // Read sensor
        uint16_t value = (currentMode == POT_MODE ? pot : ldr).read_u16() >> 8;
        printf("[%s] Sensor Value: %u\n", currentMode == POT_MODE ? "POT" : "LDR", value);

        // Encrypt and send
        CreateSecureMessage(xbeeBuff, value);
        router.write(xbeeBuff, 4 + (xbeeBuff[1] << 8) + xbeeBuff[2]);

        ThisThread::sleep_for(200ms);
    }

    mbedtls_aes_free(&aes);
}
