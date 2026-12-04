

#include <WiFi.h>
#include <WiFiUdp.h>
#include <WebServer.h>
#include <ArduinoJson.h>
#include <string.h>

#include "nodeProtocol.h"

const char* ssid = "YOUR_WIFI_NAME";
const char* password = "YOUR_WIFI_PASSWORD";

IPAddress controllerIP(192, 168, 1, 100);
IPAddress gateway(192, 168, 1, 1);
IPAddress subnet(255, 255, 255, 0);

WebServer server(80);
WiFiUDP udp;

#define MAX_NODES 10
#define UDP_TIMEOUT_MS 400
#define DISCOVERY_WINDOW_MS 400
#define DISCOVERY_INTERVAL_MS 15000
#define RECONNECT_INTERVAL_MS 5000

struct Node {
    uint8_t nodeID;
    IPAddress IP;
    uint8_t profile;
    bool online;
    unsigned long lastSeen;
};

Node nodes[MAX_NODES];
int numNodes = 0;

uint16_t sequenceNumber = 0;

unsigned long lastReconnectAttempt = 0;
unsigned long lastDiscovery = 0;

bool udpStarted = false;
bool wifiWasConnected = false;

uint16_t nextSequence() {
    sequenceNumber++;
    return sequenceNumber;
}

const char* getProfileName(uint8_t profile) {
    switch (profile) {
        case NODE_PROFILE_LIGHT:
            return "light";

        case NODE_PROFILE_SOIL_HUMIDIFIER:
            return "soil_humidifier";

        case NODE_PROFILE_POWER_OUTLET:
            return "power_outlet";

        default:
            return "unknown";
    }
}

const char* getLightStateName(uint8_t state) {
    switch (state) {
        case NODE_STATE_AUTO_OFF:
            return "auto_off";

        case NODE_STATE_AUTO_ON:
            return "auto_on";

        case NODE_STATE_MANUAL_ON:
            return "manual_on";

        case NODE_STATE_MANUAL_OFF:
            return "manual_off";

        case NODE_STATE_ERROR:
            return "error";

        default:
            return "unknown";
    }
}

const char* getResultMessage(uint8_t result) {
    switch (result) {
        case RESULT_OK:
            return "Success";

        case RESULT_BAD_NODE:
            return "Bad node";

        case RESULT_BAD_LIGHT:
            return "Bad device ID";

        case RESULT_BAD_COMMAND:
            return "Bad command";

        case RESULT_BAD_REQUEST:
            return "Bad request";

        case RESULT_NOT_IMPLEMENTED:
            return "Not implemented";

        case RESULT_DEVICE_UNAVAILABLE:
            return "Device unavailable";

        default:
            return "Unknown error";
    }
}

Node* findNode(int nodeID) {
    for (int i = 0; i < numNodes; i++) {
        if (nodes[i].nodeID == nodeID) {
            return &nodes[i];
        }
    }

    return nullptr;
}

Node* addOrUpdateNode(
    uint8_t nodeID,
    IPAddress IP,
    uint8_t profile
) {
    Node* node = findNode(nodeID);

    if (node == nullptr) {
        if (numNodes >= MAX_NODES) {
            return nullptr;
        }

        node = &nodes[numNodes++];
    }

    node->nodeID = nodeID;
    node->IP = IP;
    node->profile = profile;
    node->online = true;
    node->lastSeen = millis();

    return node;
}

void addCorsHeaders() {
    server.sendHeader("Access-Control-Allow-Origin", "*");

    server.sendHeader(
        "Access-Control-Allow-Methods",
        "GET, POST, OPTIONS"
    );

    server.sendHeader(
        "Access-Control-Allow-Headers",
        "Content-Type"
    );
}

void sendJson(int code, JsonDocument& doc) {
    String output;

    serializeJson(doc, output);

    addCorsHeaders();

    server.send(code, "application/json", output);
}

void handleOptions() {
    addCorsHeaders();
    server.send(204);
}

IPAddress getBroadcastAddress() {
    IPAddress ip = WiFi.localIP();
    IPAddress mask = WiFi.subnetMask();

    return IPAddress(
        ip[0] | (uint8_t)~mask[0],
        ip[1] | (uint8_t)~mask[1],
        ip[2] | (uint8_t)~mask[2],
        ip[3] | (uint8_t)~mask[3]
    );
}

