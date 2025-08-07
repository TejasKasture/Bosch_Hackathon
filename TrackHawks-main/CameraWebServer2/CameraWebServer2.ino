#include "esp_camera.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <Firebase_ESP_Client.h>
#include <addons/TokenHelper.h>

// WiFi credentials
const char* ssid = "Galaxy F415133";
const char* password = "12345678";
const char* serverUrl = "http://192.168.141.215:5000/process";

// Motor and buzzer pin definitions
// Choose pins that don't conflict with camera pins
#define ENA 12  // Changed from 0
#define IN1 13  // Changed from 1
#define IN2 14  // Changed from 2
#define IN3 15  // Changed from 4
#define IN4 16  // Changed from 6
#define ENB 17  // Changed from 7
#define BUZZER_PIN 21  // Changed from 10

// Choose only ONE camera model
// #define CAMERA_MODEL_ESP_EYE
#define CAMERA_MODEL_XIAO_ESP32S3 // Has PSRAM
#include "camera_pins.h"

// Firebase configuration
#define API_KEY "AIzaSyBxdX9XoXBootf5kXhHXMuha5qEtfeVp0U"
#define FIREBASE_PROJECT_ID "robotpc-4c16a"
#define USER_EMAIL "ajinkyabogle@gmail.com"
#define USER_PASSWORD "Pl@nt123"

FirebaseData fbdo;
FirebaseAuth auth;
FirebaseConfig firebaseConfig;

// Global variables
volatile bool isMoving = false;
volatile bool buzzerContinuous = false;
volatile unsigned long buzzerStartTime = 0;
volatile unsigned long buzzerDuration = 0;
String currentStatus = "Idle";
String userCommand = ""; // Updated via web control endpoint

// Timing variables
unsigned long lastImageCaptureTime = 0;
unsigned long lastControlProcessTime = 0;
const unsigned long IMAGE_CAPTURE_INTERVAL = 100; // 100ms
const unsigned long CONTROL_PROCESS_INTERVAL = 50; // 50ms

AsyncWebServer server(80);

