#define BLYNK_TEMPLATE_NAME "Dial operation"
#define BLYNK_TEMPLATE_ID "TMPL6A1KNj7EQ"

#include <TinyGPSPlus.h>
#include <LiquidCrystal_I2C.h>
#include <vector>
#include <WiFi.h>
#include <WiFiClient.h>
#include <BlynkSimpleEsp32.h>

#define SIMRX2 22
#define SIMTX2 23
#define NEORX2 25 
#define NEOTX2 26 
#define LCDSDA 32 
#define LCDSCL 33 
#define SERIAL_BAUD 9600 
#define RIGHTBUTTON 19
#define DIALBUTTON 18
#define LEFTBUTTON 17
#define SIMBUTTON 16
#define RELAYPIN 21

HardwareSerial SIMserial(2);
HardwareSerial NEOserial(1); 

LiquidCrystal_I2C lcd(0x27, 16, 2);
TinyGPSPlus gps;

int rightButtonState = 1; // 1 = HIGH (not pressed), 0 = LOW (pressed)
int leftButtonState = 1; 
int dialButtonState = 1; 
int simButtonState = 1;
int virRightButtonState = 1; 
int virLeftButtonState = 1;
int virDialButtonState = 1; 

bool dialButtonStateChanged = false;
bool simButtonStateChanged = true;
bool opActive = false;
int selectedNumber = 0;

int usedContacts = 0;

String response = "";
String sms = "";
String firstLine = "";
String secondLine = "";

std::vector<String> contactNumber;
std::vector<String> contactName;

// WiFi credentials
char auth[] = "Q8WUwLQnwo0rH1JpIGTWh7cdoMxpCwHV";
char ssid[] = "shayinn";
char pass[] = "SHAYIN1172008";

unsigned long currentMillis = 0;
unsigned long prevMillis = 0;

void setup() {
  // Start the main Serial Monitor
  response.reserve(256);  // Allocate once
  sms.reserve(512);
  firstLine.reserve(20);
  secondLine.reserve(20);

  pinMode(RELAYPIN, OUTPUT);  // Place digital pin to OUTPUT, rather than INPUT
  digitalWrite(RELAYPIN, LOW);  // Turn on SIM card immediately as soon as the device starts

  Serial.begin(SERIAL_BAUD);

  pinMode(RIGHTBUTTON, INPUT_PULLUP);
  pinMode(DIALBUTTON, INPUT_PULLUP);
  pinMode(LEFTBUTTON, INPUT_PULLUP);
  pinMode(SIMBUTTON, INPUT_PULLUP);

  SIMserial.begin(SERIAL_BAUD, SERIAL_8N1, SIMRX2, SIMTX2); 
  delay(3000); // Wait for module to be ready

  NEOserial.begin(SERIAL_BAUD, SERIAL_8N1, NEORX2, NEOTX2);
   
  // Start I2C with custom pins
  Wire.begin(LCDSDA, LCDSCL);

  // ATD+ +639616997777; <-- Call, semicolon is needed
  // ATH <--- Hang up call

  SIMserial.println("AT+CPBS=\"SM\""); // Select SIM storage
  delay(500);
  getSIMCapacity();  

  if (usedContacts > 0) {
    contactNumber.reserve(usedContacts);
    contactName.reserve(usedContacts);
    int currentIndex = 1;
    while (currentIndex <= usedContacts) {
      readContact(currentIndex);
      ++currentIndex;
    }
  }

  WiFi.begin(ssid, pass);
  Blynk.config(auth);
  Blynk.connect();

  // Initialize LCD
  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("Good day! I hope ");
  lcd.setCursor(0, 1);
  lcd.print("you are safe!    ");
  Blynk.virtualWrite(V1, "Good day! I hope you're well");
  Blynk.virtualWrite(V0, "Always take care!");
}

