#include "esp_camera.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <Firebase_ESP_Client.h>
#include <addons/TokenHelper.h>

const char* ssid = "Galaxy F415133";
const char* password = "12345678";

// Server URL 
const char* serverUrl = "http://192.168.141.215:5000/process";

// Motor Pins
#define ENA 2
#define IN1 3
#define IN2 4
#define IN3 5
#define IN4 6
#define ENB 7
#define BUZZER_PIN 10

// Camera Pins
#define CAMERA_MODEL_XIAO_ESP32S3
#include "camera_pins.h"

#define API_KEY "AIzaSyBxdX9XoXBootf5kXhHXMuha5qEtfeVp0U"
#define FIREBASE_PROJECT_ID "robotpc-4c16a"
#define USER_EMAIL "ajinkyabogle@gmail.com"
#define USER_PASSWORD "Pl@nt123"

FirebaseData fbdo;
FirebaseAuth auth;
FirebaseConfig config;

AsyncWebServer server(80);

// State variables
bool isAtRedZebra = false;
bool isAtGreenZebra = false;
unsigned long zebraStartTime = 0;
bool isMoving = false;
bool buzzerContinuous = false;
unsigned long buzzerStartTime = 0;
unsigned long buzzerDuration = 0;
String currentStatus = "Idle";

// Web Page (index.html)
const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE HTML>
<html>
<head>
  <title>ESP32 Vehicle Control</title>
  <style>
    body { display: flex; flex-direction: column; align-items: center; }
    .container { display: grid; grid-template-columns: 1fr 1fr; gap: 20px; }
    .controls { display: flex; flex-direction: column; gap: 10px; }
    button { padding: 15px; font-size: 18px; }
    #videoStream { width: 640px; height: 480px; border: 1px solid #ccc; }
    .status { margin-top: 20px; font-size: 18px; }
  </style>
</head>
<body>
  <h1>Autonomous Vehicle Control</h1>
  <div class="container">
    <img src="/capture" id="videoStream">
    <div class="controls">
      <button onclick="control('forward')">Forward</button>
      <button onclick="control('stop')">Stop</button>
      <button onclick="control('buzzer')">Test Buzzer</button>
    </div>
  </div>
  <div class="status">
    <p>Status: <span id="status">%STATUS%</span></p>
    <p>Buzzer: <span id="buzzer">Off</span></p>
  </div>

  <script>
    function control(cmd) {
      fetch('/control?cmd=' + cmd)
        .then(response => response.text())
        .then(data => console.log(data));
    }

    function updateStatus() {
      fetch('/status')
        .then(response => response.json())
        .then(data => {
          document.getElementById('status').textContent = data.status;
          document.getElementById('buzzer').textContent = data.buzzer;
        });
    }

    // Update status every second
    setInterval(updateStatus, 1000);

    // Update image every 2 seconds
    setInterval(() => {
      document.getElementById("videoStream").src = "/capture?" + new Date().getTime();
    }, 2000);
  </script>
</body>
</html>
)rawliteral";

void setup() {
  Serial.begin(115200);

  // Initialize motor and buzzer pins
  pinMode(ENA, OUTPUT);
  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT);
  pinMode(IN4, OUTPUT);
  pinMode(ENB, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  // Camera configuration
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.frame_size = FRAMESIZE_QVGA;
  config.pixel_format = PIXFORMAT_JPEG;
  config.grab_mode = CAMERA_GRAB_LATEST;
  config.fb_location = CAMERA_FB_IN_PSRAM;
  config.jpeg_quality = 12;
  config.fb_count = 1;

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed with error 0x%x", err);
    return;
  }

  // Connect to WiFi
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected!");
  Serial.print("Camera Stream URL: http://");
  Serial.println(WiFi.localIP());

  // Serve index.html at "/"
  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request){
    String html = index_html;
    html.replace("%STATUS%", currentStatus);
    request->send(200, "text/html", html);
  });

  // Control endpoint
  server.on("/control", HTTP_GET, [](AsyncWebServerRequest *request){
    if(request->hasParam("cmd")) {
      String command = request->getParam("cmd")->value();
      handleCommand(command);
      request->send(200, "text/plain", "Command received: " + command);
    }
  });

  // Status endpoint
  server.on("/status", HTTP_GET, [](AsyncWebServerRequest *request){
    String json = "{";
    json += "\"status\":\"" + currentStatus + "\",";
    json += "\"buzzer\":\"" + String(digitalRead(BUZZER_PIN) ? "On" : "Off") + "\"";
    json += "}";
    request->send(200, "application/json", json);
  });

  // Capture endpoint: send a snapshot image
  server.on("/capture", HTTP_GET, [](AsyncWebServerRequest *request){
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) {
      request->send(500, "text/plain", "Camera capture failed");
      return;
    }
    AsyncWebServerResponse *response = request->beginResponse("image/jpeg", fb->len,
      [fb](uint8_t *buffer, size_t maxLen, size_t index) -> size_t {
        if (index >= fb->len) {
          return 0;
        }
        size_t len = fb->len - index;
        if (len > maxLen) {
          len = maxLen;
        }
        memcpy(buffer, fb->buf + index, len);
        if(index + len >= fb->len) {
          esp_camera_fb_return(fb);
        }
        return len;
      });
    response->addHeader("Content-Disposition", "inline; filename=capture.jpg");
    request->send(response);
  });

  server.begin();
}