// Function to log violations to Firebase
void logViolation() {
  if (Firebase.ready()) {
    Serial.print("Logging detected violation");
    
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

// Function to send images to AI server
void sendImages() {
  camera_fb_t* fb = esp_camera_fb_get();
  if (fb) {
    HTTPClient http;
    http.begin(serverUrl);
    http.addHeader("Content-Type", "image/jpeg");
    
    // Send the captured image to the server
    int httpResponseCode = http.POST(fb->buf, fb->len);
    if (httpResponseCode > 0) {
      String response = http.getString();
      Serial.println("AI Server response: " + response);
      
      // Process different responses
      if (response == "violation") {
        buzzerStartTime = millis();
        buzzerDuration = 5000;  // Trigger for 5 seconds
        digitalWrite(BUZZER_PIN, HIGH);
        currentStatus = "Violation Detected";
        logViolation();
      } else if (response == "redzebra") {
        buzzerStartTime = millis();
        buzzerDuration = 5000;
        digitalWrite(BUZZER_PIN, HIGH);
        currentStatus = "Red Zebra Detected";
      } else if (response == "greenzebra") {
        buzzerStartTime = millis();
        buzzerDuration = 2000;
        digitalWrite(BUZZER_PIN, HIGH);
        currentStatus = "Green Zebra Detected";
      } else {
        // No action needed, ensure buzzer is off if not triggered
        if (buzzerDuration == 0) {
          digitalWrite(BUZZER_PIN, LOW);
        }
        currentStatus = "Monitoring";
      }
    } else {
      Serial.print("Error sending image, HTTP code: ");
      Serial.println(httpResponseCode);
    }
    http.end();
    esp_camera_fb_return(fb); // Release the frame buffer
  } else {
    Serial.println("Camera capture failed");
  }
}

// Process user commands and control buzzer
void processControl() {
  // Process user command from the web endpoint
  if (userCommand == "forward") {
    // Start moving forward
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
    // Stop the motors
    digitalWrite(IN1, LOW);
    digitalWrite(IN2, LOW);
    digitalWrite(IN3, LOW);
    digitalWrite(IN4, LOW);
    analogWrite(ENA, 0);
    analogWrite(ENB, 0);
    isMoving = false;
    currentStatus = "Stopped";
  }
  // Clear user command so it's not repeatedly processed
  userCommand = "";
  
  // Check and update buzzer status
  if (buzzerContinuous) {
    digitalWrite(BUZZER_PIN, HIGH);
    if (millis() - buzzerStartTime >= 7000) {
      digitalWrite(BUZZER_PIN, LOW);
      buzzerContinuous = false;
    }
  }
  else if (buzzerDuration > 0 && (millis() - buzzerStartTime >= buzzerDuration)) {
    digitalWrite(BUZZER_PIN, LOW);
    buzzerDuration = 0;
  }
}

// HTML for the web control interface
const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE HTML>
<html>
<head>
  <title>ESP32 Vehicle Control</title>
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <style>
    body { display: flex; flex-direction: column; align-items: center; font-family: Arial, sans-serif; }
    .container { display: grid; grid-template-columns: 1fr; gap: 20px; max-width: 800px; width: 100%; }
    @media (min-width: 768px) {
      .container { grid-template-columns: 1fr 1fr; }
    }
    .controls { display: flex; flex-direction: column; gap: 10px; }
    button { padding: 15px; font-size: 18px; background-color: #4CAF50; color: white; border: none; border-radius: 5px; cursor: pointer; }
    button:hover { background-color: #45a049; }
    button:active { background-color: #3e8e41; }
    #videoStream { width: 100%; max-width: 640px; height: auto; border: 1px solid #ccc; }
    .status { margin-top: 20px; font-size: 18px; padding: 10px; background-color: #f2f2f2; border-radius: 5px; width: 100%; max-width: 800px; }
    h1 { color: #333; }
  </style>
</head>
<body>
  <h1>Autonomous Vehicle Control</h1>
  <div class="container">
    <div>
      <img src="/capture" id="videoStream" alt="Camera Stream">
    </div>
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
        .then(data => console.log(data))
        .catch(error => console.error('Error:', error));
    }
    
    function updateStatus() {
      fetch('/status')
        .then(response => response.json())
        .then(data => {
          document.getElementById('status').textContent = data.status;
          document.getElementById('buzzer').textContent = data.buzzer;
        })
        .catch(error => console.error('Error:', error));
    }
    
    // Update status every second
    setInterval(updateStatus, 1000);
    
    // Refresh video stream every 2 seconds
    setInterval(() => {
      const img = document.getElementById("videoStream");
      img.src = "/capture?" + new Date().getTime();
    }, 2000);
  </script>
</body>
</html>
)rawliteral";

// Set up the web server endpoints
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
    
    AsyncWebServerResponse *response = request->beginResponse_P(200, "image/jpeg", fb->buf, fb->len);
    response->addHeader("Content-Disposition", "inline; filename=capture.jpg");
    request->send(response);
    
    esp_camera_fb_return(fb);
  });
  
  server.begin();
  Serial.println("Web server started");
}

// Motor control functions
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

void setup() {
  Serial.begin(115200);
  Serial.setDebugOutput(true);
  Serial.println();

  // Initialize GPIO pins
  pinMode(ENA, OUTPUT);
  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT);
  pinMode(IN4, OUTPUT);
  pinMode(ENB, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  // Make sure motors are stopped at startup
  digitalWrite(IN1, LOW);
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW);
  digitalWrite(IN4, LOW);
  analogWrite(ENA, 0);
  analogWrite(ENB, 0);
  digitalWrite(BUZZER_PIN, LOW);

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
  config.pixel_format = PIXFORMAT_JPEG;
  config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  config.jpeg_quality = 12;
  config.fb_count = 1;

  // Check for PSRAM
  if (psramFound()) {
    Serial.println("PSRAM found");
    config.frame_size = FRAMESIZE_SVGA; // Reduced from UXGA
    config.jpeg_quality = 10;
    config.fb_count = 2;
    config.grab_mode = CAMERA_GRAB_LATEST;
    config.fb_location = CAMERA_FB_IN_PSRAM;
  } else {
    Serial.println("PSRAM not found, reducing settings");
    config.frame_size = FRAMESIZE_VGA;
    config.fb_location = CAMERA_FB_IN_DRAM;
    config.jpeg_quality = 12;
    config.fb_count = 1;
  }

  // Initialize camera
  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed with error 0x%x", err);
    // Wait and try again
    delay(1000);
    err = esp_camera_init(&config);
    if (err != ESP_OK) {
      Serial.println("Camera init failed again, restarting");
      delay(1000);
      ESP.restart();
      return;
    }
  }

  // Optimize camera sensor settings
  sensor_t *s = esp_camera_sensor_get();
  if (s) {
    // Adjust based on sensor type
    if (s->id.PID == OV3660_PID) {
      s->set_vflip(s, 1);
      s->set_brightness(s, 1);
      s->set_saturation(s, -2);
    }
    // Reduce frame size for better performance
    s->set_framesize(s, FRAMESIZE_QVGA);
    s->set_quality(s, 10);
    s->set_contrast(s, 1);
    s->set_brightness(s, 1);
  }

  // Connect to WiFi
  WiFi.begin(ssid, password);
  WiFi.setSleep(false);

  Serial.print("WiFi connecting");
  int wifiAttempts = 0;
  while (WiFi.status() != WL_CONNECTED && wifiAttempts < 20) {
    delay(500);
    Serial.print(".");
    wifiAttempts++;
  }
  
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("");
    Serial.print("Connected to WiFi. IP address: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("");
    Serial.println("Failed to connect to WiFi. Restarting...");
    delay(1000);
    ESP.restart();
    return;
  }

  // Setup web server
  setupWebServer();

  // Initialize Firebase
  firebaseConfig.api_key = API_KEY;
  auth.user.email = USER_EMAIL;
  auth.user.password = USER_PASSWORD;
  Firebase.begin(&firebaseConfig, &auth);
  Firebase.reconnectWiFi(true);

  // Initialize timing variables
  lastImageCaptureTime = millis();
  lastControlProcessTime = millis();
  
  Serial.println("Setup complete");
}

void loop() {
  unsigned long currentMillis = millis();
  
  // Check WiFi status
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi disconnected. Attempting to reconnect...");
    WiFi.reconnect();
    delay(1000);
  }
  
  // Image capture and AI processing
  if (currentMillis - lastImageCaptureTime >= IMAGE_CAPTURE_INTERVAL) {
    lastImageCaptureTime = currentMillis;
    sendImages();
  }
  
  // Control processing
  if (currentMillis - lastControlProcessTime >= CONTROL_PROCESS_INTERVAL) {
    lastControlProcessTime = currentMillis;
    processControl();
  }
  
  // Give other processes some time to work
  delay(10);
}