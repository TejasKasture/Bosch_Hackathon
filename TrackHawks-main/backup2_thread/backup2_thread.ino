#include "esp_camera.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <Firebase_ESP_Client.h>
#include <addons/TokenHelper.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// WiFi & Server Settings
const char* ssid = "Galaxy F415133";
const char* password = "12345678";
const char* serverUrl = "http://192.168.141.215:5000/process";

// Motor & Buzzer Pins (adjust as needed)
#define ENA 0
#define IN1 1
#define IN2 2
#define IN3 4
#define IN4 6
#define ENB 7
#define BUZZER_PIN 10

// Camera Pins – adjust according to your board.
#define CAMERA_MODEL_XIAO_ESP32S3
#include "camera_pins.h"

// Firebase Credentials (if using Firebase for logging)
#define API_KEY "AIzaSyBxdX9XoXBootf5kXhHXMuha5qEtfeVp0U"
#define FIREBASE_PROJECT_ID "robotpc-4c16a"
#define USER_EMAIL "ajinkyabogle@gmail.com"
#define USER_PASSWORD "Pl@nt123"

// Firebase Objects
FirebaseData fbdo;
FirebaseAuth auth;
FirebaseConfig firebaseConfig;

// Shared status variables
volatile bool isMoving = false;
volatile bool buzzerContinuous = false;
volatile unsigned long buzzerStartTime = 0;
volatile unsigned long buzzerDuration = 0;
String currentStatus = "Idle";
String userCommand = ""; // Updated via web control endpoint

// Create an AsyncWebServer on port 80.
AsyncWebServer server(80);

//
// ----------------------  Tasks ----------------------------
//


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
// Task 1: Continuously capture and send images to the server.
void taskSendImages(void * parameter) {
  for (;;) {
    camera_fb_t* fb = esp_camera_fb_get();
    if (fb) {
      HTTPClient http;
      http.begin(serverUrl);
      http.addHeader("Content-Type", "image/jpeg");
      
      // Send the captured image to the server.
      int httpResponseCode = http.POST(fb->buf, fb->len);
      if (httpResponseCode > 0) {
        String response = http.getString();
        Serial.println("AI Server response: " + response);
        // Example: if the server returns "violation", trigger buzzer.
        if (response == "violation") {
          buzzerStartTime = millis();
          buzzerDuration = 5000;  // Trigger for 5 seconds.
          digitalWrite(BUZZER_PIN, HIGH);
          currentStatus = "Violation Detected";
          // Optionally log the violation (see logViolation() below).
          logViolation();
        }else if(response == "redzebra"){
          buzzerStartTime = millis();
          buzzerDuration = 5000;
          digitalWrite(BUZZER_PIN, HIGH);
        }else if(response == "greenzebra"){
          buzzerStartTime = millis();
          buzzerDuration = 2000;
          digitalWrite(BUZZER_PIN, HIGH);
        }else{
          digitalWrite(BUZZER_PIN, LOW);
        }
      } else {
        Serial.print("Error sending image, HTTP code: ");
        Serial.println(httpResponseCode);
      }
      http.end();
      esp_camera_fb_return(fb);
    }
    // Throttle image capture; adjust delay as needed.
    vTaskDelay(100 / portTICK_PERIOD_MS);
  }
}

// Task 2: Process web commands and control motors/buzzer
void taskControl(void * parameter) {
  for (;;) {
    // Process user command from the web endpoint.
    if (userCommand == "forward") {
      // Start moving forward.
      digitalWrite(IN1, HIGH);
      digitalWrite(IN2, LOW);
      digitalWrite(IN3, HIGH);
      digitalWrite(IN4, LOW);
      analogWrite(ENA, 150);
      analogWrite(ENB, 150);
      isMoving = true;
      currentStatus = "Moving Forward";
    }
    else if (userCommand == "stop") {
      // Stop the motors.
      digitalWrite(IN1, LOW);
      digitalWrite(IN2, LOW);
      digitalWrite(IN3, LOW);
      digitalWrite(IN4, LOW);
      analogWrite(ENA, 0);
      analogWrite(ENB, 0);
      isMoving = false;
      currentStatus = "Stopped";
    }
    // Clear user command so it's not repeatedly processed.
    userCommand = "";
    
    // Check and update buzzer status.
    if (buzzerContinuous) {
      digitalWrite(BUZZER_PIN, HIGH);
      if (millis() - buzzerStartTime >= 7000) {
        digitalWrite(BUZZER_PIN, LOW);
      }
    }
    else if (buzzerDuration > 0 && (millis() - buzzerStartTime >= buzzerDuration)) {
      digitalWrite(BUZZER_PIN, LOW);
      buzzerDuration = 0;
    }
    
    vTaskDelay(50 / portTICK_PERIOD_MS);
  }
}

//
// ----------------------- Web Server Setup --------------------
//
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
    setInterval(updateStatus, 1000);
    setInterval(() => {
      document.getElementById("videoStream").src = "/capture?" + new Date().getTime();
    }, 2000);
  </script>
</body>
</html>
)rawliteral";

