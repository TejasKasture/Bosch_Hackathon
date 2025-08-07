#include "esp_camera.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include "esp_camera.h"
#include <base64.h>

// Camera model definition
#define CAMERA_MODEL_XIAO_ESP32S3
#include "camera_pins.h"

// Motor Control Pins (L298N)
#define ENA 14
#define IN1 12
#define IN2 13
#define IN3 15
#define IN4 16
#define ENB 17

// Buzzer Pin
#define BUZZER_PIN D10
void startCameraServer();
void setupLedFlash(int pin = 4);
// Server Configuration
const char* ssid = "Galaxy F415133";
const char* password = "12345678";
const char* serverURL = "http://192.168.141.215:5000/commands";
const long captureInterval = 5000; // 5 seconds
unsigned long lastCapture = 0;
const char* uploadURL = "http://192.168.141.215:5000/upload";
// Global Variables
String currentCommand = "none";
unsigned long lastCommandCheck = 0;
const long commandInterval = 1000;
bool status = false;
void playTone();

void setup() {
  Serial.begin(115200);
  Serial.setDebugOutput(true);
  
  // Initialize Motor Control
  pinMode(ENA, OUTPUT);
  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT);
  pinMode(IN4, OUTPUT);
  pinMode(ENB, OUTPUT);
  stopCar();
  
  // Initialize Buzzer
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  // Camera initialization (original setup)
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
  
  // Proper PSRAM handling from official examples
  if(psramFound()){
    config.frame_size = FRAMESIZE_QVGA;
    config.jpeg_quality = 10;
    config.fb_count = 2;
    config.grab_mode = CAMERA_GRAB_LATEST;
    config.fb_location = CAMERA_FB_IN_PSRAM;
  } else {
    config.frame_size = FRAMESIZE_SVGA;
    config.jpeg_quality = 12;
    config.fb_count = 1;
    config.fb_location = CAMERA_FB_IN_DRAM;
  }

  // Camera init
  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed: 0x%x", err);
    ESP.restart();
  }

  // WiFi connection
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected");
  startCameraServer();
}

// Change the function declaration from void to bool
bool captureAndSendImage() { // <- Change here
  camera_fb_t *fb = NULL;
  fb = esp_camera_fb_get();
  if (!fb) {
    Serial.println("Camera capture failed");
    return false;
  }

  bool result = false;
  if(WiFi.status() == WL_CONNECTED) {
    HTTPClient http;
    http.begin(uploadURL);
    http.addHeader("Content-Type", "image/jpeg");
    
    int httpCode = http.POST(fb->buf, fb->len);
    if(httpCode == HTTP_CODE_OK) {
      Serial.println("Image uploaded successfully");
      result = true;
    } else {
      Serial.printf("HTTP error: %d\n", httpCode);
    }
    http.end();
  }
  
  esp_camera_fb_return(fb);
  return result; // This is now valid
}

void loop() {
  // Check for new commands every second
    captureAndSendImage();
    getServerCommands();
    executeCommand(currentCommand);
    delay(10);
}

void getServerCommands() {
  if (WiFi.status() != WL_CONNECTED) return;

  HTTPClient http;
  http.begin(serverURL);
  
  int httpCode = http.GET();
  if (httpCode == HTTP_CODE_OK) {
    currentCommand = http.getString();
    currentCommand.trim();
    Serial.println("Received command: " + currentCommand);
  }
  http.end();
}

void executeCommand(String cmd) {
  if (cmd == "forward") {
    moveForward();
    digitalWrite(BUZZER_PIN, LOW);
  } 
  else if (cmd == "stop") {
    stopCar();
    digitalWrite(BUZZER_PIN, LOW);
  }
  else if (cmd == "violation") {
     playTone(2000, 10000); 
     //logViolation();
  }
  else if (cmd == "redzebra") {
     playTone(2000, 5000); 
  }
  else if (cmd == "greenzebra") {
    playTone(2000, 2000); 
    moveForward();
    digitalWrite(BUZZER_PIN, LOW);
  }
  else if(cmd == "green"){
    moveForward();
  }
  else {
    
    digitalWrite(BUZZER_PIN, LOW);
  }
}

// Motor control functions
void moveForward() {
  status=true;
  digitalWrite(IN1, HIGH);
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, HIGH);
  digitalWrite(IN4, LOW);
  analogWrite(ENA, 200);
  analogWrite(ENB, 200);
}

void stopCar() {
  status=false;
  digitalWrite(IN1, LOW);
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW);
  digitalWrite(IN4, LOW);
  analogWrite(ENA, 0);
  analogWrite(ENB, 0);
}


void playTone(int freq, int duration) {
  Serial.print("Playing frequency: ");
  Serial.print(freq);
  Serial.println(" Hz");
  
  long startTime = millis();
  long endTime = startTime + duration;
  
  // Calculate period in microseconds
  int period = 1000000 / freq;
  int halfPeriod = period / 2;
  
  // Generate square wave at specified frequency
  long i;
  for(;;) {
    digitalWrite(BUZZER_PIN, HIGH);
    delayMicroseconds(500);
    digitalWrite(BUZZER_PIN, LOW);
    delayMicroseconds(500);
    if(millis()>endTime){
      break;
    }
  }
}
