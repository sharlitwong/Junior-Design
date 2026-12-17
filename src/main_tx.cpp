// SENDING THE WEBSOCKET STATES
/*
 Junior Design
 Blues Clues
*/
#include <Adafruit_NeoPixel.h>
#include <pwm.h>
#include <esp32_secrets.h>
#include <websocket.h>
#include <duonav.h>   // only for the DUO_* message texts, so the fake partner sends exactly what the bot expects

#define TEAM_TAG "BLUESCLUES:"

// #define MOTOR_1_PWM    1
// #define MOTOR_2_PWM    2
// #define MOTOR_1_DIR1   4
// #define MOTOR_1_DIR2   5
// #define MOTOR_2_DIR1   6
// #define MOTOR_2_DIR2   7
#define LED            38   // onboard LED: green flashes = sent, rainbow = our bot's message arrived
#define NUM_LEDS       1

#define UP_BUTTON     42
#define DOWN_BUTTON   41
#define RIGHT_BUTTON  2
#define LEFT_BUTTON   1
#define STOP_BUTTON   40

#define CW_BUTTON     4
#define CCW_BUTTON    5
#define PARTNER_TEST_BUTTON 39   // stands in for Indigo: sends their forward command
#define START_DEMO_BUTTON   21   // partner demo: our bot blinks, then sends indigo-forward

// track run start buttons (label them on the breadboard!)
#define SOLO1_BUTTON  6    // solo track, solo spec's Bot #1 route (red lane)
#define SOLO2_BUTTON  17   // solo track, solo spec's Bot #2 route (blue lane)
#define DUO1_BUTTON   15   // duo track as Bot #1
#define DUO2_BUTTON   16   // duo track as Bot #2
#define FAKE_PARTNER_BUTTON 18  // pretends to be the other duo bot: each press sends its next message

// character sent after TEAM_TAG for each button
// (RX: '1'-'7' moves, '8' lane following, '9' start demo, 'A'/'B' solo, 'C'/'D' duo)
#define UP_COMMAND    '1'
#define DOWN_COMMAND  '2'
#define CW_COMMAND    '3'
#define CCW_COMMAND   '4'
#define STOP_COMMAND  '5'
#define TURN_RIGHT_COMMAND '6'
#define TURN_LEFT_COMMAND '7'
#define START_DEMO_COMMAND '9'   // RX blinks, then tells Indigo to move forward
#define PARTNER_TEST_COMMAND 'P'   // marker only; loop() sends PARTNER_FORWARD instead of a tag
#define SOLO1_COMMAND 'A'
#define SOLO2_COMMAND 'B'
#define DUO1_COMMAND  'C'
#define DUO2_COMMAND  'D'
#define FAKE_PARTNER_COMMAND 'F'   // marker only; loop() sends the fake partner's next message

// what Indigo sends us (exact string from the shared doc)
#define PARTNER_FORWARD "bluesClues-forward"

// Fake partner, for testing the duo track without Indigo. Each press of FAKE_PARTNER_BUTTON
// sends the other bot's next message, in order; after the last one it starts over.
// Pressing DUO1 (we are Bot #1) or DUO2 (we are Bot #2) picks the list and starts it over.
const char* FAKE_BOT2_MESSAGES[] = { DUO_RED_FOUND, DUO_BOT2_HOME };            // when we are Bot #1
const char* FAKE_BOT1_MESSAGES[] = { DUO_BLUE_FOUND, DUO_ACK, DUO_BOT1_HOME };  // when we are Bot #2
bool fakeIsBot2 = true;   // true = pretend to be Bot #2 (default, until DUO2 is pressed)
int fakeNext = 0;         // index of the next message to send

volatile char pendingCommand = 0;  // 0 = nothing to send, set by the ISRs
volatile unsigned long lastInterruptTime = 0;

const char* SERVER_IP = "10.5.9.24";  // IP of server ESP32
const uint16_t SERVER_PORT = 80;
const char* SERVER_PATH = "/ws";