bool sendNodeRequest(
    const Node& node,
    uint8_t messageType,
    uint8_t deviceID,
    uint8_t value,
    NodePacket& response
) {
    if (!udpStarted || WiFi.status() != WL_CONNECTED) {
        return false;
    }

    while (udp.parsePacket() > 0) {
        while (udp.available()) {
            udp.read();
        }
    }

    NodePacket request = {};

    request.magic[0] = NODE_MAGIC_0;
    request.magic[1] = NODE_MAGIC_1;
    request.version = NODE_PROTOCOL_VERSION;
    request.messageType = messageType;

    packetSetSequence(
        &request,
        nextSequence()
    );

    request.nodeID = node.nodeID;
    request.lightID = deviceID;
    request.value = value;
    request.result = RESULT_OK;

    if (!udp.beginPacket(node.IP, NODE_UDP_PORT)) {
        return false;
    }

    udp.write(
        (const uint8_t*)&request,
        sizeof(request)
    );

    if (!udp.endPacket()) {
        return false;
    }

    uint16_t expectedSequence = packetGetSequence(&request);

    unsigned long start = millis();

    while (millis() - start < UDP_TIMEOUT_MS) {

        int packetSize = udp.parsePacket();

        if (packetSize <= 0) {
            delay(1);
            continue;
        }

        if (packetSize != sizeof(NodePacket)) {
            while (udp.available()) {
                udp.read();
            }

            continue;
        }

        NodePacket candidate = {};

        int received = udp.read(
            (uint8_t*)&candidate,
            sizeof(candidate)
        );

        if (received != sizeof(candidate)) {
            continue;
        }

        if (candidate.magic[0] != NODE_MAGIC_0 ||
            candidate.magic[1] != NODE_MAGIC_1 ||
            candidate.version != NODE_PROTOCOL_VERSION ||
            candidate.nodeID != node.nodeID ||
            candidate.messageType != MSG_RESPONSE ||
            packetGetSequence(&candidate) != expectedSequence) {
            continue;
        }

        response = candidate;
        return true;
    }

    return false;
}

void discoverNodes() {
    if (!udpStarted || WiFi.status() != WL_CONNECTED) {
        return;
    }

    for (int i = 0; i < numNodes; i++) {
        nodes[i].online = false;
    }

    while (udp.parsePacket() > 0) {
        while (udp.available()) {
            udp.read();
        }
    }

    NodePacket request = {};

    request.magic[0] = NODE_MAGIC_0;
    request.magic[1] = NODE_MAGIC_1;
    request.version = NODE_PROTOCOL_VERSION;
    request.messageType = MSG_DISCOVERY_REQUEST;

    packetSetSequence(
        &request,
        nextSequence()
    );

    request.nodeID = NODE_ID_BROADCAST;
    request.lightID = 0;
    request.value = 0;
    request.result = RESULT_OK;

    IPAddress broadcastIP = getBroadcastAddress();

    if (!udp.beginPacket(broadcastIP, NODE_UDP_PORT)) {
        return;
    }

    udp.write(
        (const uint8_t*)&request,
        sizeof(request)
    );

    if (!udp.endPacket()) {
        return;
    }

    unsigned long start = millis();

    while (millis() - start < DISCOVERY_WINDOW_MS) {

        int packetSize = udp.parsePacket();

        if (packetSize <= 0) {
            delay(1);
            continue;
        }

        if (packetSize != sizeof(NodePacket)) {
            while (udp.available()) {
                udp.read();
            }

            continue;
        }

        IPAddress senderIP = udp.remoteIP();

        NodePacket response = {};

        int received = udp.read(
            (uint8_t*)&response,
            sizeof(response)
        );

        if (received != sizeof(response)) {
            continue;
        }

        if (response.magic[0] != NODE_MAGIC_0 ||
            response.magic[1] != NODE_MAGIC_1 ||
            response.version != NODE_PROTOCOL_VERSION ||
            response.messageType != MSG_DISCOVERY_RESPONSE ||
            response.nodeID == NODE_ID_BROADCAST ||
            packetGetSequence(&response) !=
                packetGetSequence(&request)) {
            continue;
        }

        Node* node = addOrUpdateNode(
            response.nodeID,
            senderIP,
            response.value
        );

        if (node != nullptr) {
            Serial.printf(
                "Discovered node %u at %s, profile: %s\n",
                node->nodeID,
                node->IP.toString().c_str(),
                getProfileName(node->profile)
            );
        }
    }

    lastDiscovery = millis();
}

