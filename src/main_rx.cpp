/*
 Junior Design
 Blues Clues
FOR RECEIVING WEBSOCKET STATES
*/
#include <Adafruit_NeoPixel.h>
#include <esp32_secrets.h>
#include <websocket.h>
#include <motor.h>
#include <encoder.h>
#include <drive.h>
#include <lane.h>
#include <distance.h>
#include <color.h>
#include <battery.h>
#include <Preferences.h>   // saves the learned motor speeds in flash across reboots
#include <solonav.h>
#include <duonav.h>

/************************PIN DEFINITIONS***************************************/
#define TEAM_TAG "BLUESCLUES:"
// partner team (Indigo) commands, the exact strings agreed in the shared doc
#define PARTNER_FORWARD "bluesClues-forward"   // Indigo tells us: forward 5 s
#define INDIGO_FORWARD  "indigo-forward"       // we tell Indigo: forward 5 s
// battery monitor: BMS net on the PCB, through a divider
// TODO: set these to the actual resistors on the PCB before powering from the battery
#define BMS_PIN        3
#define BAT_R_TOP      300000.0f   // battery+ to pin, ohms
#define BAT_R_BOTTOM   100000.0f   // pin to GND, ohms

//Distance sensor
#define ADC_PIN 9
#define LED_EN  46

//Color sensors
#define BLINK1_ADC 10
#define BLINK1_R 11
#define BLINK1_G 12
#define BLINK1_B 13
#define BLINK2_ADC 8
#define BLINK2_R 15
#define BLINK2_G 16
#define BLINK2_B 14

//Motors
#define MOTOR_1_PWM    1 //motor 1 is left motor
#define MOTOR_2_PWM    2 //motor 2 is right motor
#define MOTOR_1_DIR1   4
#define MOTOR_1_DIR2   5
#define MOTOR_2_DIR1   6
#define MOTOR_2_DIR2   7
#define LED            38
#define NUM_LEDS       1

//State button
#define BUTTON_PIN     42
/******************************************************************************/

/******************************BATTERY*****************************************/
// battery: every 30 s, if more than half of the readings were below this voltage,
// the battery is low and the LED blinks the current state's color
const float BATTERY_EMPTY_V = 6.5f;
const unsigned long BATTERY_WINDOW_MS = 30000;
Battery battery(BMS_PIN, BAT_R_TOP, BAT_R_BOTTOM);

/****************************DISTANCE SENSOR***********************************/
Distance distance(ADC_PIN, LED_EN); 
// false = ignore the distance sensor (for testing movement while it isn't wired/aimed);
// set back to true so the bot stops for obstacles
const bool DISTANCE_STOP = true;

// The color sensors are read only while lane following (FOLLOW_LANE), or always when
// COLOR_TEST = true (also prints the surfaces). ColorSensor::update() is non-blocking
// (one step every 15 ms, a full set of readings every ~60 ms), so it doesn't slow loop()
const bool COLOR_TEST = false;

// false = turn off the 20x/s drive/battery status line, so websocket prints are easy to read
const bool DRIVE_DEBUG = true;

/****************************COLOR SENSORS*************************************/
ColorSensor color1(BLINK1_ADC, BLINK1_R, BLINK1_G, BLINK1_B); 
ColorSensor color2(BLINK2_ADC, BLINK2_R, BLINK2_G, BLINK2_B);
ColorSensor::Surface surface1;
ColorSensor::Surface surface2; 

/********************************MOTORS****************************************/
Encoder rightEnc(17, 18, true);   // right wheel, flipped so forward counts up A, B
Encoder leftEnc(40, 39);          // left wheel
// fixed-radius turn settings
const float TRACK_WIDTH = 16.0;   // cm, between wheel centres (update when the chassis changes)
const float TURN_RADIUS = 10.0;   // cm, measured to the middle of the bot
const int TURN_SPEED = 2000;      // outer wheel speed, counts/s (sets how fast the turn happens)
const int TURN_INNER = TURN_SPEED * (TURN_RADIUS - TRACK_WIDTH / 2) / (TURN_RADIUS + TRACK_WIDTH / 2);
const bool TIMED_TEST = false;   // true = run the timed encoder test, false = normal remote control
// motor supply: false = L293D motor supply comes from a 5 V regulator (no limit needed)
//               true  = regulator bypassed, L293D gets the battery directly, so duty
//                       is limited to keep the average motor voltage under MOTOR_MAX_V
const bool MOTORS_ON_BATTERY = true;
const float MOTOR_MAX_V = 6.0f;     // Pololu #1520: 4.5 V nominal, 3-6 V recommended
const float L293_DROP_V = 2.0f;     // approximate voltage lost inside the L293D

