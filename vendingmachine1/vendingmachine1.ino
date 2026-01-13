#include <WiFi.h>
#include <HTTPClient.h>

// WiFi credentials
const char* ssid = "CUET-Students";
const char* password = "1020304050";

// Server URL
const char* serverURL = "http://10.19.1.192/quantity_monitor.php";

// ULN2003 Driver pins for 28BYJ-48 stepper motors
// Motor 1 - Product 5
const int MOTOR1_IN1 = 2;   // D2
const int MOTOR1_IN2 = 4;   // D4
const int MOTOR1_IN3 = 16;  // D16
const int MOTOR1_IN4 = 17;  // D17

// Motor 2 - Product 6
const int MOTOR2_IN1 = 18;  // D18
const int MOTOR2_IN2 = 19;  // D19
const int MOTOR2_IN3 = 21;  // D21
const int MOTOR2_IN4 = 22;  // D22

// Motor 3 - Product 7
const int MOTOR3_IN1 = 14;  // D23
const int MOTOR3_IN2 = 12;  // D25
const int MOTOR3_IN3 = 13;  // D26
const int MOTOR3_IN4 = 27;  // D27

// Motor 4 - Product 8
const int MOTOR4_IN1 = 32;  // D32
const int MOTOR4_IN2 = 33;  // D33
const int MOTOR4_IN3 = 34;  // D34
const int MOTOR4_IN4 = 35;  // D35

// 28BYJ-48 motor parameters - MODIFIED FOR 4-6 SECONDS
const int STEPS_PER_REVOLUTION = 2048;  // Standard for 28BYJ-48

// MODIFIED: Target 4-6 seconds per revolution
// For 4 seconds: 4096/4 = 1024 steps/sec → 0.977ms per step
// For 6 seconds: 4096/6 = 683 steps/sec → 1.464ms per step
// We'll use 1.2ms as starting point (≈5 seconds)
const int STEP_DELAY_MS = 1;          // Base delay in milliseconds
const int STEP_DELAY_MICROS = 1200;   // Additional microseconds (1200μs = 1.2ms)
// Total delay = 1ms + 1200μs = 2.2ms ≈ 5 seconds per revolution

// Use FULL-STEP sequence for more torque (recommended for vending)
const byte STEP_SEQUENCE[4][4] = {
  {1, 0, 0, 1},  // Step 1: Coils 1 & 4 ON
  {1, 1, 0, 0},  // Step 2: Coils 1 & 2 ON
  {0, 1, 1, 0},  // Step 3: Coils 2 & 3 ON
  {0, 0, 1, 1}   // Step 4: Coils 3 & 4 ON
};

// Current step position for each motor
int currentStep[4] = {0, 0, 0, 0};

// Store previous quantities
int previousQuantities[4] = {0, 0, 0, 0};
bool quantitiesInitialized = false;

// Check interval
const unsigned long CHECK_INTERVAL = 3000;
unsigned long lastCheck = 0;

// Motor states
bool motorRunning[4] = {false, false, false, false};
unsigned long motorStartTime[4] = {0, 0, 0, 0};
int remainingSteps[4] = {0, 0, 0, 0};

// Timer for precise stepping
unsigned long lastStepMicros[4] = {0, 0, 0, 0};

void setup() {
  Serial.begin(115200);
  
  // Initialize motor pins
  initializeMotorPins();
  
  // Connect to WiFi
  connectToWiFi();
  
  Serial.println("\n==========================================");
  Serial.println("   Vending Machine - Motor Control");
  Serial.println("==========================================");
  Serial.println("Motor: 28BYJ-48 with ULN2003");
  Serial.println("Steps per Revolution: " + String(STEPS_PER_REVOLUTION));
  Serial.println("Step Mode: FULL-STEP (4 steps/cycle) - More Torque");
  Serial.println("Step Delay: " + String(STEP_DELAY_MS) + "ms + " + String(STEP_DELAY_MICROS) + "μs");
  Serial.println("Total Delay: " + String(STEP_DELAY_MS + (STEP_DELAY_MICROS / 1000.0), 3) + "ms per step");
  
  // Calculate expected revolution time
  float stepDelayTotal = STEP_DELAY_MS + (STEP_DELAY_MICROS / 1000.0); // in ms
  float revTime = (STEPS_PER_REVOLUTION * stepDelayTotal) / 1000.0; // in seconds
  Serial.println("Expected revolution time: " + String(revTime, 2) + " seconds (4-6 sec range)");
  
  Serial.println("Monitoring Products: 5, 6, 7, 8");
  Serial.println("==========================================\n");
  
  // Test motor 1 on startup
  Serial.println("Testing Motor 1 (1 revolution in 4-6 seconds)...");
  delay(1000);
  testMotorRevolution(0);
}