bool getNodeStatus(
    Node& node,
    NodePacket& response
) {
    bool received = sendNodeRequest(
        node,
        MSG_STATUS_REQUEST,
        0,
        0,
        response
    );

    node.online = received;

    if (received) {
        node.lastSeen = millis();
    }

    return received;
}

void handlePing() {
    JsonDocument doc;

    doc["controller"] = "online";
    doc["wifiConnected"] = WiFi.status() == WL_CONNECTED;
    doc["ip"] = WiFi.localIP().toString();
    doc["discoveredNodes"] = numNodes;

    sendJson(200, doc);
}

void handleDiscover() {
    discoverNodes();

    JsonDocument doc;

    JsonArray results = doc["nodes"].to<JsonArray>();

    for (int i = 0; i < numNodes; i++) {
        JsonObject item = results.add<JsonObject>();

        item["node"] = nodes[i].nodeID;
        item["ip"] = nodes[i].IP.toString();
        item["profile"] = getProfileName(nodes[i].profile);
        item["online"] = nodes[i].online;
    }

    sendJson(200, doc);
}

void handleStatus() {
    int requestedNode = -1;

    if (server.hasArg("node")) {
        requestedNode = server.arg("node").toInt();

        if (findNode(requestedNode) == nullptr) {
            JsonDocument error;

            error["error"] = "Unknown node ID";

            sendJson(404, error);
            return;
        }
    }

    JsonDocument doc;

    JsonArray results = doc["nodes"].to<JsonArray>();

    bool allOnline = true;
    int checkedNodes = 0;

    for (int i = 0; i < numNodes; i++) {
        Node& node = nodes[i];

        if (requestedNode != -1 &&
            node.nodeID != requestedNode) {
            continue;
        }

        NodePacket response = {};

        bool online = getNodeStatus(node, response);

        checkedNodes++;

        JsonObject item = results.add<JsonObject>();

        item["node"] = node.nodeID;
        item["ip"] = node.IP.toString();
        item["profile"] = getProfileName(node.profile);
        item["online"] = online;

        if (!online) {
            item["message"] = "Node did not respond";
            allOnline = false;
            continue;
        }

        item["lastSeenMsAgo"] = millis() - node.lastSeen;

        if (response.result != RESULT_OK) {
            item["message"] = getResultMessage(response.result);
            allOnline = false;
            continue;
        }

        switch (node.profile) {

            case NODE_PROFILE_LIGHT:

                item["lightState"] =
                    getLightStateName(response.value);

                break;

            case NODE_PROFILE_SOIL_HUMIDIFIER:

                item["moisturePercent"] = response.value;

                break;

            case NODE_PROFILE_POWER_OUTLET:

                item["outletOn"] = response.value != 0;

                break;

            default:

                item["message"] = "Unknown device profile";
                allOnline = false;
                break;
        }
    }

    doc["allOnline"] = checkedNodes > 0 && allOnline;

    sendJson(200, doc);
}

bool sendLightCommand(
    const Node& node,
    uint8_t lightID,
    const String& state,
    String& responseMessage
) {
    uint8_t command;

    if (state == "on") {
        command = CMD_ON;
    } else if (state == "off") {
        command = CMD_OFF;
    } else if (state == "auto") {
        command = CMD_AUTO;
    } else {
        responseMessage = "Invalid light state";
        return false;
    }

    NodePacket response = {};

    bool received = sendNodeRequest(
        node,
        MSG_CONTROL,
        lightID,
        command,
        response
    );

    if (!received) {
        responseMessage = "Node did not respond";
        return false;
    }

    responseMessage = getResultMessage(response.result);

    return response.result == RESULT_OK;
}

