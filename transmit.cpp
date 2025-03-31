#include "mbed.h"               // Mbed OS core library
#include "mbedtls/aes.h"        // Mbed TLS AES encryption library
#include <cstdio>               // Standard I/O functions
#include <cstring>              // String manipulation functions

// Constants
#define BUFFSIZE 64             // Size of XBee message buffer
#define XBEE_BAUD 9600          // Baud rate for XBee communication

// Serial interfaces: PC for debug, router for XBee
BufferedSerial pc(USBTX, USBRX, 115200);       // USB serial for debugging
BufferedSerial router(PA_11, PA_12, XBEE_BAUD); // Serial for XBee module

// Inputs
AnalogIn pot(A5);         // Potentiometer input (analog)
AnalogIn ldr(A4);         // Light Dependent Resistor input (analog)
DigitalIn button(PB_13);  // User button (digital, active LOW)

// Message buffer for XBee frames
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

// Enum to manage input mode switching (potentiometer or LDR)
enum Mode { POT_MODE, LDR_MODE };
Mode currentMode = POT_MODE;  // Default to potentiometer mode

// Button press timing variables
Timer buttonTimer;        // Timer to measure button hold duration
bool buttonPrev = false; // Previous button state for edge detection

/**
 * Encrypts data using AES-CBC mode
 * @param input Pointer to input data to encrypt
 * @param output Pointer to output buffer for encrypted data
 * @param length Length of data to encrypt (must be multiple of 16)
 */
void encryptData(const uint8_t *input, uint8_t *output, size_t length) {
    uint8_t iv[16] = {0};  // Initialization vector (fixed for simplicity)
    // Perform AES-CBC encryption
    mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_ENCRYPT, length, iv, input, output);
}

/**
 * Constructs an encrypted Zigbee API frame with sensor data
 * @param xbeeMsg Pointer to buffer for the XBee frame
 * @param sensorValue Sensor reading to transmit
 */
void CreateSecureMessage(char *xbeeMsg, uint16_t sensorValue) {
    // XBee API frame constants
    const uint8_t startByte = 0x7E;      // Frame delimiter
    const uint8_t type = 0x10;           // Transmit Request frame type
    const uint8_t frameID = 0x01;        // Frame identifier
    // Destination address (64-bit)
    const uint8_t destAdd1[8] = {0x00, 0x13, 0xA2, 0x00, 0x42, 0x34, 0x71, 0xAF};
    const uint8_t destAdd2[2] = {0xFF, 0xFE};  // 16-bit unknown address
    const uint8_t broadcastRad = 0x00;   // Broadcast radius
    const uint8_t options = 0x02;        // Enable encryption option

    // Prepare plaintext with sensor value and mode identifier (e.g., "128P")
    char plaintext[16] = {0};
    snprintf(plaintext, sizeof(plaintext), "%03u%c", sensorValue,
             currentMode == POT_MODE ? 'P' : 'L');

    // Encrypt the data
    uint8_t encrypted[16] = {0};
    encryptData((const uint8_t *)plaintext, encrypted, 16);

    // Calculate frame length (14 bytes header + 16 bytes encrypted data)
    uint16_t length = 14 + 16;
    uint8_t checksum = 0;  // Checksum accumulator

    // Calculate checksum: sum all bytes after length up to data
    checksum += type + frameID;
    for (int i = 0; i < 8; i++) checksum += destAdd1[i];
    checksum += destAdd2[0] + destAdd2[1] + broadcastRad + options;
    for (int i = 0; i < 16; i++) checksum += encrypted[i];
    checksum = 0xFF - checksum;  // Final checksum is 0xFF - sum

    // Assemble final frame byte by byte
    int offset = 0;
    xbeeMsg[offset++] = startByte;              // Start delimiter
    xbeeMsg[offset++] = (length >> 8) & 0xFF;   // Length high byte
    xbeeMsg[offset++] = length & 0xFF;          // Length low byte
    xbeeMsg[offset++] = type;                   // Frame type
    xbeeMsg[offset++] = frameID;                // Frame ID
    for (int i = 0; i < 8; i++) xbeeMsg[offset++] = destAdd1[i]; // 64-bit address
    xbeeMsg[offset++] = destAdd2[0];            // 16-bit address high
    xbeeMsg[offset++] = destAdd2[1];            // 16-bit address low
    xbeeMsg[offset++] = broadcastRad;           // Broadcast radius
    xbeeMsg[offset++] = options;                // Transmit options
    for (int i = 0; i < 16; i++) xbeeMsg[offset++] = encrypted[i]; // Encrypted payload
    xbeeMsg[offset++] = checksum;               // Frame checksum
}

/**
 * Checks for button hold to switch between sensor modes
 * Switches mode after 3 second hold
 */
void checkButtonHold() {
    bool pressed = !button.read();  // Read button (active LOW means pressed when false)

    // Button state change detection
    if (pressed && !buttonPrev) {
        // Button just pressed - start timer
        buttonTimer.reset();
        buttonTimer.start();
    } else if (!pressed && buttonPrev) {
        // Button just released - stop timer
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

    buttonPrev = pressed;  // Update previous button state
}

/**
 * Main program entry point
 */
int main() {
    // Initialize AES context
    mbedtls_aes_init(&aes);
    mbedtls_aes_setkey_enc(&aes, NETWORK_KEY, 128);  // Set encryption key

    printf("\nSecure XBee Transmitter - Potentiometer + LDR\n");
    printf("Hold button for 3s to switch mode.\n");

    // Main program loop
    while (true) {
        checkButtonHold();  // Check for mode switch button press

        // Read analog value and scale to 8-bit (0-255)
        // Select sensor based on current mode and read value
        uint16_t value = (currentMode == POT_MODE ? pot : ldr).read_u16() >> 8;
        printf("[%s] Sensor Value: %u\n", currentMode == POT_MODE ? "POT" : "LDR", value);

        // Create and send encrypted Zigbee message
        CreateSecureMessage(xbeeBuff, value);
        // Calculate frame length from header and send complete frame
        router.write(xbeeBuff, 4 + (xbeeBuff[1] << 8) + xbeeBuff[2]);

        ThisThread::sleep_for(200ms);  // Sampling delay between readings
    }

    // Clean up AES context (unreachable in this case)
    mbedtls_aes_free(&aes);
}