void loop(){
  Blynk.run();

  while (NEOserial.available() > 0) { 
    // get the byte data from the GPS
    char gpsData = NEOserial.read();
    gps.encode(gpsData);
  }

  if (usedContacts == 0) {
    getSIMCapacity();  
    contactNumber.reserve(usedContacts);
    contactName.reserve(usedContacts);
    int currentIndex = 1;
    while (currentIndex <= usedContacts) {
      readContact(currentIndex);
      ++currentIndex;
    }
  }

  rightButtonState = digitalRead(RIGHTBUTTON);
  leftButtonState = digitalRead(LEFTBUTTON); 
  dialButtonState = digitalRead(DIALBUTTON); 
  simButtonState = digitalRead(SIMBUTTON);

  if (simButtonState == 0) {
    simButtonStateChanged = !simButtonStateChanged;
    if (simButtonStateChanged) digitalWrite(RELAYPIN, LOW);
    else {
      // Cleanup, reset prototype since SIM module is off
      usedContacts = 0;
      lcd.setCursor(0, 0);
      lcd.print("Good day! I hope ");
      lcd.setCursor(0, 1);
      lcd.print("you are safe!    ");  // Extra whitespaces to clear characters, do not remove!
      Blynk.virtualWrite(V1, "Good day! I hope you're well");
      Blynk.virtualWrite(V0, "Always take care!");
      digitalWrite(RELAYPIN, HIGH);
    }
  }
  if (rightButtonState == 0 || virRightButtonState == 0) {
    ++selectedNumber;
    if (selectedNumber >= usedContacts) selectedNumber = 0;
    updateLCDBlynk();
    SIMserial.println("ATH");
    dialButtonStateChanged = false;
  }
  if (leftButtonState == 0 || virLeftButtonState == 0) {
    --selectedNumber;
    if (selectedNumber <= -1) selectedNumber = usedContacts - 1;
    updateLCDBlynk();
    SIMserial.println("ATH");
    dialButtonStateChanged = false;  // Ensures proper state reset
  }
  if (dialButtonState == 0 || virDialButtonState == 0) {
    if (usedContacts <= 0) return;
    if (selectedNumber <= -1 || selectedNumber >= usedContacts) selectedNumber = 0;  // Fixes edge case where dial is performed on introduction message
    updateLCDBlynk();
    dialButtonStateChanged = !dialButtonStateChanged; 
    if (dialButtonStateChanged) {
      if (opActive) return;  // Operation performed, do not do anything until operation is done
      opActive = true;
      // Poll here
      pollMessageActive();
      String cmd = "ATD" + contactNumber[selectedNumber] + ";";
      SIMserial.println(cmd);
      // Poll here
      pollCallActive(30000);
      send_SOSSMS();

      firstLine = "Dialed number   ";  // Extra whitespaces to clear characters, do not remove!
      lcd.setCursor(0, 0);
      lcd.print(firstLine);
      secondLine = "Sent SOS message ";
      lcd.setCursor(0, 1);
      lcd.print(secondLine);
      Blynk.virtualWrite(V1, firstLine);
      Blynk.virtualWrite(V0, secondLine);
    }
    else {
      SIMserial.println("ATH");
      firstLine = "Call ended      ";  // Extra whitespaces to clear characters, do not remove!
      lcd.setCursor(0, 0);
      lcd.print(firstLine);
      secondLine = "Please try again ";
      lcd.setCursor(0, 1);
      lcd.print(secondLine);
      Blynk.virtualWrite(V1, firstLine);
      Blynk.virtualWrite(V0, secondLine);
      opActive = false;

      unsigned long startTime = millis();
      while (millis() - startTime < 2000) {}
      updateLCDBlynk();
    }
  }

  currentMillis = millis();
  if (currentMillis - prevMillis >= 3000) {
    // Reconnect to Wi-Fi and Blynk if something goes wrong
    prevMillis = currentMillis;
    if (WiFi.status() != WL_CONNECTED) WiFi.reconnect();
    if (!Blynk.connected()) Blynk.connect(3000); // 100ms timeout = non-blocking style
  }
}

void pollCallActive(unsigned long timeout_ms) {
    unsigned long startTime = millis();

    while (millis() - startTime < timeout_ms) {
        SIMserial.println("AT+CLCC"); // ask SIM800L for current calls
        delay(100); // small wait for response
        bool callExists = false;
        while (SIMserial.available()) {
            String line = SIMserial.readStringUntil('\n');
            line.trim();

            // Only parse +CLCC lines
            if (line.startsWith("+CLCC")) callExists = true;
        }
        if (!callExists) return;  // No more call, proceed
        delay(100); // small delay before next poll
    }

    return; // timeout, call not active
}