Pwm motor1_pwm(MOTOR_1_PWM, 0);   // channel 0
Pwm motor2_pwm(MOTOR_2_PWM, 1);   // channel 1
Motor motors(motor1_pwm, motor2_pwm);
Drive drive(motors, leftEnc, rightEnc);   

Preferences prefs;
float savedLeftMax = 0, savedRightMax = 0;

//writes learned speeds to flash, only if they moved more than 2% (saves flash wear)
void saveLearnedSpeeds() {
    float l = drive.leftMaxSpeed(), r = drive.rightMaxSpeed();
    if (fabsf(l - savedLeftMax) < 0.02f * savedLeftMax &&
        fabsf(r - savedRightMax) < 0.02f * savedRightMax) return;
    prefs.putFloat("left", l);
    prefs.putFloat("right", r);
    savedLeftMax = l;
    savedRightMax = r;
    Serial.printf("Saved learned max speeds: L=%.0f R=%.0f\n", l, r);
}

/**************************LANE FOLLOWING**************************************/
LaneFollower lane(drive);     
// SoloNav solo(drive, lane, distance, surface1, surface2, SoloNav::BOT1); //BOT1 starts from blue
SoloNav solo(drive, lane, distance, surface1, surface2, SoloNav::BOT2); //BOT2 starts from red

const char* surfaceName(ColorSensor::Surface s) {
    switch (s) {
        case ColorSensor::RED:    return "RED";
        case ColorSensor::YELLOW: return "YELLOW";
        case ColorSensor::BLUE:   return "BLUE";
        default:                  return "BLACK";
    }
}

/****************************STATE MACHINE*************************************/
volatile bool buttonPressed = false;
volatile unsigned long lastInterruptTime = 0;

enum State {
    FORWARD,        //1
    BACKWARD,       //2
    PIVOTCW,        //3
    PIVOTCCW,       //4
    STOP,           //5
    TURN_RIGHT,     //6
    TURN_LEFT,      //7
    FOLLOW_LANE,    //8
    BLINK,          //9
    FORWARD5,       //10
    SOLO_NAV,       //11
    DUO_NAV,        //12
    NUM_STATES
};

enum Bot {
    BOT1,
    BOT2
};

// Bot currentBot = BOT1;

// State currentState = FORWARD;
// State currentState = TIMED_TEST ? STOP : FORWARD;
// State currentState = STOP;
State currentState = STOP;   // start stopped; controller C/D start duo, BLUESCLUES:0 starts solo (was: SOLO_NAV)
unsigned long stateStart = 0;   // millis() when the current state began
// true only when BLINK was started by the TX start-demo button (BLUESCLUES:9),
// so cycling into BLINK with the onboard button doesn't make Indigo move
bool sendAfterBlink = false;

void IRAM_ATTR handleButtonISR() { //Interrupt Service Routine for pushbutton
  unsigned long now = millis();
  if (now - lastInterruptTime > 200) {  // debounce
    buttonPressed = true;
    lastInterruptTime = now;
  }
}

Adafruit_NeoPixel rgb(NUM_LEDS, LED, NEO_GRB + NEO_KHZ800);

/****************************WEBSOCKET*****************************************/
const char* SERVER_IP = "10.5.9.24";  // IP of server ESP32
const uint16_t SERVER_PORT = 80;
const char* SERVER_PATH = "/ws";
const char* WIFI_SSID = SECRET_SSID;
const char* WIFI_PASSWORD = SECRET_PASS;
const char* CLIENT_ID = "BLUZ12CLUZ34"; //receiver ID

Websocket webSocket(
    WIFI_SSID,
    WIFI_PASSWORD,
    SERVER_IP,
    SERVER_PORT,
    SERVER_PATH,
    CLIENT_ID
);

// duo track with Indigo; the controller's DUO1/DUO2 buttons pick which bot we are
DuoNav duo(drive, lane, distance, surface1, surface2, webSocket, rgb, DuoNav::BOT1);

