#include "mbed.h"
#include <stdio.h>
#include <string.h>
#include "mbedtls/aes.h"

#define BUFFSIZE 64  // Increased buffer size for security overhead
#define XBEE_BAUD 9600

BufferedSerial pc(USBTX, USBRX, 115200);
BufferedSerial router(PA_11, PA_12, XBEE_BAUD);
AnalogIn pot(A5);
char xbeeBuff[BUFFSIZE] = {0};

// Security configuration
const uint8_t NETWORK_KEY[] = {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF, 
                              0xFE, 0xDC, 0xBA, 0x98, 0x76, 0x54, 0x32, 0x10};
mbedtls_aes_context aes;

/**
 * @brief Encrypts data using AES-128
 * @param input Plaintext data
 * @param output Encrypted data
 * @param length Length of data (must be multiple of 16)
 */
void encryptData(const uint8_t *input, uint8_t *output, size_t length) {
    uint8_t iv[16] = {0};  // Initialization vector
    mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_ENCRYPT, length, iv, input, output);
}

/**
 * @brief Creates a secure XBee API frame with encrypted payload
 * @param xbeeMsg Buffer to store the frame
 * @param potValue Sensor value to transmit
 */
void CreateSecureMessage(char *xbeeMsg, uint16_t potValue) {
    const uint8_t startByte = 0x7E;
    const uint8_t type = 0x10;  // Transmit Request
    const uint8_t frameID = 0x01;
    const uint8_t destAdd1[] = {0x00, 0x13, 0xA2, 0x00, 0x42, 0x34, 0x71, 0xAF}; // Replace with your coordinator address
    const uint8_t destAdd2[] = {0xFF, 0xFE};  // 16-bit address (unknown)
    const uint8_t broadcastRad = 0x00;
    const uint8_t options = 0x02;  // Enable encryption
    
    // Prepare plaintext message (3 digits + null terminator)
    char plaintext[4];
    snprintf(plaintext, sizeof(plaintext), "%03u", potValue);
    
    // Encrypt the message (AES-128 CBC)
    uint8_t encrypted[16] = {0};
    encryptData((const uint8_t*)plaintext, encrypted, 16);
    
    // Calculate length (bytes after length field)
    uint16_t length = 14 + 16;  // 14 fixed bytes + 16 encrypted bytes
    
    // Calculate checksum
    uint8_t checksum = 0;
    checksum += type;
    checksum += frameID;
    for (int i = 0; i < 8; i++) checksum += destAdd1[i];
    checksum += destAdd2[0] + destAdd2[1];
    checksum += broadcastRad + options;
    for (int i = 0; i < 16; i++) checksum += encrypted[i];
    checksum = 0xFF - checksum;

    // Construct frame
    int offset = 0;
    xbeeMsg[offset++] = startByte;
    xbeeMsg[offset++] = (length >> 8) & 0xFF;  // Length MSB
    xbeeMsg[offset++] = length & 0xFF;         // Length LSB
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

int main() {
    // Initialize AES encryption
    mbedtls_aes_init(&aes);
    mbedtls_aes_setkey_enc(&aes, NETWORK_KEY, 128);
    
    printf("\nZigbee Secure Transmitter v2.0\n");
    printf("Network Key: ");
    for (int i = 0; i < 16; i++) printf("%02X ", NETWORK_KEY[i]);
    printf("\n");
    
    // Main loop
    while (true) {
        // Read and scale potentiometer value (0-255)
        uint16_t potValue = pot.read_u16() >> 8;
        printf("Potentiometer Value: %u\n", potValue);

        // Create secure message
        CreateSecureMessage(xbeeBuff, potValue);
        
        // Send frame (start byte + length bytes + length + checksum)
        router.write(xbeeBuff, 4 + (xbeeBuff[1] << 8) + xbeeBuff[2]);
        
        // Reduced delay for better responsiveness
        ThisThread::sleep_for(100ms);
    }
    
    // Cleanup
    mbedtls_aes_free(&aes);
}