const char* WIFI_SSID = SECRET_SSID;
const char* WIFI_PASSWORD = SECRET_PASS;

const char* CLIENT_ID = "BLUESCLUES12"; //esp without breadboard

unsigned long lastSendTime = 0;

enum State {
    FORWARD,
    BACKWARD,
    PIVOTCW,
    PIVOTCCW,
    STOP,
    TURN_RIGHT,
    TURN_LEFT,
    NUM_STATES
};

Websocket webSocket(
    WIFI_SSID,
    WIFI_PASSWORD,
    SERVER_IP,
    SERVER_PORT,
    SERVER_PATH,
    CLIENT_ID
);

void IRAM_ATTR queueCommand(char command) { //shared by all button ISRs
  unsigned long now = millis();
  if (now - lastInterruptTime > 200) {  // debounce
    pendingCommand = command;
    lastInterruptTime = now;
  }
}

//One Interrupt Service Routine per pushbutton
void IRAM_ATTR handleUpISR()    { 
    queueCommand(UP_COMMAND); 
}
void IRAM_ATTR handleDownISR()  { 
    queueCommand(DOWN_COMMAND); 
}
void IRAM_ATTR handleRightISR() { 
    queueCommand(TURN_RIGHT_COMMAND); 
}
void IRAM_ATTR handleLeftISR()  { 
    queueCommand(TURN_LEFT_COMMAND); 
}
void IRAM_ATTR handleStopISR()  { 
    queueCommand(STOP_COMMAND); 
}
void IRAM_ATTR handleCWISR()  { 
    queueCommand(CW_COMMAND); 
}
void IRAM_ATTR handleCCWISR()  { 
    queueCommand(CCW_COMMAND); 
}
void IRAM_ATTR handlePartnerTestISR() { 
    queueCommand(PARTNER_TEST_COMMAND); 
}
void IRAM_ATTR handleStartDemoISR() {
    queueCommand(START_DEMO_COMMAND);
}
void IRAM_ATTR handleSolo1ISR() {
    queueCommand(SOLO1_COMMAND);
}
void IRAM_ATTR handleSolo2ISR() {
    queueCommand(SOLO2_COMMAND);
}
void IRAM_ATTR handleDuo1ISR() {
    queueCommand(DUO1_COMMAND);
}
void IRAM_ATTR handleDuo2ISR() {
    queueCommand(DUO2_COMMAND);
}
void IRAM_ATTR handleFakePartnerISR() {
    queueCommand(FAKE_PARTNER_COMMAND);
}

const char* fakeMessage(int i) { return fakeIsBot2 ? FAKE_BOT2_MESSAGES[i] : FAKE_BOT1_MESSAGES[i]; }
int fakeCount() { return fakeIsBot2 ? 2 : 3; }

// prints who the fake partner is pretending to be and what the next press sends
void printFakeNext() {
    Serial.printf("[FAKE BOT%c] next press sends message %d of %d: \"%s\"\n",
                  fakeIsBot2 ? '2' : '1', fakeNext + 1, fakeCount(), fakeMessage(fakeNext));
}

void noteSent(const String& msg);   // LED section below: green flashes when this message's echo comes back

// sends the fake partner's next message; only moves on if it was really sent
void sendFakePartnerMessage() {
    const char* msg = fakeMessage(fakeNext);
    Serial.printf("[FAKE BOT%c] sending \"%s\" ... ", fakeIsBot2 ? '2' : '1', msg);
    if (webSocket.sendText(msg)) {
        Serial.println("sent");
        noteSent(msg);
        fakeNext = (fakeNext + 1) % fakeCount();
    } else {
        Serial.println("NOT sent (not authenticated), press again to retry");
    }
    printFakeNext();
}

State currentState = FORWARD;