void onWebSocketMessage(const String& message) {
    Serial.print("[WS] received: ");
    Serial.println(message);

    if(!webSocket.isAuthenticated()) {
        Serial.println("[WS]   ignored: not authenticated yet");
        return;
    }
    {
        String echo = "\"echo\":\""; // "echo:":"
        int echo_ind = message.indexOf(echo); //where "echo":" starts in message

        if(echo_ind < 0) {
          Serial.println("[WS]   no \"echo\" field (server status message), ignored");
        }
        if(echo_ind > 0) {
          int message_open = echo_ind + echo.length(); //opening quote of actual message
          int message_end = message.indexOf("\"", message_open);

          if(message_end > message_open) {
            String value = message.substring(message_open, message_end); //inclusive, uninclusive
            const int taglen = strlen(TEAM_TAG);
            Serial.printf("[WS]   command: \"%s\"\n", value.c_str()); 

            if(value == PARTNER_FORWARD) {
              // from the partner team: drive forward 5 s, then stop (FORWARD5 handles the timing)
            //   rgb.setPixelColor(0, rgb.Color(255, 60, 0));
            //   rgb.setPixelColor(0, rgb.Color(60, 255, 0));
            //   rgb.setPixelColor(0, rgb.Color(0, 255, 60));
              Serial.println("Partner command: forward 5 s");
              currentState = FORWARD5;
            }
            else if(duo.handleMessage(value)) {
              // duo track message from the other bot (handleMessage prints it)
            }
            else if(value.startsWith(TEAM_TAG) && value.length() == taglen + 1) {
              char digit = value[taglen];
              if(digit >= '1' && digit <= '8') { // '1'-'7' moves, '8' FOLLOW_LANE
                State selectedState = static_cast<State>(digit - '1');
                Serial.printf("[WS]   -> state %c\n", digit);
                currentState = selectedState;
              }
              else if(digit == '9') {
                // start demo: blink, then tell Indigo to go forward (sent at the end of BLINK)
                Serial.println("Start demo: blink, then send indigo-forward");
                currentState = BLINK;
                sendAfterBlink = true;
              }
              else if(digit == '0') {
                Serial.println("Start solo navigation");
                currentState = SOLO_NAV;
              }
              else if(digit == 'A' || digit == 'B') {
                // controller SOLO1 / SOLO2 buttons: solo track as Bot #1 (blue lane) / Bot #2 (red lane)
                Serial.printf("Start solo navigation as Bot #%c\n", digit == 'A' ? '1' : '2');
                solo.setBot(digit == 'A' ? SoloNav::BOT1 : SoloNav::BOT2);
                solo.start();   // restarts even if a solo run is already going
                currentState = SOLO_NAV;
              }
              else if(digit == 'C' || digit == 'D') {
                // controller DUO1 / DUO2 buttons: duo track as Bot #1 / Bot #2
                Serial.printf("Start duo navigation as Bot #%c\n", digit == 'C' ? '1' : '2');
                duo.setBot(digit == 'C' ? DuoNav::BOT1 : DuoNav::BOT2);
                duo.start();
                currentState = DUO_NAV;
              }
              else {
                Serial.println("[WS]   unknown digit, ignored");
              }
            }
            else {
              Serial.println("[WS]   not for us, ignored");
            }
          }
        }
    }
}

/*************************************SETUP************************************/
void setup() {
    Serial.begin(115200);
    battery.begin();
    // bench supply, breadboard resistors (redo with the PCB resistors):
    // uncalibrated 8.82 V read vs 9.058 V meter, 7.18 V read vs 7.39 V meter
    // both give meter/read = 1.028, so a plain gain fits, no offset needed
    battery.setCalibration(1.028f);
    distance.begin();
    color1.begin();
    color2.begin();
    leftEnc.begin();
    rightEnc.begin();
    // restore what the bot learned last time it drove (0 = nothing saved yet, keeps default)
    prefs.begin("drive", false);
    drive.setMaxSpeeds(prefs.getFloat("left", 0), prefs.getFloat("right", 0));
    savedLeftMax = drive.leftMaxSpeed();
    savedRightMax = drive.rightMaxSpeed();
    Serial.printf("Loaded max speeds: L=%.0f R=%.0f\n", savedLeftMax, savedRightMax);
    // setup(): replace the two webSocket lines
    if (!TIMED_TEST) {
        webSocket.onMessage(onWebSocketMessage);
        webSocket.begin();
    }
    delay(1000);

    //MOTOR PINS configure direction pins to be output
    pinMode(MOTOR_1_DIR1, OUTPUT);
    pinMode(MOTOR_1_DIR2, OUTPUT);
    pinMode(MOTOR_2_DIR1, OUTPUT);
    pinMode(MOTOR_2_DIR2, OUTPUT);
    motor1_pwm.begin();
    motor2_pwm.begin();
    motors.begin();

    // BUTTON PIN (for arduino state machine)
    pinMode(BUTTON_PIN, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(BUTTON_PIN), handleButtonISR, FALLING); //GPIO pin, ISR, event
    rgb.begin();

    color1.setDuty(105,255,10);
    color2.setDuty(10,255,25);
    color1.setThresholds(0.5f, 0.06f, 0.5f);
    color2.setThresholds(0.5f, 0.20f, 0.5f);
}
    