void loop() {
  // Handle WiFi
  if (WiFi.status() != WL_CONNECTED) {
    connectToWiFi();
  }
  
  // Check quantities
  if (millis() - lastCheck >= CHECK_INTERVAL) {
    checkQuantities();
    lastCheck = millis();
  }
  
  // Update motors with precise timing
  updateMotorsPrecise();
  
  // Handle serial commands
  handleSerialCommands();
  
  // Small delay when no motor is running
  bool anyMotorRunning = false;
  for (int i = 0; i < 4; i++) {
    if (motorRunning[i]) anyMotorRunning = true;
  }
  if (!anyMotorRunning) {
    delay(10);
  }
}

void initializeMotorPins() {
  // Set all motor pins as OUTPUT
  int motorPins[] = {
    MOTOR1_IN1, MOTOR1_IN2, MOTOR1_IN3, MOTOR1_IN4,
    MOTOR2_IN1, MOTOR2_IN2, MOTOR2_IN3, MOTOR2_IN4,
    MOTOR3_IN1, MOTOR3_IN2, MOTOR3_IN3, MOTOR3_IN4,
    MOTOR4_IN1, MOTOR4_IN2, MOTOR4_IN3, MOTOR4_IN4
  };
  
  for (int i = 0; i < 16; i++) {
    pinMode(motorPins[i], OUTPUT);
    digitalWrite(motorPins[i], LOW);
  }
}

void connectToWiFi() {
  Serial.println("Connecting to WiFi...");
  WiFi.begin(ssid, password);
  
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 20) {
    delay(500);
    Serial.print(".");
    attempts++;
  }
  
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nConnected! IP: " + WiFi.localIP().toString());
  } else {
    Serial.println("\nFailed to connect!");
  }
}

void checkQuantities() {
  if (WiFi.status() != WL_CONNECTED) return;
  
  HTTPClient http;
  http.begin(serverURL);
  http.addHeader("Content-Type", "application/json");
  
  int httpCode = http.POST("{}");
  
  if (httpCode == HTTP_CODE_OK) {
    String payload = http.getString();
    parseQuantities(payload);
  } else {
    Serial.println("HTTP Error: " + String(httpCode));
  }
  
  http.end();
}

void parseQuantities(String json) {
  int start = json.indexOf("\"products\":[");
  if (start == -1) return;
  
  start += 11;
  int pos = start;
  
  while (pos < json.length() && json.indexOf("{\"id\":", pos) != -1) {
    int productStart = json.indexOf("{\"id\":", pos);
    int productEnd = json.indexOf("}", productStart);
    
    if (productEnd == -1) break;
    
    processProduct(json.substring(productStart, productEnd + 1));
    pos = productEnd + 1;
  }
}

void processProduct(String productJson) {
  // Extract product ID
  int idStart = productJson.indexOf("\"id\":") + 5;
  int idEnd = productJson.indexOf(",", idStart);
  if (idEnd == -1) idEnd = productJson.indexOf("}", idStart);
  int productId = productJson.substring(idStart, idEnd).toInt();
  
  // Extract quantity
  int qtyStart = productJson.indexOf("\"quantity\":") + 11;
  int qtyEnd = productJson.indexOf(",", qtyStart);
  if (qtyEnd == -1) qtyEnd = productJson.indexOf("}", qtyStart);
  int currentQty = productJson.substring(qtyStart, qtyEnd).toInt();
  
  // Get product name
  String productName = "Product " + String(productId);
  
  // Check for changes
  int previousQty = getPreviousQuantity(productId);
  
  if (!quantitiesInitialized) {
    updatePreviousQuantity(productId, currentQty);
    return;
  }
  
  if (currentQty < previousQty) {
    int itemsSold = previousQty - currentQty;
    Serial.println("\n🚀 Product " + String(productId) + " sold: " + String(itemsSold) + " items");
    
    int motorIndex = productId - 5;
    if (motorIndex >= 0 && motorIndex < 4) {
      startMotorDispensing(motorIndex, itemsSold);
    }
  }
  
  updatePreviousQuantity(productId, currentQty);
}

