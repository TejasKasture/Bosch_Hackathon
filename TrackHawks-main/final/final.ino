#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include "esp_camera.h"
#include <WiFi.h>
#include <HTTPClient.h>  // Added for HTTP client functionality

// WiFi credentials
const char* ssid = "Galaxy F415133";
const char* password = "12345678";

// Flask server details
const char* flaskServerUrl = "http://192.168.1.100:5000/upload";  // Change this to your Flask server IP and port

// Motor control pins for L298 driver
// Adjust these pins to match your XIAO ESP32 S3 connections to L298N
//#define CAMERA_MODEL_XIAO_ESP32S3 
#define PWDN_GPIO_NUM  -1
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM  10
#define SIOD_GPIO_NUM  40
#define SIOC_GPIO_NUM  39

#define Y9_GPIO_NUM    48
#define Y8_GPIO_NUM    11
#define Y7_GPIO_NUM    12
#define Y6_GPIO_NUM    14
#define Y5_GPIO_NUM    16
#define Y4_GPIO_NUM    18
#define Y3_GPIO_NUM    17
#define Y2_GPIO_NUM    15
#define VSYNC_GPIO_NUM 38
#define HREF_GPIO_NUM  47
#define PCLK_GPIO_NUM  13
#define MOTOR1_IN1 D0  // Change these pins according to your wiring
#define MOTOR1_IN2 D1
#define MOTOR2_IN1 D2
#define MOTOR2_IN2 D3
#define MOTOR1_PWM D6  // ENA
#define MOTOR2_PWM D7  // ENB

// PWM properties
const int PWM_RESOLUTION = 8;  // 8-bit resolution (0-255)
const int PWM_FREQUENCY = 5000; // 5KHz

// Default speed values
int speed1 = 200; // Default speed for motor 1 (0-255)
int speed2 = 200; // Default speed for motor 2 (0-255)
void startCameraServer();
// Motor state
bool isMoving = false;

// Create webserver on port 80
WebServer server(80);

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("Starting motor control system for XIAO ESP32 S3...");
  
  // Set pin modes
  pinMode(MOTOR1_IN1, OUTPUT);
  pinMode(MOTOR1_IN2, OUTPUT);
  pinMode(MOTOR2_IN1, OUTPUT);
  pinMode(MOTOR2_IN2, OUTPUT);
  pinMode(MOTOR1_PWM, OUTPUT);
  pinMode(MOTOR2_PWM, OUTPUT);
  
  Serial.begin(115200);
  Serial.setDebugOutput(true);
  Serial.println();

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
  config.frame_size = FRAMESIZE_UXGA;
  config.pixel_format = PIXFORMAT_JPEG;  // for streaming
  //config.pixel_format = PIXFORMAT_RGB565; // for face detection/recognition
  config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  config.fb_location = CAMERA_FB_IN_PSRAM;
  config.jpeg_quality = 12;
  config.fb_count = 1;

  if (config.pixel_format == PIXFORMAT_JPEG) {
    if (psramFound()) {
      config.jpeg_quality = 10;
      config.fb_count = 2;
      config.grab_mode = CAMERA_GRAB_LATEST;
    } else {
      // Limit the frame size when PSRAM is not available
      config.frame_size = FRAMESIZE_SVGA;
      config.fb_location = CAMERA_FB_IN_DRAM;
    }
  } else {
    // Best option for face detection/recognition
    config.frame_size = FRAMESIZE_240X240;
#if CONFIG_IDF_TARGET_ESP32S3
    config.fb_count = 2;
#endif
  }
  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed with error 0x%x", err);
    return;
  }
  sensor_t *s = esp_camera_sensor_get();
  // initial sensors are flipped vertically and colors are a bit saturated
  if (s->id.PID == OV3660_PID) {
    s->set_vflip(s, 1);        // flip it back
    s->set_brightness(s, 1);   // up the brightness just a bit
    s->set_saturation(s, -2);  // lower the saturation
  }
  // drop down frame size for higher initial frame rate
  if (config.pixel_format == PIXFORMAT_JPEG) {
    s->set_framesize(s, FRAMESIZE_QVGA);
  }
  // Set PWM resolution to 8-bit for each PWM pin
  analogWriteResolution(MOTOR1_PWM, PWM_RESOLUTION);
  analogWriteResolution(MOTOR2_PWM, PWM_RESOLUTION);
  
  // Set PWM frequency to 5000Hz for each PWM pin
  analogWriteFrequency(MOTOR1_PWM, PWM_FREQUENCY);
  analogWriteFrequency(MOTOR2_PWM, PWM_FREQUENCY);
  
  // Set initial motor state (stopped)
  stopMotors();
  
  // Connect to Wi-Fi
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(100);
  
  Serial.print("Connecting to WiFi: ");
  Serial.println(ssid);
  WiFi.begin(ssid, password);
  
  int attempt = 0;
  while (WiFi.status() != WL_CONNECTED && attempt < 30) {
    delay(500);
    Serial.print(".");
    attempt++;
  }
  Serial.println();
  
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("Connected to WiFi. IP Address: ");
    Serial.println(WiFi.localIP());
    
    // Set up mDNS responder
    if (MDNS.begin("motorcontrol")) {
      Serial.println("mDNS responder started: http://motorcontrol.local");
    }
    startCameraServer();
    // Define web server routes
    server.on("/", handleRoot);
    server.on("/forward", HTTP_GET, handleForward);
    server.on("/stop", HTTP_GET, handleStop);
    server.on("/setspeed", HTTP_GET, handleSetSpeed);
    server.on("/status", HTTP_GET, handleStatus);
    server.on("/capture", HTTP_GET, handleCaptureAndSend);  // New endpoint for capturing and sending images
    
    // Start web server
    server.begin();
    Serial.println("HTTP server started");
  } else {
    Serial.println("Failed to connect to WiFi. Check your credentials.");
  }
}

