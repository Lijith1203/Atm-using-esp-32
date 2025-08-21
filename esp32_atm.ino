/*
 * ESP-32 ATM System
 * Web Interface Server
 * 
 * This sketch serves the ATM web interface and handles API endpoints
 * for mobile number login, OTP verification, and transactions.
 */

#include <WiFi.h>
#include <WebServer.h>
#include <SPIFFS.h>
#include <ArduinoJson.h>
#include <SoftwareSerial.h>

// WiFi Configuration
const char* ssid = "YOUR_WIFI_SSID";
const char* password = "YOUR_WIFI_PASSWORD";

// GSM Module Configuration (for SMS)
#define GSM_RX 2
#define GSM_TX 3
SoftwareSerial gsm(GSM_RX, GSM_TX);

// Web Server
WebServer server(80);

// User Session Management
struct UserSession {
  String mobile;
  String token;
  unsigned long expiry;
  float balance;
};

#define MAX_SESSIONS 10
UserSession sessions[MAX_SESSIONS];
int sessionCount = 0;

// OTP Storage
struct OTPData {
  String mobile;
  String otp;
  unsigned long expiry;
};

#define MAX_OTPS 20
OTPData otps[MAX_OTPS];
int otpCount = 0;

// Demo account data (replace with your database)
float demoBalance = 25000.0;

void setup() {
  Serial.begin(115200);
  gsm.begin(9600);
  
  // Initialize SPIFFS for file storage
  if (!SPIFFS.begin(true)) {
    Serial.println("SPIFFS initialization failed");
    return;
  }
  
  // Connect to WiFi
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  
  Serial.println();
  Serial.println("WiFi connected!");
  Serial.print("IP address: ");
  Serial.println(WiFi.localIP());
  
  // Initialize GSM module
  initializeGSM();
  
  // Setup API endpoints
  setupAPIEndpoints();
  
  // Start web server
  server.begin();
  Serial.println("HTTP server started");
}

void loop() {
  server.handleClient();
  
  // Clean up expired sessions and OTPs
  cleanupExpiredData();
  
  delay(100);
}

void setupAPIEndpoints() {
  // Serve the main web interface
  server.on("/", HTTP_GET, handleRoot);
  
  // API endpoints
  server.on("/api/login", HTTP_POST, handleLogin);
  server.on("/api/verify-otp", HTTP_POST, handleVerifyOTP);
  server.on("/api/balance", HTTP_GET, handleGetBalance);
  server.on("/api/withdraw", HTTP_POST, handleWithdraw);
  server.on("/api/deposit", HTTP_POST, handleDeposit);
  server.on("/api/transactions", HTTP_GET, handleGetTransactions);
  
  // Handle CORS preflight requests
  server.on("/api/login", HTTP_OPTIONS, handleCORS);
  server.on("/api/verify-otp", HTTP_OPTIONS, handleCORS);
  server.on("/api/balance", HTTP_OPTIONS, handleCORS);
  server.on("/api/withdraw", HTTP_OPTIONS, handleCORS);
  server.on("/api/deposit", HTTP_OPTIONS, handleCORS);
  server.on("/api/transactions", HTTP_OPTIONS, handleCORS);
}

void handleCORS() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type, Authorization");
  server.send(200);
}

void handleRoot() {
  // Serve the HTML file from SPIFFS
  File file = SPIFFS.open("/index.html", "r");
  if (!file) {
    server.send(404, "text/plain", "File not found");
    return;
  }
  
  server.streamFile(file, "text/html");
  file.close();
}

void handleLogin() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  
  String mobile = server.arg("mobile");
  
  if (mobile.length() != 10) {
    server.send(400, "application/json", "{\"status\":\"error\",\"message\":\"Invalid mobile number\"}");
    return;
  }
  
  // Generate OTP
  String otp = generateOTP();
  
  // Send OTP via SMS
  if (sendSMS(mobile, "Your ATM OTP is: " + otp)) {
    // Store OTP with expiration (5 minutes)
    storeOTP(mobile, otp);
    
    server.send(200, "application/json", "{\"status\":\"success\",\"message\":\"OTP sent successfully\"}");
    Serial.println("OTP sent to: " + mobile + " - OTP: " + otp);
  } else {
    server.send(500, "application/json", "{\"status\":\"error\",\"message\":\"Failed to send OTP\"}");
  }
}