int getPreviousQuantity(int productId) {
  switch(productId) {
    case 5: return previousQuantities[0];
    case 6: return previousQuantities[1];
    case 7: return previousQuantities[2];
    case 8: return previousQuantities[3];
    default: return 0;
  }
}

void updatePreviousQuantity(int productId, int quantity) {
  switch(productId) {
    case 5: previousQuantities[0] = quantity; break;
    case 6: previousQuantities[1] = quantity; break;
    case 7: previousQuantities[2] = quantity; break;
    case 8: previousQuantities[3] = quantity; break;
  }
  
  if (!quantitiesInitialized && previousQuantities[0] != 0 && 
      previousQuantities[1] != 0 && previousQuantities[2] != 0 && 
      previousQuantities[3] != 0) {
    quantitiesInitialized = true;
    Serial.println("All quantities initialized!");
  }
}

void startMotorDispensing(int motorIndex, int itemCount) {
  if (motorRunning[motorIndex]) {
    Serial.println("Motor busy, queuing...");
    return;
  }
  
  motorRunning[motorIndex] = true;
  remainingSteps[motorIndex] = STEPS_PER_REVOLUTION * itemCount;
  motorStartTime[motorIndex] = millis();
  lastStepMicros[motorIndex] = micros();
  
  Serial.println("Motor " + String(motorIndex+1) + " starting: " + 
                String(itemCount) + " items (" + 
                String(remainingSteps[motorIndex]) + " steps)");
  
  // Calculate expected time
  float totalDelay = STEP_DELAY_MS + (STEP_DELAY_MICROS / 1000.0); // ms
  float expectedTime = (remainingSteps[motorIndex] * totalDelay) / 1000.0; // seconds
  Serial.print("Expected time: ");
  Serial.print(expectedTime, 1);
  Serial.println(" seconds");
}

// NEW: Precise motor control using microseconds
void updateMotorsPrecise() {
  unsigned long currentMicros = micros();
  
  for (int i = 0; i < 4; i++) {
    if (motorRunning[i] && remainingSteps[i] > 0) {
      // Calculate total delay in microseconds
      unsigned long totalDelayMicros = (STEP_DELAY_MS * 1000) + STEP_DELAY_MICROS;
      
      if (currentMicros - lastStepMicros[i] >= totalDelayMicros) {
        // Take one step
        stepMotorDirect(i, currentStep[i]);
        
        // Update to next step
        currentStep[i] = (currentStep[i] + 1) % 4;
        remainingSteps[i]--;
        lastStepMicros[i] = currentMicros;
        
        // Show progress every 400 steps
        if (remainingSteps[i] % 400 == 0 && remainingSteps[i] > 0) {
          int progress = ((STEPS_PER_REVOLUTION - remainingSteps[i]) * 100) / STEPS_PER_REVOLUTION;
          float elapsed = (millis() - motorStartTime[i]) / 1000.0;
          Serial.print("Motor " + String(i+1) + ": ");
          Serial.print(progress);
          Serial.print("%, Time: ");
          Serial.print(elapsed, 1);
          Serial.println("s");
        }
        
        // Check if finished
        if (remainingSteps[i] == 0) {
          motorRunning[i] = false;
          stopMotor(i);
          float totalTime = (millis() - motorStartTime[i]) / 1000.0;
          Serial.println("✅ Motor " + String(i+1) + " finished in " + 
                        String(totalTime, 2) + " seconds");
        }
      }
    }
  }
}

// NEW: Direct step function without complex logic
void stepMotorDirect(int motorIndex, int step) {
  switch(motorIndex) {
    case 0: // Motor 1
      digitalWrite(MOTOR1_IN1, STEP_SEQUENCE[step][0]);
      digitalWrite(MOTOR1_IN2, STEP_SEQUENCE[step][1]);
      digitalWrite(MOTOR1_IN3, STEP_SEQUENCE[step][2]);
      digitalWrite(MOTOR1_IN4, STEP_SEQUENCE[step][3]);
      break;
    case 1: // Motor 2
      digitalWrite(MOTOR2_IN1, STEP_SEQUENCE[step][0]);
      digitalWrite(MOTOR2_IN2, STEP_SEQUENCE[step][1]);
      digitalWrite(MOTOR2_IN3, STEP_SEQUENCE[step][2]);
      digitalWrite(MOTOR2_IN4, STEP_SEQUENCE[step][3]);
      break;
    case 2: // Motor 3
      digitalWrite(MOTOR3_IN1, STEP_SEQUENCE[step][0]);
      digitalWrite(MOTOR3_IN2, STEP_SEQUENCE[step][1]);
      digitalWrite(MOTOR3_IN3, STEP_SEQUENCE[step][2]);
      digitalWrite(MOTOR3_IN4, STEP_SEQUENCE[step][3]);
      break;
    case 3: // Motor 4
      digitalWrite(MOTOR4_IN1, STEP_SEQUENCE[step][0]);
      digitalWrite(MOTOR4_IN2, STEP_SEQUENCE[step][1]);
      digitalWrite(MOTOR4_IN3, STEP_SEQUENCE[step][2]);
      digitalWrite(MOTOR4_IN4, STEP_SEQUENCE[step][3]);
      break;
  }
}