// Onboard LED, same signals as the bot (each 1.5 s, off otherwise):
//   two green flashes = "my message went out": the server echoed back what a button press sent
//                       (no flashes = the press didn't go through, press again)
//   rainbow           = one of our bot's duo messages arrived (what the partner bot would see)
// If a signal comes while one is showing, it waits its turn (only one can wait).
Adafruit_NeoPixel rgb(NUM_LEDS, LED, NEO_GRB + NEO_KHZ800);
enum LedSignal { NO_SIGNAL, SENT, RECEIVED };
const unsigned long SIGNAL_MS = 1500;        // same as the bot's signals
const unsigned long RAINBOW_CYCLE_MS = 300;  // one full trip around the colors, same as the bot
const unsigned long FLASH_PERIOD_MS = 750;   // two flashes in SIGNAL_MS, same as the bot
const unsigned long FLASH_ON_MS = 400;
LedSignal ledSignal = NO_SIGNAL, queuedSignal = NO_SIGNAL;
unsigned long signalStart = 0;
String lastSent;            // the last message a button press sent, until its echo comes back

void showSignal(LedSignal s) {
    if (ledSignal == NO_SIGNAL) { ledSignal = s; signalStart = millis(); }
    else                        queuedSignal = s;
}

void noteSent(const String& msg) { lastSent = msg; }

// true if msg is one our bot sends: the other list from the one the fake partner is sending
bool isOurBotMessage(const String& msg) {
    const char** list = fakeIsBot2 ? FAKE_BOT1_MESSAGES : FAKE_BOT2_MESSAGES;
    int n = fakeIsBot2 ? 3 : 2;
    for (int i = 0; i < n; i++) if (msg == list[i]) return true;
    return false;
}

void updateLed() {
    if (ledSignal != NO_SIGNAL && millis() - signalStart >= SIGNAL_MS) {
        ledSignal = queuedSignal;
        queuedSignal = NO_SIGNAL;
        signalStart = millis();
    }
    unsigned long t = millis() - signalStart;
    if (ledSignal == RECEIVED) {
        // hue runs 0..65535 once every RAINBOW_CYCLE_MS (uint16_t wraps it around)
        uint16_t hue = (uint16_t)(t * 65536UL / RAINBOW_CYCLE_MS);
        rgb.setPixelColor(0, rgb.gamma32(rgb.ColorHSV(hue, 255, 150)));
    } else if (ledSignal == SENT && t % FLASH_PERIOD_MS < FLASH_ON_MS) {
        rgb.setPixelColor(0, rgb.Color(0, 150, 0));
    } else {
        rgb.setPixelColor(0, 0);
    }
    rgb.show();
}

// prints everything the server sends the TX. If the server relays our own commands
// back, seeing them here confirms the server got them
void onWebSocketMessage(const String& message) {
    Serial.print("[WS] received: ");
    Serial.println(message);

    // the text is in the "echo" field, same as the bot reads it
    String echo = "\"echo\":\"";
    int start = message.indexOf(echo);
    if (start < 0) return;
    start += echo.length();
    int end = message.indexOf("\"", start);
    if (end <= start) return;
    String value = message.substring(start, end);

    if (lastSent.length() > 0 && value == lastSent) {
        Serial.printf("[LED] server echoed our \"%s\": green flashes\n", value.c_str());
        lastSent = "";
        showSignal(SENT);
    } else if (isOurBotMessage(value)) {
        Serial.printf("[LED] our bot's \"%s\" arrived: rainbow\n", value.c_str());
        showSignal(RECEIVED);
    }
}