void pollMessageActive() {
    unsigned long startTime = millis();

    while (millis() - startTime < 3500) {
        while (SIMserial.available()) {
            String line = SIMserial.readStringUntil('\n');
            line.trim();

            // Only parse +CLCC lines
            if (line.startsWith("+CMGS:") || line.startsWith("+CMS ERROR")) return;  // Operation executed, return to make call
        }
        delay(100); // small delay before next poll
    }

    return; // timeout, call operation can proceed
}

BLYNK_WRITE(V3) {   // Right
  virRightButtonState = param.asInt();
}

BLYNK_WRITE(V2) {   // Left
  virLeftButtonState = param.asInt();
}

BLYNK_WRITE(V4) {   // Dial
  virDialButtonState = param.asInt();
}

void getSIMCapacity() {
  SIMserial.println("AT+CPBS?");
  delay(1000);

  response = "";

  while (SIMserial.available()) {
    response += (char)SIMserial.read();
  }

  int start = response.indexOf("+CPBS:");
  if (start != -1) {

    int firstComma  = response.indexOf(',', start);
    int secondComma = response.indexOf(',', firstComma + 1);

    usedContacts = response.substring(firstComma + 1, secondComma).toInt();
  }
}

void readContact(int index) {
  SIMserial.println("AT+CPBR=" + String(index));
  delay(1000);

  response = "";

  while (SIMserial.available()) {
    char c = SIMserial.read();
    response += c;
  }

  // Look for +CPBR line
  int start = response.indexOf("+CPBR:");
  if (start != -1) {
    int firstQuote  = response.indexOf('"', start);
    int secondQuote = response.indexOf('"', firstQuote + 1);
    int thirdQuote  = response.indexOf('"', secondQuote + 1);
    int fourthQuote = response.indexOf('"', thirdQuote + 1);

    contactNumber.emplace_back(response.substring(firstQuote + 1, secondQuote));
    contactName.emplace_back(response.substring(thirdQuote + 1, fourthQuote));
  }
}

void updateLCDBlynk() {
  // Print message
  if (usedContacts <= 0) return;
  firstLine = "#: ";
  firstLine += contactNumber[selectedNumber];
  for (int i = firstLine.length(); i <= 16; ++i) firstLine += " ";
  lcd.setCursor(0, 0);
  lcd.print(firstLine);

  secondLine = "@: ";
  secondLine += contactName[selectedNumber];
  for (int i = secondLine.length(); i <= 16; ++i) secondLine += " ";
  lcd.setCursor(0, 1);
  lcd.print(secondLine);

  Blynk.virtualWrite(V0, "Name: " + contactName[selectedNumber]);
  Blynk.virtualWrite(V1, "Number: " + contactNumber[selectedNumber]);
}

void send_SOSSMS()
{
  if (!gps.location.isValid()) return;
  SIMserial.println("AT+CMGF=1"); // Configuring TEXT mode
  delay(1000);
  SIMserial.println("AT+CMGS=\"" + contactNumber[selectedNumber] + "\"");  // Select number
  delay(1000);
  sms = "ALERT PROTOTYPE: I am in danger, I need help. I am using a prototype based on ESP32. I have no speaker but I can send an automated message through this prototype, I can also dial and send my coordinates. Please send help as soon as possible.";
  sms += "\nLatitude: " + String(gps.location.lat(), 6);
  sms += "\nLongitude: " + String(gps.location.lng(), 6);
  if (gps.altitude.isValid()) sms += "\nAttitude: " + String(gps.altitude.meters()) + " m";
  if (gps.time.isValid()) {
    int utcHour = gps.time.hour();
    int localHour = utcHour + 8;
    if (localHour >= 24) {
      localHour -= 24;
    }
    sms += "\nDate: " + String(gps.date.month()) + "-" + String(gps.date.day()) + "-" + String(gps.date.year());
    sms += "\nTime: " + String(localHour) + ":" + String(gps.time.minute());
  }
  SIMserial.print(sms); // text content
  SIMserial.write(26);  // Send message
}