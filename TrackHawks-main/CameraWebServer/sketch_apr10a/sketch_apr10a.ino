#include "esp_camera.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>

// Configuration Constants =====================================================
namespace Config {
    // Network
    const char* SSID = "Galaxy F415133";
    const char* PASSWORD = "12345678";
    const char* AI_SERVER_URL = "http://192.168.141.215:5000/process";

    // Hardware Pins
    struct Pins {
        static constexpr uint8_t ENA = 2;
        static constexpr uint8_t IN1 = 3;
        static constexpr uint8_t IN2 = 4;
        static constexpr uint8_t IN3 = 5;
        static constexpr uint8_t IN4 = 6;
        static constexpr uint8_t ENB = 7;
        static constexpr uint8_t BUZZER = 10;
    };

    // Camera
    #define CAMERA_MODEL_XIAO_ESP32S3
    #include "camera_pins.h"
    constexpr framesize_t FRAME_SIZE = FRAMESIZE_QVGA;
    constexpr uint8_t JPEG_QUALITY = 12;
}

struct SystemState {
    bool isAtRedZebra = false;
    bool isAtGreenZebra = false;
    bool isMoving = false;
    bool buzzerContinuous = false;
    String status = "Initializing";
    
    struct Timings {
        unsigned long zebraStart = 0;
        unsigned long buzzerStart = 0;
        unsigned long buzzerDuration = 0;
    } timing;
};

// Hardware Controllers ========================================================
class MotorController {
public:
    MotorController() {
        pinMode(Config::Pins::ENA, OUTPUT);
        pinMode(Config::Pins::IN1, OUTPUT);
        pinMode(Config::Pins::IN2, OUTPUT);
        pinMode(Config::Pins::IN3, OUTPUT);
        pinMode(Config::Pins::IN4, OUTPUT);
        pinMode(Config::Pins::ENB, OUTPUT);
        stop();
    }

    void forward() {
        digitalWrite(Config::Pins::IN1, HIGH);
        digitalWrite(Config::Pins::IN2, LOW);
        digitalWrite(Config::Pins::IN3, HIGH);
        digitalWrite(Config::Pins::IN4, LOW);
        analogWrite(Config::Pins::ENA, 150);
        analogWrite(Config::Pins::ENB, 150);
    }

    void stop() {
        digitalWrite(Config::Pins::IN1, LOW);
        digitalWrite(Config::Pins::IN2, LOW);
        digitalWrite(Config::Pins::IN3, LOW);
        digitalWrite(Config::Pins::IN4, LOW);
        analogWrite(Config::Pins::ENA, 0);
        analogWrite(Config::Pins::ENB, 0);
    }

    ~MotorController() { stop(); }
};

class BuzzerController {
public:
    BuzzerController() { pinMode(Config::Pins::BUZZER, OUTPUT); }

    void trigger(unsigned long duration) {
        start_time = millis();
        this->duration = duration;
        digitalWrite(Config::Pins::BUZZER, HIGH);
    }

    void update() {
        if (duration > 0 && (millis() - start_time >= duration)) {
            digitalWrite(Config::Pins::BUZZER, LOW);
            duration = 0;
        }
    }

    void continuous(bool state) {
        digitalWrite(Config::Pins::BUZZER, state ? HIGH : LOW);
        if (!state) duration = 0;
    }

private:
    unsigned long start_time = 0;
    unsigned long duration = 0;
};

// Web Server & AI Integration ================================================
class WebInterface {
public:
    WebInterface(SystemState& state) : state(state), server(80) {
        setupCamera();
        setupRoutes();
    }

    void begin() {
        connectWiFi();
        server.begin();
    }

    void handleClient() {
        // Async server handles clients automatically
    }

private:
    void connectWiFi() {
        WiFi.begin(Config::SSID, Config::PASSWORD);
        while (WiFi.status() != WL_CONNECTED) delay(500);
        Serial.println("\nWiFi connected!");
        Serial.print("IP Address: ");
        Serial.println(WiFi.localIP());
    }

    void setupCamera() {
        camera_config_t config = createCameraConfig();
        esp_err_t err = esp_camera_init(&config);
        if (err != ESP_OK) {
            Serial.printf("Camera init failed: 0x%x", err);
            state.status = "Camera Error";
        }
    }

    camera_config_t createCameraConfig() {
        camera_config_t config = {};
        // ... (your existing camera config)
        config.frame_size = Config::FRAME_SIZE;
        config.jpeg_quality = Config::JPEG_QUALITY;
        return config;
    }

    void setupRoutes() {
        server.on("/", HTTP_GET, [this](AsyncWebServerRequest* request) {
            serveIndexPage(request);
        });

        server.on("/control", HTTP_GET, [this](AsyncWebServerRequest* request) {
            handleControlCommand(request);
        });

        // ... other routes
    }

    void serveIndexPage(AsyncWebServerRequest* request) {
        String html = FPSTR(index_html);
        html.replace("%STATUS%", state.status);
        request->send(200, "text/html", html);
    }

    void handleControlCommand(AsyncWebServerRequest* request) {
        if (request->hasParam("cmd")) {
            String command = request->getParam("cmd")->value();
            // Handle commands
            request->send(200, "text/plain", "Command: " + command);
        }
    }

    SystemState& state;
    AsyncWebServer server;
    const char index_html[/* your HTML */]; // Keep your existing HTML
};

// Main Application Logic ======================================================
class VehicleSystem {
public:
    VehicleSystem() : motors(), buzzer(), web(state) {}

    void begin() {
        web.begin();
        state.status = "Operational";
    }

    void update() {
        handleCameraProcessing();
        handleBuzzerLogic();
        web.handleClient();
    }

private:
    void handleCameraProcessing() {
        camera_fb_t* fb = esp_camera_fb_get();
        if (fb) {
            processWithAI(fb);
            esp_camera_fb_return(fb);
        }
    }

    void processWithAI(camera_fb_t* fb) {
        HTTPClient http;
        http.begin(Config::AI_SERVER_URL);
        http.addHeader("Content-Type", "image/jpeg");
        
        if (http.POST(fb->buf, fb->len) > 0) {
            handleAIResponse(http.getString());
        }
        
        http.end();
    }

    void handleAIResponse(const String& response) {
        // Implement your AI response handling
    }

    void handleBuzzerLogic() {
        if (state.buzzerContinuous) {
            buzzer.continuous(true);
            return;
        }

        // Your existing buzzer logic
        buzzer.update();
    }

    SystemState state;
    MotorController motors;
    BuzzerController buzzer;
    WebInterface web;
};

// Global Instance & Arduino Hooks =============================================
VehicleSystem vehicleSystem;

void setup() {
    Serial.begin(115200);
    vehicleSystem.begin();
}

void loop() {
    vehicleSystem.update();
    delay(10);
}