void stopMotor(int motorIndex) {
  switch(motorIndex) {
    case 0:
      digitalWrite(MOTOR1_IN1, LOW);
      digitalWrite(MOTOR1_IN2, LOW);
      digitalWrite(MOTOR1_IN3, LOW);
      digitalWrite(MOTOR1_IN4, LOW);
      break;
    case 1:
      digitalWrite(MOTOR2_IN1, LOW);
      digitalWrite(MOTOR2_IN2, LOW);
      digitalWrite(MOTOR2_IN3, LOW);
      digitalWrite(MOTOR2_IN4, LOW);
      break;
    case 2:
      digitalWrite(MOTOR3_IN1, LOW);
      digitalWrite(MOTOR3_IN2, LOW);
      digitalWrite(MOTOR3_IN3, LOW);
      digitalWrite(MOTOR3_IN4, LOW);
      break;
    case 3:
      digitalWrite(MOTOR4_IN1, LOW);
      digitalWrite(MOTOR4_IN2, LOW);
      digitalWrite(MOTOR4_IN3, LOW);
      digitalWrite(MOTOR4_IN4, LOW);
      break;
  }
}

// NEW: Test function with timing measurement
void testMotorRevolution(int motorIndex) {
  Serial.println("\n⏱️ Testing Motor " + String(motorIndex+1) + " - One Revolution");
  Serial.println("Target: 4-6 seconds");
  
  unsigned long startTime = millis();
  int steps = STEPS_PER_REVOLUTION;
  
  // Direct control for accurate timing
  for (int i = 0; i < steps; i++) {
    unsigned long stepStart = micros();
    
    // Take step
    stepMotorDirect(motorIndex, i % 4);
    
    // Wait for exact delay
    unsigned long targetDelay = (STEP_DELAY_MS * 1000) + STEP_DELAY_MICROS;
    while (micros() - stepStart < targetDelay) {
      // Busy wait for precise timing
    }
    
    // Show progress
    if (i % 500 == 0 && i > 0) {
      float elapsed = (millis() - startTime) / 1000.0;
      int percent = (i * 100) / steps;
      Serial.print("  " + String(percent) + "%, Time: " + String(elapsed, 1) + "s\n");
    }
  }
  
  // Turn off motor
  stopMotor(motorIndex);
  
  unsigned long endTime = millis();
  float totalSeconds = (endTime - startTime) / 1000.0;
  
  Serial.println("\n📊 TEST RESULTS:");
  Serial.print("  Actual time: ");
  Serial.print(totalSeconds, 2);
  Serial.println(" seconds");
  
  if (totalSeconds >= 4.0 && totalSeconds <= 6.0) {
    Serial.println("  ✅ PERFECT! Within 4-6 second range");
  } else if (totalSeconds < 4.0) {
    Serial.println("  ⚠️ Too fast! Increase STEP_DELAY_MICROS");
  } else {
    Serial.println("  ⚠️ Too slow! Decrease STEP_DELAY_MICROS");
  }
}

// Original function kept for compatibility
void rotateMotorSteps(int motorIndex, int steps) {
  Serial.println("Rotating motor " + String(motorIndex+1) + " " + String(steps) + " steps");
  
  unsigned long startTime = millis();
  
  for (int i = 0; i < steps; i++) {
    stepMotorDirect(motorIndex, i % 4);
    
    // Combined delay
    delay(STEP_DELAY_MS);
    delayMicroseconds(STEP_DELAY_MICROS);
  }
  
  stopMotor(motorIndex);
  
  unsigned long endTime = millis();
  float totalSeconds = (endTime - startTime) / 1000.0;
  Serial.print("Completed in ");
  Serial.print(totalSeconds, 2);
  Serial.println(" seconds");
}

