#include "mbed.h"
#include "mbedtls/aes.h"
#include <cstdio>
#include <cstring>

// Constants
#define BUFFSIZE 64
#define XBEE_BAUD 9600

// Serial interfaces: PC for debug, router for XBee
BufferedSerial pc(USBTX, USBRX, 115200);
BufferedSerial router(PA_11, PA_12, XBEE_BAUD);

// Inputs
AnalogIn pot(A5);         // Potentiometer input
AnalogIn ldr(A4);         // LDR sensor input
DigitalIn button(USER_BUTTON);  // User button (active LOW)

// Message buffer
char xbeeBuff[BUFFSIZE] = {0};

// 128-bit AES key for encryption (shared between both MCUs)
const uint8_t NETWORK_KEY[16] = {
    0x01, 0x23, 0x45, 0x67,
    0x89, 0xAB, 0xCD, 0xEF,
    0xFE, 0xDC, 0xBA, 0x98,
    0x76, 0x54, 0x32, 0x10
};

// AES context for encryption
mbedtls_aes_context aes;

// Enum to manage input mode switching
enum Mode { POT_MODE, LDR_MODE };
Mode currentMode = POT_MODE;

// Button press timing
Timer buttonTimer;
bool buttonPrev = false;

// AES encryption using CBC mode
void encryptData(const uint8_t *input, uint8_t *output, size_t length) {
    uint8_t iv[16] = {0};  // Fixed IV (for simplicity)
    mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_ENCRYPT, length, iv, input, output);
}

// Construct encrypted Zigbee API frame
void CreateSecureMessage(char *xbeeMsg, uint16_t sensorValue) {
    const uint8_t startByte = 0x7E;
    const uint8_t type = 0x10;          // Transmit Request frame
    const uint8_t frameID = 0x01;
    const uint8_t destAdd1[8] = {0x00, 0x13, 0xA2, 0x00, 0x42, 0x34, 0x71, 0xAF};  // 64-bit address
    const uint8_t destAdd2[2] = {0xFF, 0xFE};  // 16-bit unknown address
    const uint8_t broadcastRad = 0x00;
    const uint8_t options = 0x02;       // Enable encryption

    // Prepare plaintext with sensor value and mode identifier (e.g., "128P")
    char plaintext[16] = {0};
    snprintf(plaintext, sizeof(plaintext), "%03u%c", sensorValue,
             currentMode == POT_MODE ? 'P' : 'L');

    // Encrypt the data
    uint8_t encrypted[16] = {0};
    encryptData((const uint8_t *)plaintext, encrypted, 16);

    // Calculate frame length and checksum
    uint16_t length = 14 + 16;
    uint8_t checksum = 0;

    // Checksum: sum all bytes after length up to data
    checksum += type + frameID;
    for (int i = 0; i < 8; i++) checksum += destAdd1[i];
    checksum += destAdd2[0] + destAdd2[1] + broadcastRad + options;
    for (int i = 0; i < 16; i++) checksum += encrypted[i];
    checksum = 0xFF - checksum;

    // Assemble final frame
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

// Handle 3-second button hold to switch sensor mode
void checkButtonHold() {
    bool pressed = !button.read();  // Active LOW

    if (pressed && !buttonPrev) {
        buttonTimer.reset();
        buttonTimer.start();
    } else if (!pressed && buttonPrev) {
        buttonTimer.stop();
    }

    // If button held for 3 seconds, toggle mode
    if (pressed && buttonTimer.read() >= 3.0f) {
        currentMode = (currentMode == POT_MODE) ? LDR_MODE : POT_MODE;
        printf("Mode switched to: %s\n", currentMode == POT_MODE ? "POT" : "LDR");

        ThisThread::sleep_for(500ms);  // Debounce delay
        buttonTimer.stop();
        buttonTimer.reset();
    }

    buttonPrev = pressed;
}

int main() {
    // Init AES context
    mbedtls_aes_init(&aes);
    mbedtls_aes_setkey_enc(&aes, NETWORK_KEY, 128);

    printf("\nSecure XBee Transmitter - Potentiometer + LDR\n");
    printf("Hold button for 3s to switch mode.\n");

    while (true) {
        checkButtonHold();  // Check for mode switch

        // Read analog value and scale to 8-bit (0-255)
        uint16_t value = (currentMode == POT_MODE ? pot : ldr).read_u16() >> 8;
        printf("[%s] Sensor Value: %u\n", currentMode == POT_MODE ? "POT" : "LDR", value);

        // Create and send encrypted Zigbee message
        CreateSecureMessage(xbeeBuff, value);
        router.write(xbeeBuff, 4 + (xbeeBuff[1] << 8) + xbeeBuff[2]);

        ThisThread::sleep_for(200ms);  // Sampling delay
    }

    mbedtls_aes_free(&aes);
}