void handleVerifyOTP() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  
  String mobile = server.arg("mobile");
  String otp = server.arg("otp");
  
  if (verifyOTP(mobile, otp)) {
    // Generate session token
    String token = generateSessionToken();
    
    // Create user session
    createSession(mobile, token);
    
    // Remove used OTP
    removeOTP(mobile);
    
    server.send(200, "application/json", "{\"status\":\"success\",\"token\":\"" + token + "\"}");
    Serial.println("User logged in: " + mobile);
  } else {
    server.send(401, "application/json", "{\"status\":\"error\",\"message\":\"Invalid OTP\"}");
  }
}

void handleGetBalance() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  
  String token = server.header("Authorization");
  
  if (!verifySession(token)) {
    server.send(401, "application/json", "{\"status\":\"error\",\"message\":\"Unauthorized\"}");
    return;
  }
  
  UserSession* session = getSession(token);
  if (session) {
    server.send(200, "application/json", "{\"balance\":" + String(session->balance) + "}");
  } else {
    server.send(500, "application/json", "{\"status\":\"error\",\"message\":\"Session not found\"}");
  }
}

void handleWithdraw() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  
  String token = server.header("Authorization");
  
  if (!verifySession(token)) {
    server.send(401, "application/json", "{\"status\":\"error\",\"message\":\"Unauthorized\"}");
    return;
  }
  
  UserSession* session = getSession(token);
  if (!session) {
    server.send(500, "application/json", "{\"status\":\"error\",\"message\":\"Session not found\"}");
    return;
  }
  
  float amount = server.arg("amount").toFloat();
  
  if (amount <= 0) {
    server.send(400, "application/json", "{\"status\":\"error\",\"message\":\"Invalid amount\"}");
    return;
  }
  
  if (amount > session->balance) {
    server.send(400, "application/json", "{\"status\":\"error\",\"message\":\"Insufficient balance\"}");
    return;
  }
  
  // Process withdrawal
  session->balance -= amount;
  
  // Save transaction
  saveTransaction(session->mobile, "withdraw", amount);
  
  // Here you would control your ATM hardware (dispenser, etc.)
  Serial.println("Withdrawal: " + String(amount) + " from " + session->mobile);
  
  server.send(200, "application/json", "{\"status\":\"success\",\"balance\":" + String(session->balance) + "}");
}

void handleDeposit() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  
  String token = server.header("Authorization");
  
  if (!verifySession(token)) {
    server.send(401, "application/json", "{\"status\":\"error\",\"message\":\"Unauthorized\"}");
    return;
  }
  
  UserSession* session = getSession(token);
  if (!session) {
    server.send(500, "application/json", "{\"status\":\"error\",\"message\":\"Session not found\"}");
    return;
  }
  
  float amount = server.arg("amount").toFloat();
  
  if (amount <= 0) {
    server.send(400, "application/json", "{\"status\":\"error\",\"message\":\"Invalid amount\"}");
    return;
  }
  
  // Process deposit
  session->balance += amount;
  
  // Save transaction
  saveTransaction(session->mobile, "deposit", amount);
  
  // Here you would control your ATM hardware (deposit slot, etc.)
  Serial.println("Deposit: " + String(amount) + " to " + session->mobile);
  
  server.send(200, "application/json", "{\"status\":\"success\",\"balance\":" + String(session->balance) + "}");
}

void handleGetTransactions() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  
  String token = server.header("Authorization");
  
  if (!verifySession(token)) {
    server.send(401, "application/json", "{\"status\":\"error\",\"message\":\"Unauthorized\"}");
    return;
  }
  
  UserSession* session = getSession(token);
  if (!session) {
    server.send(500, "application/json", "{\"status\":\"error\",\"message\":\"Session not found\"}");
    return;
  }
  
  // Read transactions from file
  String transactions = readTransactions(session->mobile);
  server.send(200, "application/json", transactions);
}

// Utility Functions

String generateOTP() {
  return String(random(1000, 9999));
}

String generateSessionToken() {
  String token = "";
  for (int i = 0; i < 32; i++) {
    token += String((char)random(97, 123)); // a-z
  }
  return token;
}

void storeOTP(String mobile, String otp) {
  if (otpCount >= MAX_OTPS) {
    // Remove oldest OTP
    for (int i = 0; i < MAX_OTPS - 1; i++) {
      otps[i] = otps[i + 1];
    }
    otpCount--;
  }
  
  otps[otpCount].mobile = mobile;
  otps[otpCount].otp = otp;
  otps[otpCount].expiry = millis() + 300000; // 5 minutes
  otpCount++;
}