// ========== TROUBLESHOOTING & TESTING ==========

void handleSerialCommands() {
  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    
    if (cmd == "t1") { testMotorRevolution(0); }
    else if (cmd == "t2") { testMotorRevolution(1); }
    else if (cmd == "t3") { testMotorRevolution(2); }
    else if (cmd == "t4") { testMotorRevolution(3); }
    else if (cmd == "r1") { rotateMotorSteps(0, STEPS_PER_REVOLUTION); }
    else if (cmd == "r2") { rotateMotorSteps(1, STEPS_PER_REVOLUTION); }
    else if (cmd == "r3") { rotateMotorSteps(2, STEPS_PER_REVOLUTION); }
    else if (cmd == "r4") { rotateMotorSteps(3, STEPS_PER_REVOLUTION); }
    else if (cmd == "fast") {
      // Test faster speed (4 seconds)
      Serial.println("Testing 4-second revolution...");
      int oldMicros = STEP_DELAY_MICROS;
      // Temporarily use 950μs delay for testing
      for (int i = 0; i < STEPS_PER_REVOLUTION; i++) {
        stepMotorDirect(0, i % 4);
        delay(1);  // 1ms
        delayMicroseconds(950);  // 0.95ms
      }
      stopMotor(0);
      Serial.println("4-second test completed");
    }
    else if (cmd == "slow") {
      // Test slower speed (6 seconds)
      Serial.println("Testing 6-second revolution...");
      for (int i = 0; i < STEPS_PER_REVOLUTION; i++) {
        stepMotorDirect(0, i % 4);
        delay(1);  // 1ms
        delayMicroseconds(1460);  // 1.46ms
      }
      stopMotor(0);
      Serial.println("6-second test completed");
    }
    else if (cmd == "adjust") {
      adjustMotorSpeed();
    }
    else if (cmd == "status") {
      Serial.println("\n📊 Motor Status:");
      for (int i = 0; i < 4; i++) {
        Serial.print("Motor " + String(i+1) + ": ");
        if (motorRunning[i]) {
          Serial.print("RUNNING (");
          Serial.print(remainingSteps[i]);
          Serial.print(" steps left)");
          float elapsed = (millis() - motorStartTime[i]) / 1000.0;
          Serial.print(", Time: ");
          Serial.print(elapsed, 1);
          Serial.println("s");
        } else {
          Serial.println("IDLE");
        }
      }
    }
    else if (cmd == "help") {
      Serial.println("\nAvailable commands:");
      Serial.println("t1-t4: Test motor 1 revolution with timing");
      Serial.println("r1-r4: Rotate motor 1 revolution");
      Serial.println("fast: Test 4-second revolution");
      Serial.println("slow: Test 6-second revolution");
      Serial.println("adjust: Adjust motor speed");
      Serial.println("status: Show motor status");
      Serial.println("help: Show this help");
    }
  }
}

// NEW: Function to adjust motor speed
void adjustMotorSpeed() {
  Serial.println("\n🎛️ Adjust Motor Speed for 4-6 Second Revolution");
  Serial.println("Current settings:");
  Serial.println("  STEP_DELAY_MS = " + String(STEP_DELAY_MS) + "ms");
  Serial.println("  STEP_DELAY_MICROS = " + String(STEP_DELAY_MICROS) + "μs");
  Serial.println("  Total delay = " + String(STEP_DELAY_MS + (STEP_DELAY_MICROS/1000.0), 3) + "ms");
  
  float currentTime = (STEPS_PER_REVOLUTION * (STEP_DELAY_MS + (STEP_DELAY_MICROS/1000.0))) / 1000.0;
  Serial.println("  Expected time = " + String(currentTime, 2) + " seconds");
  
  Serial.println("\nTo adjust speed, modify these lines in code:");
  Serial.println("  const int STEP_DELAY_MS = 1;");
  Serial.println("  const int STEP_DELAY_MICROS = 1200;");
  Serial.println("\nFor 4 seconds: Use STEP_DELAY_MICROS = 950");
  Serial.println("For 5 seconds: Use STEP_DELAY_MICROS = 1200 (current)");
  Serial.println("For 6 seconds: Use STEP_DELAY_MICROS = 1460");
}