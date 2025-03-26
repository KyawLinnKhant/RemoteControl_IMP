#include "mbed.h"
#include <string>

#define BUFFSIZE 64
#define XBEE_BAUD 9600

BufferedSerial pc(USBTX, USBRX, 115200);
BufferedSerial router(PA_11, PA_12, XBEE_BAUD);
AnalogIn pot(A5);
uint8_t xbeeBuff[BUFFSIZE] = {0};

// Destination XBee address (must match receiver's address)
const uint8_t DEST_ADDR_64[] = {0x00, 0x13, 0xA2, 0x00, 0x42, 0x34, 0x71, 0xAF};
const uint8_t DEST_ADDR_16[] = {0xFF, 0xFE}; // Unknown 16-bit address

void createXBeeFrame(uint8_t* buffer, const char* payload) {
    const uint8_t start = 0x7E;
    const uint8_t type = 0x10; // Transmit Request
    const uint8_t frame_id = 0x01;
    const uint8_t options = 0x00;
    uint8_t payload_len = strlen(payload);
    
    // Calculate frame length (excluding start, length, checksum)
    uint16_t frame_len = 14 + payload_len;
    
    uint8_t checksum = 0;
    int pos = 0;
    
    // Start delimiter (not included in checksum)
    buffer[pos++] = start;
    
    // Length bytes (big endian)
    buffer[pos++] = (frame_len >> 8) & 0xFF;
    buffer[pos++] = frame_len & 0xFF;
    
    // Frame data (all included in checksum)
    buffer[pos] = type; checksum += buffer[pos++];
    buffer[pos] = frame_id; checksum += buffer[pos++];
    
    // 64-bit destination address
    for (int i = 0; i < 8; i++) {
        buffer[pos] = DEST_ADDR_64[i];
        checksum += buffer[pos++];
    }
    
    // 16-bit destination address
    for (int i = 0; i < 2; i++) {
        buffer[pos] = DEST_ADDR_16[i];
        checksum += buffer[pos++];
    }
    
    // Broadcast radius and options
    buffer[pos] = 0x00; checksum += buffer[pos++]; // Broadcast radius
    buffer[pos] = options; checksum += buffer[pos++];
    
    // Payload
    for (int i = 0; i < payload_len; i++) {
        buffer[pos] = payload[i];
        checksum += buffer[pos++];
    }
    
    // Checksum
    buffer[pos++] = 0xFF - checksum;
}

int main() {
    printf("\nXBee Transmitter v6.0 - FINAL\n");
    printf("Destination: ");
    for (int i = 0; i < 8; i++) printf("%02X ", DEST_ADDR_64[i]);
    printf("\n");
    
    while (true) {
        // Read and scale potentiometer (0-255)
        uint16_t potValue = pot.read_u16() >> 8;
        printf("Pot: %d\n", potValue);
        
        // Create 3-digit string payload
        char payload[4];
        snprintf(payload, sizeof(payload), "%03d", potValue);
        
        // Create and send XBee frame
        createXBeeFrame(xbeeBuff, payload);
        
        // Calculate total frame length (start + len + frame_len + checksum)
        uint16_t total_len = 3 + (xbeeBuff[1] << 8 | xbeeBuff[2]) + 1;
        router.write(xbeeBuff, total_len);
        
        ThisThread::sleep_for(100ms);
    }
}
