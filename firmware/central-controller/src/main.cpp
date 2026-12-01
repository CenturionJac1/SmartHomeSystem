#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

const char* ssid = "김민주의 iPhone";
const char* password = "kimminju";

struct Node {
    int nodeID;
    const char* ip;
};

const Node nodes[] = {
    {1, "172.20.10.3"}
};

WebServer server(80);

const unsigned long reconnectInterval = 5000;
unsigned long lastReconnectAttempt = 0;

const Node* findNode(int nodeID) {
    for (const Node& node : nodes) {
        if (node.nodeID == nodeID) {
            return &node;
        }
    }
    return nullptr;
}

void addCorsHeaders() {
    server.sendHeader("Access-Control-Allow-Origin", "*");
    server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
    server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
}

void sendJson(int code, const JsonDocument& doc) {
    String body;
    serializeJson(doc, body);
    addCorsHeaders();
    server.send(code, "application/json", body);
}

void sendError(int code, const char* message) {
    JsonDocument doc;
    doc["error"] = message;
    sendJson(code, doc);
}

void handleOptions() {
    addCorsHeaders();
    server.send(204);
}

void handlePing() {
    JsonDocument doc;
    doc["controller"] = "online";
    doc["wifiConnected"] = WiFi.status() == WL_CONNECTED;
    doc["ip"] = WiFi.localIP().toString();
    sendJson(200, doc);
}

bool getNodeStatus(const Node& node, String& message, String& lightState) {
    HTTPClient http;
    String url = String("http://") + node.ip + "/ping";

    lightState = "unknown";

    if (!http.begin(url)) {
        message = "Could not start HTTP request";
        return false;
    }

    http.setConnectTimeout(1500);
    http.setTimeout(1500);

    int code = http.GET();

    if (code == 200) {
        message = http.getString();

        const char marker[] = "light state: ";
        int pos = message.indexOf(marker);

        if (pos >= 0) {
            lightState = message.substring(pos + sizeof(marker) - 1);
            lightState.trim();
        }
    } else {
        message = "Node did not respond with HTTP 200";
    }

    http.end();
    return code == 200;
}

void handleStatus() {
    const bool hasNodeFilter = server.hasArg("node");
    int requestedNode = 0;

    if (hasNodeFilter) {
        requestedNode = server.arg("node").toInt();

        if (findNode(requestedNode) == nullptr) {
            sendError(404, "Unknown node ID");
            return;
        }
    }

    JsonDocument doc;
    JsonArray results = doc["nodes"].to<JsonArray>();
    bool allOnline = true;

    for (const Node& node : nodes) {
        if (hasNodeFilter && node.nodeID != requestedNode) {
            continue;
        }

        String message;
        String lightState;
        bool online = getNodeStatus(node, message, lightState);

        JsonObject item = results.add<JsonObject>();
        item["node"] = node.nodeID;
        item["online"] = online;
        item["lightState"] = lightState;
        item["message"] = message;

        allOnline = allOnline && online;
    }

    doc["allOnline"] = allOnline;
    sendJson(200, doc);
}

bool sendNodeCommand(
    const Node& node,
    int lightID,
    const String& state,
    String& response
) {
    HTTPClient http;
    String url = String("http://") + node.ip + "/light";

    if (!http.begin(url)) {
        response = "Could not start HTTP request";
        return false;
    }

    http.setConnectTimeout(2000);
    http.setTimeout(2000);
    http.addHeader("Content-Type", "application/x-www-form-urlencoded");

    String body = String("light=") + lightID + "&state=" + state;
    int code = http.POST(body);

    if (code > 0) {
        response = http.getString();
    } else {
        response = "Node connection failed";
    }

    http.end();
    return code == 200;
}

void handleControl() {
    JsonDocument request;

    if (deserializeJson(request, server.arg("plain"))) {
        sendError(400, "Invalid JSON request body");
        return;
    }

    if (!request["node"].is<int>() ||
        !request["light"].is<int>() ||
        !request["state"].is<const char*>()) {
        sendError(400, "Required fields: node, light, state");
        return;
    }

    int nodeID = request["node"].as<int>();
    int lightID = request["light"].as<int>();
    String state = request["state"].as<String>();
    state.toLowerCase();

    if (nodeID <= 0 || lightID <= 0) {
        sendError(400, "Node and light IDs must be positive");
        return;
    }

    if (state != "on" && state != "off" && state != "auto") {
        sendError(400, "State must be on, off, or auto");
        return;
    }

    const Node* node = findNode(nodeID);

    if (node == nullptr) {
        sendError(404, "Unknown node ID");
        return;
    }

    Serial.printf("[%lu ms] CONTROL node=%d light=%d state=%s\n",
                  millis(), nodeID, lightID, state.c_str());

    String response;
    bool success = sendNodeCommand(*node, lightID, state, response);

    Serial.printf("[%lu ms] CONTROL result=%s\n",
                  millis(), success ? "OK" : "FAILED");

    JsonDocument doc;
    doc["success"] = success;
    doc["node"] = nodeID;
    doc["light"] = lightID;
    doc["requestedState"] = state;
    doc["message"] = response;

    sendJson(success ? 200 : 502, doc);
}

void setup() {
    Serial.begin(115200);

    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid, password);
    lastReconnectAttempt = millis();
    Serial.println("Connecting to Wi-Fi...");

    server.on("/ping", HTTP_GET, handlePing);
    server.on("/status", HTTP_GET, handleStatus);
    server.on("/control", HTTP_POST, handleControl);

    server.on("/ping", HTTP_OPTIONS, handleOptions);
    server.on("/status", HTTP_OPTIONS, handleOptions);
    server.on("/control", HTTP_OPTIONS, handleOptions);

    server.begin();
}

void loop() {
    static bool ipPrinted = false;

    if (WiFi.status() != WL_CONNECTED) {
        ipPrinted = false;

        if (millis() - lastReconnectAttempt >= reconnectInterval) {
            lastReconnectAttempt = millis();
            Serial.println("Wi-Fi disconnected. Reconnecting...");
            WiFi.reconnect();
        }

        delay(10);
        return;
    }

    if (!ipPrinted) {
        Serial.print("Controller IP: ");
        Serial.println(WiFi.localIP());
        ipPrinted = true;
    }

    server.handleClient();
}