/************************************LOOP FUNCTION*****************************/
void loop() {
    drive.update(); // every loop()
    distance.update();
    if (COLOR_TEST || currentState == FOLLOW_LANE || currentState == SOLO_NAV || currentState == DUO_NAV) {
        color1.update();
        color2.update();
        surface1 = color1.readSurface();
        surface2 = color2.readSurface();

        static ColorSensor::Surface p1 = ColorSensor::BLACK, p2 = ColorSensor::BLACK;
        if (!COLOR_TEST && (surface1 != p1 || surface2 != p2)) {   // print only on change
            Serial.printf("S1=%s S2=%s\n", surfaceName(surface1), surfaceName(surface2));
            p1 = surface1;
            p2 = surface2;
        }
    }
    battery.update();
    if (MOTORS_ON_BATTERY) {
        // duty x (battery - L293D drop) = average motor voltage, so cap the duty to
        // hit MOTOR_MAX_V. Fresh 9.5 V -> 80%; the cap rises to 100% as the battery drains.
        // No battery reading (USB only): use the fresh-battery cap to be safe
        float available = (battery.present() ? battery.voltage() : 9.6f) - L293_DROP_V;
        drive.setMaxDuty(available > 0 ? 100.0f * MOTOR_MAX_V / available : 100.0f);
    }

    // battery check: a reading every 100 ms, counting how many are below the threshold.
    // At the end of each 30 s window, more than half below = battery low
    static unsigned long lastSample = 0, windowStart = 0;
    static int samples = 0, belowCount = 0;
    static bool batteryLow = false;
    if (millis() - lastSample >= 100) {
        lastSample = millis();
        samples++;
        if (battery.present() && battery.voltage() < BATTERY_EMPTY_V) belowCount++;
    }
    if (millis() - windowStart >= BATTERY_WINDOW_MS) {
        batteryLow = belowCount * 2 > samples;
        Serial.printf("Battery window: %d of %d readings below %.1f V -> %s\n",
                      belowCount, samples, BATTERY_EMPTY_V, batteryLow ? "LOW" : "ok");
        samples = 0;
        belowCount = 0;
        windowStart = millis();
    }

    if (!TIMED_TEST) webSocket.loop();

    if (buttonPressed) {
        buttonPressed = false;
        // advance state machine 
        Serial.println("button pressed");
        currentState = static_cast<State>((currentState + 1) % NUM_STATES);
    }

    if(DISTANCE_STOP && currentState != SOLO_NAV && currentState != DUO_NAV && distance.delta() > 0.500) {
        currentState = STOP;
    }

    if (COLOR_TEST) {
        /**********************COLOR SENSORS DEBUGGING PURPOSES****************/
        Serial.println("Raw Values (color 1):");
        color1.printRaw();
        Serial.println("Raw Values (color 2):");
        color2.printRaw();
        /**********************************************************************/

        Serial.println("Color 1 surface:"); //For debugging purposes
        if (surface1 == color1.RED)         Serial.println("RED");
        else if (surface1 == color1.YELLOW) Serial.println("YELLOW");
        else if (surface1 == color1.BLUE)   Serial.println("BLUE");
        else                                Serial.println("BLACK");

        Serial.println("Color 2 surface:"); //For debugging purposes
        if (surface2 == color2.RED)         Serial.println("RED");
        else if (surface2 == color2.YELLOW) Serial.println("YELLOW");
        else if (surface2 == color2.BLUE)   Serial.println("BLUE");
        else                                Serial.println("BLACK");
    }

    if (COLOR_TEST) delay(150);   // was: delay(100);

    static unsigned long lastPrint = 0;
    if (DRIVE_DEBUG && millis() - lastPrint >= 50) {   // print 20x per second, not thousands
        lastPrint = millis();
        //Serial.printf("A=%d B=%d\n", digitalRead(17), digitalRead(18));
        // Serial.printf("A=%d B=%d\n", digitalRead(39), digitalRead(40));   // prints B's value under "A"
        // Serial.printf("L=%ld R=%ld\n", (long)leftEnc.count(), (long)rightEnc.count());
        // Serial.printf("L=%ld R=%ld  Lspd=%.0f Rspd=%.0f\n",
        //               (long)leftEnc.count(), (long)rightEnc.count(),
        //               drive.leftSpeed(), drive.rightSpeed());
        // target vs measured speed (counts/s) and duty %; duty stuck at 100 = motors maxed out
        Serial.printf("ticks L=%ld R=%ld | L tgt=%d spd=%.0f duty=%.0f | R tgt=%d spd=%.0f duty=%.0f | dist=%.3f | bat=%.2fV %d%%%s max=%.0f | learned L=%.0f R=%.0f\n",
                      (long)leftEnc.count(), (long)rightEnc.count(),
                      drive.leftTarget(), drive.leftSpeed(), drive.leftDuty(),
                      drive.rightTarget(), drive.rightSpeed(), drive.rightDuty(),
                      distance.delta(), battery.voltage(), battery.percent(),
                      batteryLow ? " LOW" : "", drive.maxDuty(),
                      drive.leftMaxSpeed(), drive.rightMaxSpeed());
    }

    static State lastPrinted = NUM_STATES;   // impossible value, so the first pass prints
    if (currentState != lastPrinted) {
        if (currentState == SOLO_NAV) solo.start();
        if (currentState == DUO_NAV) duo.start();
        lastPrinted = currentState;
        stateStart = millis();
        Serial.print("State ");
        Serial.println(currentState + 1);
        if (currentState != BLINK) sendAfterBlink = false;   // blink was cut short, don't send
        if (currentState == STOP) {
            saveLearnedSpeeds();
        }
    }

    if (TIMED_TEST) {
        static unsigned long testStart = millis();   // set on the first pass through loop()
        static int phase = 0;                        // 0 = waiting, 1 = driving, 2 = coasting, 3 = done
        unsigned long t = millis() - testStart;

        if (phase == 0 && t >= 2000) {               // after 2 s: zero counts and go
            leftEnc.reset();
            rightEnc.reset();
            currentState = FORWARD;
            phase = 1;
        } else if (phase == 1 && t >= 5000) {        // after 3 s of driving: stop
            currentState = STOP;
            phase = 2;
        } else if (phase == 2 && t >= 6000) {        // after 1 s of coasting: report
            long l = leftEnc.count();
            long r = rightEnc.count();
            Serial.printf("FINAL  L=%ld  R=%ld  R-L=%ld\n", l, r, r - l);
            phase = 3;
        }
    }

    // **STATE MACHINE**
    switch (currentState) {
    case FORWARD://RED
        // e.g. red FORWARD
        // Serial.println("State 1");
        drive.setWheelSpeeds(1500, 1500);     // was motors.moveForward(100, 100)
        rgb.setPixelColor(0, rgb.Color(150, 0, 0)); 
        break;

    case BACKWARD: //ORANGE
        // e.g. orange BACKWARD
        // Serial.println("State 2");
        drive.setWheelSpeeds(-1500, -1500);   // was motors.moveBackward(100, 100)
        rgb.setPixelColor(0, rgb.Color(255, 60, 0));
        break;

    case PIVOTCW: //YELLOW
        // e.g. yellow PIVOT CW
        // Serial.println("State 3");
        drive.setWheelSpeeds(800, -800);       // was motors.pivotCW(100)
        rgb.setPixelColor(0, rgb.Color(150, 60, 0));
        break;

    case PIVOTCCW: //GREEN
        // e.g. green PIVOT CCW
        // Serial.println("State 4");
        drive.setWheelSpeeds(-800, 800);       // was motors.pivotCCW(100)
        rgb.setPixelColor(0, rgb.Color(0, 150, 0));
        break;

    case STOP: //BLUE
        // e.g. blue STOP 
        // Serial.println("State 5");
        rgb.setPixelColor(0, rgb.Color(0, 0, 150));
        drive.stop();
        lane.reset();
        break;

    case TURN_LEFT: //PURPLE
        // e.g. purple TURN LEFT
        // Serial.println("State 6");
        drive.setWheelSpeeds(TURN_INNER, TURN_SPEED);   // left wheel on the inside of the curve
        rgb.setPixelColor(0, rgb.Color(100, 0, 150));
        break;

    case TURN_RIGHT:
        // e.g. purple TURN RIGHT 
        // Serial.println("State 7");
        drive.setWheelSpeeds(TURN_SPEED, TURN_INNER);   // right wheel on the inside of the curve
        rgb.setPixelColor(0, rgb.Color(150, 150, 150));
        break;

    case BLINK: {
        // white blink, State 9 (start demo is BLUESCLUES:9)
        drive.stop();                                         // don't move while blinking
        bool on = ((millis() - stateStart) / 250) % 2 == 0;   // flips every 250 ms
        rgb.setPixelColor(0, on ? rgb.Color(150, 150, 150) : rgb.Color(0, 0, 0));
        if (millis() - stateStart >= 1500) {   // 3 blinks, then stop
            if (sendAfterBlink) {
                // demo step 3: Bot 1 tells Bot 2 (Indigo) to move forward 5 s
                sendAfterBlink = false;
                bool sent = webSocket.sendText(INDIGO_FORWARD);
                Serial.println(sent ? "Sent indigo-forward" : "indigo-forward NOT sent (not authenticated)");
            }
            currentState = STOP;
        }
        break;
    }

    case FORWARD5:
        // LED off, forward for 5 s, State 10
        drive.setWheelSpeeds(1500, 1500);           // same speed as FORWARD
        rgb.setPixelColor(0, rgb.Color(0, 0, 0));   // LED off while driving
        if (millis() - stateStart >= 5000) currentState = STOP;   // 5 s, then stop
        break;

    case FOLLOW_LANE:
        lane.update(surface1, surface2);
        rgb.setPixelColor(0, rgb.Color(0, 150, 150));
        break;

    case SOLO_NAV:
        rgb.setPixelColor(0, rgb.Color(200, 0, 50));
        if (solo.update()) currentState = STOP;
        break;

    case DUO_NAV:
        // duo sets the LED itself (normal color, or the start / received / home blinks)
        if (duo.update()) currentState = STOP;
        break;

    default:
        // shouldn't happen
        break;
    }

    // enum BOT1_states {
    //     step1, // cross board (drive forward to the wall)
    //     step2, // turn 180 degrees
    //     step3, // drive forward until find our lane
    //     step4, //turn to face along the lane
    //     step5, //follow the lane until wall
    //     step6, //turn toward the yellow line
    //     step7, //drive untill find yellow
    //     step8, //follow yellow until wall
    //     step9, //turn toward start point
    //     step10, //drive back to the wall near the start point
    //     step11 //stop done
    // };

    // BOT1_states currentBot1State = step1;

    // if (currentBot == BOT1) {
    //     switch(currentBot1State) {
    //         case(step1):
    //             while (currentState != STOP) {
    //                 currentState = FORWARD;
    //             }
    //             currentBot1State = step2;
    //             break;
    //         case(step2):
    //             //pivot CW until turned 180 degrees 
    //             if (millis() - stateStart >= 5000) currentState = PIVOTCW;
    //             else currentBot1State = step3;
    //             break;
    //         case(step3):
    //             while (surface1 != color1.RED || surface2 != color2.RED) {
    //                 currentState = FORWARD;
    //             }
    //             currentState = FOLLOW_LANE;
    //             currentBot1State = step4;
    //             break;
    //         case(step4):
    //         default:
    //             break;
    //     } 
    
    // }

    // low battery: the state color blinks (0.5 s on, 0.5 s off) instead of staying solid.
    // The states above only set the color; the LED is drawn once here so nothing mixes
    if (batteryLow && (millis() / 500) % 2) {
        rgb.setPixelColor(0, rgb.Color(0, 0, 0));
    }
    rgb.show();
}