void handleControl() {
    JsonDocument request;

    DeserializationError error = deserializeJson(
        request,
        server.arg("plain")
    );

    if (error) {
        JsonDocument doc;

        doc["error"] = "Invalid JSON request body";

        sendJson(400, doc);
        return;
    }

    if (!request["node"].is<int>()) {
        JsonDocument doc;

        doc["error"] = "Required field: node";

        sendJson(400, doc);
        return;
    }

    int nodeID = request["node"].as<int>();

    if (nodeID <= 0 || nodeID > 254) {
        JsonDocument doc;

        doc["error"] = "Invalid node ID";

        sendJson(400, doc);
        return;
    }

    Node* node = findNode(nodeID);

    if (node == nullptr) {
        JsonDocument doc;

        doc["error"] = "Unknown node ID";

        sendJson(404, doc);
        return;
    }

    if (!node->online) {
        JsonDocument doc;

        doc["error"] = "Node is offline";

        sendJson(503, doc);
        return;
    }

    if (node->profile == NODE_PROFILE_SOIL_HUMIDIFIER) {

        // Moisture setpoint forwarding goes here.

        JsonDocument doc;

        doc["success"] = false;
        doc["node"] = nodeID;
        doc["message"] = "Moisture control not implemented";

        sendJson(501, doc);
        return;
    }

    if (node->profile == NODE_PROFILE_POWER_OUTLET) {

        // Power outlet control forwarding goes here.

        JsonDocument doc;

        doc["success"] = false;
        doc["node"] = nodeID;
        doc["message"] = "Power control not implemented";

        sendJson(501, doc);
        return;
    }

    if (node->profile != NODE_PROFILE_LIGHT) {
        JsonDocument doc;

        doc["error"] = "Unsupported node profile";

        sendJson(400, doc);
        return;
    }

    if (!request["light"].is<int>() ||
        !request["state"].is<const char*>()) {

        JsonDocument doc;

        doc["error"] = "Required fields: node, light, state";

        sendJson(400, doc);
        return;
    }

    int lightID = request["light"].as<int>();

    String state = request["state"].as<String>();

    state.toLowerCase();

    if (lightID <= 0 ||
        (state != "on" &&
         state != "off" &&
         state != "auto")) {

        JsonDocument doc;

        doc["error"] = "Invalid light ID or state";

        sendJson(400, doc);
        return;
    }

    String responseMessage;

    bool success = sendLightCommand(
        *node,
        lightID,
        state,
        responseMessage
    );

    JsonDocument doc;

    doc["success"] = success;
    doc["node"] = nodeID;
    doc["light"] = lightID;
    doc["requestedState"] = state;
    doc["message"] = responseMessage;

    sendJson(success ? 200 : 502, doc);
}

void startUDP() {
    if (udpStarted) {
        return;
    }

    if (udp.begin(CENTRAL_UDP_PORT)) {
        udpStarted = true;

        Serial.printf(
            "UDP listening on port %d\n",
            CENTRAL_UDP_PORT
        );

        discoverNodes();
    } else {
        Serial.println("Failed to start UDP");
    }
}

void setup() {
    Serial.begin(115200);

    WiFi.mode(WIFI_STA);

    if (!WiFi.config(controllerIP, gateway, subnet)) {
        Serial.println("Failed to configure static IP");
    }

    WiFi.begin(ssid, password);

    server.on("/ping", HTTP_GET, handlePing);
    server.on("/status", HTTP_GET, handleStatus);
    server.on("/discover", HTTP_POST, handleDiscover);
    server.on("/control", HTTP_POST, handleControl);

    server.on("/ping", HTTP_OPTIONS, handleOptions);
    server.on("/status", HTTP_OPTIONS, handleOptions);
    server.on("/discover", HTTP_OPTIONS, handleOptions);
    server.on("/control", HTTP_OPTIONS, handleOptions);

    server.begin();

    Serial.println("Central controller HTTP server started");
}

void loop() {
    server.handleClient();

    if (WiFi.status() != WL_CONNECTED) {

        if (wifiWasConnected) {
            udp.stop();
            udpStarted = false;
            wifiWasConnected = false;
        }

        if (millis() - lastReconnectAttempt >=
            RECONNECT_INTERVAL_MS) {

            lastReconnectAttempt = millis();

            Serial.println("WiFi disconnected. Reconnecting...");

            WiFi.disconnect();
            WiFi.begin(ssid, password);
        }

        return;
    }

    if (!wifiWasConnected) {
        wifiWasConnected = true;
        startUDP();

        Serial.print("Controller IP: ");
        Serial.println(WiFi.localIP());
    }

    if (udpStarted &&
        millis() - lastDiscovery >= DISCOVERY_INTERVAL_MS) {

        discoverNodes();
    }
}
