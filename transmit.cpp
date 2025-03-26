#include "mbed.h"
#include <stdio.h>
#include <string.h>

#define BUFFSIZE 30  // Adjusted for XBee API frame

BufferedSerial pc(USBTX, USBRX, 9600);
BufferedSerial router(PA_11, PA_12, 9600);
AnalogIn pot(A5);
char xbeeBuff[BUFFSIZE] = {0};

void CreateMessage(char *xbeeMsg, uint16_t potValue) {
    const char startByte = 0x7E;
    const char type = 0x10;  // Transmit Request
    const char frameID = 0x01;
    const char destAdd1[] = {0x00, 0x13, 0xA2, 0x00, 0x42, 0x34, 0x71, 0xAF};
    const char destAdd2[] = {0xFF, 0xFE};
    const char broadcastRad = 0x00;
    const char options = 0x00;

    char msg[4];
    sprintf(msg, "%03u", potValue);  // 3-digit string
    
    // Calculate length (bytes after length field)
    uint16_t length = 14 + strlen(msg);  // 14 fixed bytes + message
    
    // Calculate checksum
    uint8_t checksum = 0;
    checksum += type;
    checksum += frameID;
    for (int i = 0; i < 8; i++) checksum += destAdd1[i];
    checksum += destAdd2[0] + destAdd2[1];
    checksum += broadcastRad + options;
    for (int i = 0; i < strlen(msg); i++) checksum += msg[i];
    checksum = 0xFF - checksum;

    // Construct frame
    int offset = 0;
    xbeeMsg[offset++] = startByte;
    xbeeMsg[offset++] = (length >> 8) & 0xFF;  // Length MSB
    xbeeMsg[offset++] = length & 0xFF;        // Length LSB
    xbeeMsg[offset++] = type;
    xbeeMsg[offset++] = frameID;
    for (int i = 0; i < 8; i++) xbeeMsg[offset++] = destAdd1[i];
    xbeeMsg[offset++] = destAdd2[0];
    xbeeMsg[offset++] = destAdd2[1];
    xbeeMsg[offset++] = broadcastRad;
    xbeeMsg[offset++] = options;
    for (int i = 0; i < strlen(msg); i++) xbeeMsg[offset++] = msg[i];
    xbeeMsg[offset++] = checksum;
}

int main() {
    const char destAdd1[] = {0x00, 0x13, 0xA2, 0x00, 0x42, 0x34, 0x71, 0xAF}; 
    printf("Destination Address: ");
    for (int i = 0; i < 8; i++) {
        printf("%02X ", (unsigned char)destAdd1[i]);
    }
    printf("\n");

    while (true) {
        uint16_t potValue = pot.read_u16() >> 8;
        printf("Potentiometer Value: %u\n", potValue);

        CreateMessage(xbeeBuff, potValue);
        
        // Calculate total frame length: 1(start) + 2(length) + length + 1(checksum)
        router.write(xbeeBuff, 4 + xbeeBuff[1] * 256 + xbeeBuff[2]);
        
        ThisThread::sleep_for(500ms);
    }
}