void setup() {
    Serial.begin(115200);
    rgb.begin();
    rgb.setPixelColor(0, 0);
    rgb.show();
    webSocket.onMessage(onWebSocketMessage);
    webSocket.begin();

    delay(1000);

    //MOTOR PINS configure direction pins to be output
    // pinMode(MOTOR_1_DIR1, OUTPUT);
    // pinMode(MOTOR_1_DIR2, OUTPUT);
    // pinMode(MOTOR_2_DIR1, OUTPUT);
    // pinMode(MOTOR_2_DIR2, OUTPUT);

    //BUTTON PINs for directions
    pinMode(UP_BUTTON, INPUT_PULLUP);
    pinMode(DOWN_BUTTON, INPUT_PULLUP);
    pinMode(RIGHT_BUTTON, INPUT_PULLUP);
    pinMode(LEFT_BUTTON, INPUT_PULLUP);
    pinMode(STOP_BUTTON, INPUT_PULLUP);
    pinMode(CW_BUTTON, INPUT_PULLUP);
    pinMode(CCW_BUTTON, INPUT_PULLUP);
    pinMode(PARTNER_TEST_BUTTON, INPUT_PULLUP);
    pinMode(START_DEMO_BUTTON, INPUT_PULLUP);
    pinMode(SOLO1_BUTTON, INPUT_PULLUP);
    pinMode(SOLO2_BUTTON, INPUT_PULLUP);
    pinMode(DUO1_BUTTON, INPUT_PULLUP);
    pinMode(DUO2_BUTTON, INPUT_PULLUP);
    pinMode(FAKE_PARTNER_BUTTON, INPUT_PULLUP);

    attachInterrupt(digitalPinToInterrupt(UP_BUTTON), handleUpISR, FALLING); //GPIO pin, ISR, event
    attachInterrupt(digitalPinToInterrupt(DOWN_BUTTON), handleDownISR, FALLING); //GPIO pin, ISR, event
    attachInterrupt(digitalPinToInterrupt(RIGHT_BUTTON), handleRightISR, FALLING); //GPIO pin, ISR, event
    attachInterrupt(digitalPinToInterrupt(LEFT_BUTTON), handleLeftISR, FALLING); //GPIO pin, ISR, event
    attachInterrupt(digitalPinToInterrupt(STOP_BUTTON), handleStopISR, FALLING);
    attachInterrupt(digitalPinToInterrupt(CW_BUTTON), handleCWISR, FALLING);
    attachInterrupt(digitalPinToInterrupt(CCW_BUTTON), handleCCWISR, FALLING);
    attachInterrupt(digitalPinToInterrupt(PARTNER_TEST_BUTTON), handlePartnerTestISR, FALLING);
    attachInterrupt(digitalPinToInterrupt(START_DEMO_BUTTON), handleStartDemoISR, FALLING);
    attachInterrupt(digitalPinToInterrupt(SOLO1_BUTTON), handleSolo1ISR, FALLING);
    attachInterrupt(digitalPinToInterrupt(SOLO2_BUTTON), handleSolo2ISR, FALLING);
    attachInterrupt(digitalPinToInterrupt(DUO1_BUTTON), handleDuo1ISR, FALLING);
    attachInterrupt(digitalPinToInterrupt(DUO2_BUTTON), handleDuo2ISR, FALLING);
    attachInterrupt(digitalPinToInterrupt(FAKE_PARTNER_BUTTON), handleFakePartnerISR, FALLING);
    printFakeNext();
}

void loop() {
    //delay(1000);
    webSocket.loop();
    updateLed();

    if (pendingCommand != 0) {
        char command = pendingCommand;
        pendingCommand = 0;

        if (command == FAKE_PARTNER_COMMAND) {
            sendFakePartnerMessage();
            return;
        }

        // starting a duo run: the fake partner plays the other bot, from its first message
        if (command == DUO1_COMMAND || command == DUO2_COMMAND) {
            fakeIsBot2 = (command == DUO1_COMMAND);
            fakeNext = 0;
            printFakeNext();
        }

        // the partner test button sends Indigo's exact command; every other button sends TEAM_TAG + digit
        String myMessage = (command == PARTNER_TEST_COMMAND) ? String(PARTNER_FORWARD)
                                                             : String(TEAM_TAG) + command;
        Serial.printf("[WS] button -> sending \"%s\" ... ", myMessage.c_str());
        if (webSocket.sendText(myMessage)) {
            Serial.println("sent");
            noteSent(myMessage);
        } else {
            Serial.println(webSocket.isAuthenticated() ? "FAILED (send error)" : "NOT sent (not authenticated)");
        }
    }
}