// Set up the web server endpoints.
void setupWebServer() {
  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
    String html = index_html;
    html.replace("%STATUS%", currentStatus);
    request->send(200, "text/html", html);
  });
  server.on("/control", HTTP_GET, [](AsyncWebServerRequest *request) {
    if (request->hasParam("cmd")) {
      userCommand = request->getParam("cmd")->value();
      request->send(200, "text/plain", "Command received: " + userCommand);
    } else {
      request->send(400, "text/plain", "Missing cmd parameter");
    }
  });
  server.on("/status", HTTP_GET, [](AsyncWebServerRequest *request) {
    String json = "{";
    json += "\"status\":\"" + currentStatus + "\",";
    json += "\"buzzer\":\"" + String(digitalRead(BUZZER_PIN) ? "On" : "Off") + "\"";
    json += "}";
    request->send(200, "application/json", json);
  });
  server.on("/capture", HTTP_GET, [](AsyncWebServerRequest *request) {
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) {
      request->send(500, "text/plain", "Camera capture failed");
      return;
    }
    AsyncWebServerResponse *response = request->beginResponse("image/jpeg", fb->len,
      [fb](uint8_t *buffer, size_t maxLen, size_t index) -> size_t {
        if (index >= fb->len) { return 0; }
        size_t len = fb->len - index;
        if (len > maxLen) { len = maxLen; }
        memcpy(buffer, fb->buf + index, len);
        if (index + len >= fb->len) {
          esp_camera_fb_return(fb);
        }
        return len;
      });
    response->addHeader("Content-Disposition", "inline; filename=capture.jpg");
    request->send(response);
  });
  server.begin();
}

//
// ----------------- Motor and Buzzer Functions -----------------
//
void forward() {
  digitalWrite(IN1, HIGH);
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, HIGH);
  digitalWrite(IN4, LOW);
  analogWrite(ENA, 150);
  analogWrite(ENB, 150);
  isMoving = true;
  Serial.println("Motor: Moving Forward");
}

void stopMotors() {
  digitalWrite(IN1, LOW);
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW);
  digitalWrite(IN4, LOW);
  analogWrite(ENA, 0);
  analogWrite(ENB, 0);
  isMoving = false;
  Serial.println("Motor: Stopped");
}

void triggerBuzzer(unsigned long duration) {
  buzzerStartTime = millis();
  buzzerDuration = duration;
  digitalWrite(BUZZER_PIN, HIGH);
  Serial.print("Buzzer triggered for ");
  Serial.print(duration);
  Serial.println(" ms");
}

//
// -------------------- Setup --------------------
//
void setup() {
  Serial.begin(115200);

  // Initialize motor and buzzer pins.
  pinMode(ENA, OUTPUT);
  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT);
  pinMode(IN4, OUTPUT);
  pinMode(ENB, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  // Initialize the camera.
  camera_config_t camConfig;
  camConfig.ledc_channel = LEDC_CHANNEL_0;
  camConfig.ledc_timer = LEDC_TIMER_0;
  camConfig.pin_d0 = Y2_GPIO_NUM;
  camConfig.pin_d1 = Y3_GPIO_NUM;
  camConfig.pin_d2 = Y4_GPIO_NUM;
  camConfig.pin_d3 = Y5_GPIO_NUM;
  camConfig.pin_d4 = Y6_GPIO_NUM;
  camConfig.pin_d5 = Y7_GPIO_NUM;
  camConfig.pin_d6 = Y8_GPIO_NUM;
  camConfig.pin_d7 = Y9_GPIO_NUM;
  camConfig.pin_xclk = XCLK_GPIO_NUM;
  camConfig.pin_pclk = PCLK_GPIO_NUM;
  camConfig.pin_vsync = VSYNC_GPIO_NUM;
  camConfig.pin_href = HREF_GPIO_NUM;
  camConfig.pin_sccb_sda = SIOD_GPIO_NUM;
  camConfig.pin_sccb_scl = SIOC_GPIO_NUM;
  camConfig.pin_pwdn = PWDN_GPIO_NUM;
  camConfig.pin_reset = RESET_GPIO_NUM;
  camConfig.xclk_freq_hz = 20000000;
  camConfig.frame_size = FRAMESIZE_QVGA;
  camConfig.pixel_format = PIXFORMAT_JPEG;
  camConfig.grab_mode = CAMERA_GRAB_LATEST;
  camConfig.fb_location = CAMERA_FB_IN_PSRAM;
  camConfig.jpeg_quality = 12;
  camConfig.fb_count = 1;
  if (esp_camera_init(&camConfig) != ESP_OK) {
    Serial.printf("Camera init failed\n");
    return;
  }

  // Connect to WiFi.
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected!");
  Serial.print("Camera Stream URL: http://");
  Serial.println(WiFi.localIP());

  // Setup the web server.
  setupWebServer();

  // Firebase configuration (if using Firebase).
  firebaseConfig.api_key = API_KEY;
  auth.user.email = USER_EMAIL;
  auth.user.password = USER_PASSWORD;
  Firebase.begin(&firebaseConfig, &auth);
  Firebase.reconnectWiFi(true);

  // Create FreeRTOS tasks.
  xTaskCreate(taskSendImages, "SendImagesTask", 8192, NULL, 1, NULL);
  xTaskCreate(taskControl, "ControlTask", 4096, NULL, 1, NULL);
}

//
// ------------------ Main Loop ------------------
//
void loop() {
  // The main loop remains empty because tasks handle processing.
  vTaskDelay(1000 / portTICK_PERIOD_MS);
}
