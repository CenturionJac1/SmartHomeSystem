#ifndef NODE_PROTOCOL_H
#define NODE_PROTOCOL_H

#include <stdint.h>

#define NODE_UDP_PORT    4210
#define CENTRAL_UDP_PORT 4211

#define NODE_PROTOCOL_VERSION 1
#define NODE_PACKET_SIZE 10

/* Message types */
#define MSG_STATUS_REQUEST     1
#define MSG_CONTROL            2
#define MSG_RESPONSE           3
#define MSG_DISCOVERY_REQUEST  4
#define MSG_DISCOVERY_RESPONSE 5
#define MSG_SETPOINT           6

/* Control commands */
#define CMD_AUTO 0
#define CMD_ON   1
#define CMD_OFF  2

/* Unique device IDs */
#define NODE_ID_LIGHT        1
#define NODE_ID_OUTLET       2
#define NODE_ID_HUMIDIFIER_1 3
#define NODE_ID_HUMIDIFIER_2 4
#define NODE_ID_SOIL         5
#define NODE_ID_BROADCAST    255

/* Device profiles */
#define NODE_PROFILE_AUTO            0
#define NODE_PROFILE_LIGHT           1
#define NODE_PROFILE_SOIL_HUMIDIFIER 2
#define NODE_PROFILE_POWER_OUTLET    3
#define NODE_PROFILE_HUMIDIFIER      4
#define NODE_PROFILE_SOIL            5

/* Light states */
#define NODE_STATE_AUTO_OFF   0
#define NODE_STATE_AUTO_ON    1
#define NODE_STATE_MANUAL_ON  2
#define NODE_STATE_MANUAL_OFF 3
#define NODE_STATE_ERROR      4

/* Result codes */
#define RESULT_OK                 0
#define RESULT_BAD_NODE           1
#define RESULT_BAD_LIGHT          2
#define RESULT_BAD_COMMAND        3
#define RESULT_BAD_REQUEST        4
#define RESULT_NOT_IMPLEMENTED    5
#define RESULT_DEVICE_UNAVAILABLE 6

#define NODE_MAGIC_0 'N'
#define NODE_MAGIC_1 'D'

/* Discovery packet based on Brandon's original protocol */
typedef struct __attribute__((packed)) {
    uint8_t magic[2];
    uint8_t version;
    uint8_t messageType;

    uint8_t sequenceHigh;
    uint8_t sequenceLow;

    uint8_t nodeID;
    uint8_t lightID;

    uint8_t value;
    uint8_t result;
} NodePacket;

#ifdef __cplusplus
static_assert(sizeof(NodePacket) == NODE_PACKET_SIZE,
              "NodePacket must be exactly 10 bytes");
#else
_Static_assert(sizeof(NodePacket) == NODE_PACKET_SIZE,
               "NodePacket must be exactly 10 bytes");
#endif

static inline void packetSetSequence(
    NodePacket *packet,
    uint16_t sequence)
{
    packet->sequenceHigh = (uint8_t)(sequence >> 8);
    packet->sequenceLow = (uint8_t)(sequence & 0xFF);
}

static inline uint16_t packetGetSequence(
    const NodePacket *packet)
{
    return ((uint16_t)packet->sequenceHigh << 8) |
           packet->sequenceLow;
}

#endif