void handleCommand(String command) {
  if(command == "forward") {
    forward();
    currentStatus = "Moving Forward";
  } else if(command == "stop") {
    stopMotors();
    currentStatus = "Stopped";
  } else if(command == "buzzer") {
    triggerBuzzer(1000);
  }
}

void forward() {
  digitalWrite(IN1, HIGH);
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, HIGH);
  digitalWrite(IN4, LOW);
  analogWrite(ENA, 150);
  analogWrite(ENB, 150);
  isMoving = true;
}

void stopMotors() {
  digitalWrite(IN1, LOW);
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW);
  digitalWrite(IN4, LOW);
  analogWrite(ENA, 0);
  analogWrite(ENB, 0);
  isMoving = false;
}

void triggerBuzzer(unsigned long duration) {
  buzzerStartTime = millis();
  buzzerDuration = duration;
  digitalWrite(BUZZER_PIN, HIGH);
}

void updateBuzzer() {
  if (buzzerContinuous) {
    digitalWrite(BUZZER_PIN, HIGH);
    delay(7000);
    digitalWrite(BUZZER_PIN, LOW);
    return;
  }

  if (buzzerDuration > 0 && (millis() - buzzerStartTime >= buzzerDuration)) {
    digitalWrite(BUZZER_PIN, LOW);
    buzzerDuration = 0;
  }
}

void logViolation() {
  if (Firebase.ready()) {
        Serial.print("logging detected violation");
        
        std::vector<struct firebase_firestore_document_write_t> writes;
        struct firebase_firestore_document_write_t transform_write;
        transform_write.type = firebase_firestore_document_write_type_transform;
        transform_write.document_transform.transform_document_path = "modelv1";

        struct firebase_firestore_document_write_field_transforms_t field_transforms;

        field_transforms.fieldPath = "Violation logs";
        field_transforms.transform_type = firebase_firestore_transform_type_append_missing_elements;

        FirebaseJson content;
        
        String timestamp = String(millis()); 
        String violation = "Violation Detected, Timestamp: " + timestamp;
        
        content.set("values/[0]/stringValue", violation);

        field_transforms.transform_content = content.raw();

        transform_write.document_transform.field_transforms.push_back(field_transforms);

        writes.push_back(transform_write);

        if (Firebase.Firestore.commitDocument(&fbdo, FIREBASE_PROJECT_ID, "", writes, "")) {
            Serial.printf("Data appended successfully!\n%s\n\n", fbdo.payload().c_str());
        } else {
            Serial.println(fbdo.errorReason());
        }
    }
}

void loop() {
  // Capture image, send to server for AI processing, and handle returned commands
  camera_fb_t* fb = esp_camera_fb_get();
  if (fb) {
    HTTPClient http;
    http.begin(serverUrl);
    http.addHeader("Content-Type", "image/jpeg");
    int httpResponseCode = http.POST(fb->buf, fb->len);

    if (httpResponseCode > 0) {
      String response = http.getString();
      handleCommand(response);
    }

    http.end();
    esp_camera_fb_return(fb);
  }

  if (isAtRedZebra) {
    if (isMoving) {
      // Violation: moving during a red zebra → continuous buzzer.
      buzzerContinuous = true;
      currentStatus = "Violation! Moving during red zebra";
      logViolation();
    } else {
      // Stopped at a red zebra → buzzer on for 5 seconds (if not already triggered).
      if (buzzerDuration == 0 && !buzzerContinuous) {
        triggerBuzzer(5000);
      }
      buzzerContinuous = false; // ensure continuous mode is off.
    }
  }
  else if (isAtGreenZebra) {
    if (!isMoving) {
      // Stopped at a green zebra → buzzer on for 2 seconds (if not already triggered).
      if (buzzerDuration == 0 && !buzzerContinuous) {
        triggerBuzzer(2000);
      }
    }
  }
  else {
    buzzerContinuous = false;
  }

  updateBuzzer();

  delay(100);
}