void loop() {
  // Handle web server requests
  server.handleClient();
  delay(10);
}

// Motor control functions
void stopMotors() {
  digitalWrite(MOTOR1_IN1, LOW);
  digitalWrite(MOTOR1_IN2, LOW);
  digitalWrite(MOTOR2_IN1, LOW);
  digitalWrite(MOTOR2_IN2, LOW);
  analogWrite(MOTOR1_PWM, 0);
  analogWrite(MOTOR2_PWM, 0);
  isMoving = false;
}

void forwardMotors() {
  // Motor 1
  digitalWrite(MOTOR1_IN1, HIGH);
  digitalWrite(MOTOR1_IN2, LOW);
  analogWrite(MOTOR1_PWM, speed1);
  
  // Motor 2
  digitalWrite(MOTOR2_IN1, HIGH);
  digitalWrite(MOTOR2_IN2, LOW);
  analogWrite(MOTOR2_PWM, speed2);
  
  isMoving = true;
}

// New function to capture and send image to Flask server
bool captureAndSendImage() {
  camera_fb_t *fb = NULL;
  bool success = false;
  
  // Capture a frame
  Serial.println("Capturing image...");
  fb = esp_camera_fb_get();
  if (!fb) {
    Serial.println("Camera capture failed");
    return false;
  }
  
  Serial.println("Sending image to Flask server...");
  
  // Use HTTPClient to send the image
  HTTPClient http;
  
  // Configure the POST request
  http.begin(flaskServerUrl);
  http.addHeader("Content-Type", "image/jpeg");
  
  // Send the image data as the request body
  int httpResponseCode = http.POST(fb->buf, fb->len);
  
  if (httpResponseCode > 0) {
    String response = http.getString();
    Serial.println("HTTP Response code: " + String(httpResponseCode));
    Serial.println("Response: " + response);
    success = true;
  } else {
    Serial.print("Error on sending POST: ");
    Serial.println(httpResponseCode);
    success = false;
  }
  
  // Free resources
  http.end();
  esp_camera_fb_return(fb);
  
  return success;
}

// Handler for capture and send endpoint
void handleCaptureAndSend() {
  bool result = captureAndSendImage();
  
  if (result) {
    server.send(200, "text/plain", "Image captured and sent successfully");
  } else {
    server.send(500, "text/plain", "Failed to capture or send image");
  }
}