bool verifyOTP(String mobile, String otp) {
  for (int i = 0; i < otpCount; i++) {
    if (otps[i].mobile == mobile && otps[i].otp == otp && millis() < otps[i].expiry) {
      return true;
    }
  }
  return false;
}

void removeOTP(String mobile) {
  for (int i = 0; i < otpCount; i++) {
    if (otps[i].mobile == mobile) {
      for (int j = i; j < otpCount - 1; j++) {
        otps[j] = otps[j + 1];
      }
      otpCount--;
      break;
    }
  }
}

void createSession(String mobile, String token) {
  if (sessionCount >= MAX_SESSIONS) {
    // Remove oldest session
    for (int i = 0; i < MAX_SESSIONS - 1; i++) {
      sessions[i] = sessions[i + 1];
    }
    sessionCount--;
  }
  
  sessions[sessionCount].mobile = mobile;
  sessions[sessionCount].token = token;
  sessions[sessionCount].expiry = millis() + 1800000; // 30 minutes
  sessions[sessionCount].balance = demoBalance; // Use demo balance for now
  sessionCount++;
}

bool verifySession(String token) {
  for (int i = 0; i < sessionCount; i++) {
    if (sessions[i].token == token && millis() < sessions[i].expiry) {
      return true;
    }
  }
  return false;
}

UserSession* getSession(String token) {
  for (int i = 0; i < sessionCount; i++) {
    if (sessions[i].token == token) {
      return &sessions[i];
    }
  }
  return nullptr;
}

void saveTransaction(String mobile, String type, float amount) {
  File file = SPIFFS.open("/transactions.txt", "a");
  if (file) {
    String data = mobile + "," + type + "," + String(amount) + "," + String(millis()) + "\n";
    file.print(data);
    file.close();
  }
}

String readTransactions(String mobile) {
  File file = SPIFFS.open("/transactions.txt", "r");
  if (!file) {
    return "{\"transactions\":[]}";
  }
  
  String json = "{\"transactions\":[";
  bool first = true;
  
  while (file.available()) {
    String line = file.readStringUntil('\n');
    if (line.startsWith(mobile + ",")) {
      if (!first) json += ",";
      first = false;
      
      // Parse line: mobile,type,amount,timestamp
      int comma1 = line.indexOf(',');
      int comma2 = line.indexOf(',', comma1 + 1);
      int comma3 = line.indexOf(',', comma2 + 1);
      
      String type = line.substring(comma1 + 1, comma2);
      String amount = line.substring(comma2 + 1, comma3);
      String timestamp = line.substring(comma3 + 1);
      
      json += "{\"type\":\"" + type + "\",\"amount\":" + amount + ",\"timestamp\":" + timestamp + "}";
    }
  }
  
  json += "]}";
  file.close();
  return json;
}

void cleanupExpiredData() {
  unsigned long currentTime = millis();
  
  // Clean expired OTPs
  for (int i = 0; i < otpCount; i++) {
    if (currentTime > otps[i].expiry) {
      for (int j = i; j < otpCount - 1; j++) {
        otps[j] = otps[j + 1];
      }
      otpCount--;
      i--; // Recheck this index
    }
  }
  
  // Clean expired sessions
  for (int i = 0; i < sessionCount; i++) {
    if (currentTime > sessions[i].expiry) {
      for (int j = i; j < sessionCount - 1; j++) {
        sessions[j] = sessions[j + 1];
      }
      sessionCount--;
      i--; // Recheck this index
    }
  }
}

void initializeGSM() {
  Serial.println("Initializing GSM module...");
  
  // Set SMS mode to text
  gsm.println("AT+CMGF=1");
  delay(1000);
  
  // Set character set to GSM
  gsm.println("AT+CSCS=\"GSM\"");
  delay(1000);
  
  // Check if module is responding
  gsm.println("AT");
  delay(1000);
  
  if (gsm.available()) {
    String response = gsm.readString();
    if (response.indexOf("OK") != -1) {
      Serial.println("GSM module initialized successfully");
    } else {
      Serial.println("GSM module not responding");
    }
  }
}

bool sendSMS(String number, String message) {
  gsm.println("AT+CMGS=\"" + number + "\"");
  delay(1000);
  gsm.println(message);
  delay(1000);
  gsm.write(26); // Ctrl+Z to send
  
  delay(5000); // Wait for sending
  
  // Check response
  if (gsm.available()) {
    String response = gsm.readString();
    if (response.indexOf("OK") != -1) {
      return true;
    }
  }
  
  return false;
}