// Web server handlers
void handleRoot() {
  String html = "<!DOCTYPE html>"
                "<html>"
                "<head>"
                "<meta name='viewport' content='width=device-width, initial-scale=1.0'>"
                "<title>XIAO ESP32 Motor Control</title>"
                "<style>"
                "body { font-family: Arial, sans-serif; text-align: center; margin: 0; padding: 20px; }"
                "h1 { color: #0066cc; }"
                ".control-panel { max-width: 500px; margin: 0 auto; padding: 20px; border: 1px solid #ddd; border-radius: 10px; }"
                "button { background-color: #4CAF50; border: none; color: white; padding: 15px 32px; "
                "text-align: center; text-decoration: none; display: inline-block; font-size: 16px; "
                "margin: 10px 5px; cursor: pointer; border-radius: 5px; width: 150px; }"
                "button#stopBtn { background-color: #f44336; }"
                "button#captureBtn { background-color: #2196F3; }"  // Added style for capture button
                ".slider-container { margin: 20px 0; }"
                "input[type=range] { width: 80%; }"
                ".status { padding: 10px; margin-top: 20px; border-radius: 5px; background-color: #f1f1f1; }"
                ".message { padding: 10px; margin-top: 10px; border-radius: 5px; display: none; }"
                ".success { background-color: #dff0d8; color: #3c763d; }"
                ".error { background-color: #f2dede; color: #a94442; }"
                "</style>"
                "<script>"
                "function updateStatus() {"
                "  fetch('/status')"
                "    .then(response => response.json())"
                "    .then(data => {"
                "      document.getElementById('statusText').innerHTML = "
                "      'Status: ' + (data.isMoving ? 'Moving' : 'Stopped') + '<br>' +"
                "      'Motor 1 Speed: ' + data.speed1 + '<br>' +"
                "      'Motor 2 Speed: ' + data.speed2;"
                "      document.getElementById('slider1').value = data.speed1;"
                "      document.getElementById('slider2').value = data.speed2;"
                "      document.getElementById('speed1Value').innerText = data.speed1;"
                "      document.getElementById('speed2Value').innerText = data.speed2;"
                "    })"
                "    .catch(error => {"
                "      console.log('Error fetching status:', error);"
                "      document.getElementById('statusText').innerHTML = 'Error: Cannot connect to server';"
                "    });"
                "}"
                "function updateSpeed(motor, value) {"
                "  document.getElementById('speed'+motor+'Value').innerText = value;"
                "  fetch('/setspeed?motor=' + motor + '&speed=' + value)"
                "    .catch(error => console.log('Error setting speed:', error));"
                "}"
                "function captureAndSend() {"
                "  document.getElementById('captureBtn').disabled = true;"
                "  document.getElementById('captureBtn').innerText = 'Sending...';"
                "  document.getElementById('message').style.display = 'none';"
                "  fetch('/capture')"
                "    .then(response => response.text())"
                "    .then(data => {"
                "      document.getElementById('message').innerText = data;"
                "      document.getElementById('message').style.display = 'block';"
                "      document.getElementById('message').className = 'message success';"
                "    })"
                "    .catch(error => {"
                "      console.log('Error capturing image:', error);"
                "      document.getElementById('message').innerText = 'Error: Failed to send image';"
                "      document.getElementById('message').style.display = 'block';"
                "      document.getElementById('message').className = 'message error';"
                "    })"
                "    .finally(() => {"
                "      document.getElementById('captureBtn').disabled = false;"
                "      document.getElementById('captureBtn').innerText = 'Capture & Send';"
                "    });"
                "}"
                "setInterval(updateStatus, 1000);"
                "</script>"
                "</head>"
                "<body onload='updateStatus()'>"
                "<div class='control-panel'>"
                "<h1>Microbit TT DC Motor Control</h1>"
                "<div>"
                "<button onclick='fetch(\"/forward\").catch(error => alert(\"Connection error\"))'>FORWARD</button>"
                "<button id='stopBtn' onclick='fetch(\"/stop\").catch(error => alert(\"Connection error\"))'>STOP</button>"
                "</div>"
                "<div>"
                "<button id='captureBtn' onclick='captureAndSend()'>Capture & Send</button>"  // New button
                "</div>"
                "<div id='message' class='message'></div>"  // Message container for capture results
                "<div class='slider-container'>"
                "<h3>Motor 1 Speed: <span id='speed1Value'>200</span></h3>"
                "<input type='range' id='slider1' min='0' max='255' value='200' onchange='updateSpeed(1, this.value)'>"
                "</div>"
                "<div class='slider-container'>"
                "<h3>Motor 2 Speed: <span id='speed2Value'>200</span></h3>"
                "<input type='range' id='slider2' min='0' max='255' value='200' onchange='updateSpeed(2, this.value)'>"
                "</div>"
                "<div class='status'>"
                "<p id='statusText'>Status: Loading...</p>"
                "</div>"
                "</div>"
                "</body>"
                "</html>";
  server.send(200, "text/html", html);
}

void handleForward() {
  forwardMotors();
  server.send(200, "text/plain", "Moving forward");
}

void handleStop() {
  stopMotors();
  server.send(200, "text/plain", "Motors stopped");
}

void handleSetSpeed() {
  if (server.hasArg("motor") && server.hasArg("speed")) {
    int motor = server.arg("motor").toInt();
    int newSpeed = server.arg("speed").toInt();
    
    // Constrain speed to valid range
    newSpeed = constrain(newSpeed, 0, 255);
    
    if (motor == 1) {
      speed1 = newSpeed;
      if (isMoving) {
        analogWrite(MOTOR1_PWM, speed1);
      }
    } else if (motor == 2) {
      speed2 = newSpeed;
      if (isMoving) {
        analogWrite(MOTOR2_PWM, speed2);
      }
    }
    
    String response = "Motor " + String(motor) + " speed set to " + String(newSpeed);
    server.send(200, "text/plain", response);
  } else {
    server.send(400, "text/plain", "Bad request. Use: /setspeed?motor=[1|2]&speed=[0-255]");
  }
}

void handleStatus() {
  String json = "{";
  json += "\"isMoving\":" + String(isMoving ? "true" : "false") + ",";
  json += "\"speed1\":" + String(speed1) + ",";
  json += "\"speed2\":" + String(speed2);
  json += "}";
  server.send(200, "application/json", json);
}