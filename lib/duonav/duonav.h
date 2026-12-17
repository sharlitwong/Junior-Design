/*

Bot #1 will start in the lower left corner and Bot #2 will start in the upper left corner. To signal that you will start or that you receive the message, you can use such as flashing LEDs, displaying a message, or making a noise. Be clear to the customer what this means.

(A) Bot 1 signals* that it will start. Bot 2 waits (W). Bot 1 moves forward, detects Bot 2, and turns around.

Once Bot 1 has started moving along the blue lane, it posts a “blue lane found" signal to the websocket. This tells Bot 2 that it is safe to start.

(B) Bot 2 signal* that it will start.  Bot 1 proceeds to the start of the yellow lane and waits.   Once bot 2 has started moving along the red lane, it posts a "red lane found" signal to the websocket.   This tells bot 1 that it is safe to proceed along the yellow lane.  Bot 1 sends an acknowledgment signal*, which tells bot 2 that it is safe to continue to the start of the yellow lane.
(C) Bot 1 follows the yellow lane and returns home.   Once home, it signals* it is home and posts a "returned" signal to the websocket.   This tells bot 2 that it is safe to proceed along the yellow lane.
(D) Bot 2 follows the yellow lane and returns home.  Once home, it signals* it is home and posts a "returned" signal to the websocket.  Bot 1 acknowledges the Bot 2 home with a signal*.

*/

#pragma once
#include <Arduino.h>
#include <Adafruit_NeoPixel.h>
#include <drive.h>
#include <lane.h>
#include <distance.h>
#include <color.h>
#include <websocket.h>

// Websocket messages between the two bots.
// TODO: replace with the exact strings agreed with Indigo.
// Each message names the bot that sends it, because the server echoes our own
// messages back to us: Bot #1's "returned" must not look like Bot #2's.
#define DUO_BLUE_FOUND  "bot1-blue-lane-found"   // Bot #1 -> Bot #2: safe to start
#define DUO_RED_FOUND   "bot2-red-lane-found"    // Bot #2 -> Bot #1: safe to follow yellow
#define DUO_ACK         "bot1-ack"               // Bot #1 -> Bot #2: safe to go to the yellow lane
#define DUO_BOT1_HOME   "bot1-returned"          // Bot #1 -> Bot #2: safe to follow yellow
#define DUO_BOT2_HOME   "bot2-returned"          // Bot #2 -> Bot #1: both done

// true = also show the debug LED codes, for tuning runs. false for the demo: only the 5 signals below.
#ifndef DEBUG_LED
#define DEBUG_LED false
#endif

// Duo Track Navigation. We can be either bot; the other one is Indigo's.
// Track: red lane on top, yellow in the middle, blue on the bottom. Both bots start on the left:
// Bot #1 at the bottom facing up, Bot #2 at the top facing down.
// Each bot drives the same route as SoloNav (same turns), plus the waits, signals and messages:
// Bot #1 turns left everywhere except the turn-around; Bot #2 turns right everywhere except the turn-around.
//
// LED during the duo run (5 meanings; every signal lasts 1.5 s):
//   teal              = doing my route (driving, turning, waiting)
//   white             = "I am starting"            (standing still)
//   two green flashes = "my message went out"      (shown when the server echoes our own message
//                                                    back, so it proves the send; the bot keeps driving)
//   fast rainbow      = "I received your message"  (only the other bot's messages, the moment they arrive)
//   purple            = "I am home"                (standing still)
// A slow on/off blink of the whole LED still means low battery (main.cpp).
// DEBUG_LED true adds the tuning codes (find-lane progress, creep, STUCK, lane colors).
//
// Usage:  duo.setBot(DuoNav::BOT1); duo.start();   once, when the run begins
//         if (duo.update()) { ... }                 every loop(); returns true when finished
//         duo.handleMessage(text)                   from onWebSocketMessage, for every command
class DuoNav {
public:
    enum Bot { BOT1, BOT2 };

    enum Step {
        // Bot #1
        B1_SIGNAL_START,     // (A) solid white, standing still
        B1_TO_BOT2,          //     forward (up, over blue, yellow, red) until the distance sensor sees Bot #2
        B1_TURN_AROUND,      //     pivot 180 (right)
        B1_FIND_BLUE,        //     forward (down) until blue, after yellow then black
        B1_FACE_BLUE,        //     creep, turn left onto blue (pointing right) -> post "blue lane found"
        B1_FOLLOW_BLUE,      //     follow blue to the right wall
        B1_TURN_NORTH,       // (B) turn left (up), toward yellow
        B1_FIND_YELLOW,      //     forward until yellow
        B1_FACE_YELLOW,      //     creep, turn left until both sensors are on yellow (pointing left), then wait there
        B1_WAIT_RED,         //     wait for "red lane found" -> post "ack"
        B1_SIGNAL_ACK,       //     stand still while the received rainbow finishes
        B1_FOLLOW_YELLOW,    // (C) follow yellow to the left wall
        B1_TURN_HOME,        //     turn left (down)
        B1_DRIVE_HOME,       //     forward to the bottom wall
        B1_SIGNAL_HOME,      //     solid purple -> post "returned"
        B1_WAIT_BOT2_HOME,   // (D) wait for Bot #2's "returned"
        B1_SIGNAL_BOT2_HOME, //     stand still while the received rainbow finishes, then done
        // Bot #2
        B2_WAIT_BLUE,        // (A) wait for "blue lane found" and its rainbow to finish
        B2_SIGNAL_START,     // (B) solid white, standing still
        B2_TO_WALL,          //     forward (down, over red, yellow, blue) to the bottom wall
        B2_TURN_AROUND,      //     pivot 180 (left)
        B2_FIND_RED,         //     forward (up) until red, after yellow then black
        B2_FACE_RED,         //     creep, turn right until both sensors are on red (pointing right) -> post "red lane found"
        B2_FOLLOW_RED,       //     follow red to the right wall
        B2_WAIT_ACK,         //     wait for Bot #1's "ack"
        B2_SIGNAL_ACK,       //     stand still while the received rainbow finishes
        B2_TURN_SOUTH,       //     turn right (down), toward yellow
        B2_FIND_YELLOW,      //     forward until yellow
        B2_FACE_YELLOW,      //     creep, turn right onto yellow (pointing left)
        B2_WAIT_RETURNED,    // (C) wait for Bot #1's "returned"
        B2_SIGNAL_RETURNED,  //     stand still while the received rainbow finishes
        B2_FOLLOW_YELLOW,    // (D) follow yellow to the left wall
        B2_TURN_HOME,        //     turn right (up)
        B2_DRIVE_HOME,       //     forward to the top wall
        B2_SIGNAL_HOME,      //     solid purple -> post "returned", then done
        STUCK,               // a "find" step hit the wall without finding its color: stopped,
                             // DEBUG_LED: LED holds the find color code (see findColor()); press C/D to restart
        DONE
    };

    // surface1/surface2 are references to main's variables, so they are always up to date
    DuoNav(Drive& drive, LaneFollower& lane, Distance& distance,
           ColorSensor::Surface& surface1, ColorSensor::Surface& surface2,
           Websocket& ws, Adafruit_NeoPixel& rgb, Bot botNumber = BOT1)
    : drive_(drive), lane_(lane), distance_(distance),
      surface1_(surface1), surface2_(surface2), ws_(ws), rgb_(rgb), botNumber_(botNumber) {}

    void setBot(Bot botNumber) { botNumber_ = botNumber; }
    Step step() const { return currentStep_; }

    // IR LED dark (no blinking into the other bot's distance sensor) when:
    //  - Bot #2, until the first message from Bot #1 ("blue lane found"): our blinking gave
    //    Bot #1's distance sensor false walls while it drives toward us.
    //  - either bot, while standing still to wait or signal: no wall check there. On 12/14,
    //    Bot #1 waiting on yellow and Bot #2 turning onto red faced each other and both saw false walls.
    // Turns keep the LED on, so a reading is ready when the next drive step starts.
    bool irQuiet() const {
        if (botNumber_ == BOT2 && currentStep_ != DONE &&
            !(gotBlueFound_ || gotAck_ || gotBot1Home_)) return true;
        switch (currentStep_) {
            case B1_SIGNAL_START: case B1_WAIT_RED: case B1_SIGNAL_ACK: case B1_SIGNAL_HOME:
            case B1_WAIT_BOT2_HOME: case B1_SIGNAL_BOT2_HOME:
            case B2_WAIT_BLUE: case B2_SIGNAL_START: case B2_WAIT_ACK: case B2_SIGNAL_ACK:
            case B2_WAIT_RETURNED: case B2_SIGNAL_RETURNED: case B2_SIGNAL_HOME:
            case STUCK:
                return true;
            default:
                return false;
        }
    }

    void start() {
        gotBlueFound_ = gotRedFound_ = gotAck_ = gotBot1Home_ = gotBot2Home_ = false;
        signal_ = queuedSignal_ = NO_SIGNAL;
        awaitingEcho_ = false;
        nextStep(botNumber_ == BOT1 ? B1_SIGNAL_START : B2_WAIT_BLUE);
    }

    // call from onWebSocketMessage with the command text; returns true if it was a duo message.
    // The server echoes our own messages back to us: those show the "sent" green flashes.
    // The other bot's messages show the rainbow and are remembered, even if they arrive
    // before we start waiting for them.
    bool handleMessage(const String& msg) {
        bool fromBot1 = msg == DUO_BLUE_FOUND || msg == DUO_ACK || msg == DUO_BOT1_HOME;
        bool fromBot2 = msg == DUO_RED_FOUND  || msg == DUO_BOT2_HOME;
        if (!fromBot1 && !fromBot2) return false;

        if (botNumber_ == BOT1 ? fromBot1 : fromBot2) {
            Serial.printf("[DUO] server echoed our \"%s\": sent OK\n", msg.c_str());
            awaitingEcho_ = false;
            showSignal(SENT);
            return true;
        }
        if      (msg == DUO_BLUE_FOUND) gotBlueFound_ = true;
        else if (msg == DUO_RED_FOUND)  gotRedFound_  = true;
        else if (msg == DUO_ACK)        gotAck_       = true;
        else if (msg == DUO_BOT1_HOME)  gotBot1Home_  = true;
        else if (msg == DUO_BOT2_HOME)  gotBot2Home_  = true;
        Serial.printf("[DUO] got \"%s\"\n", msg.c_str());
        showSignal(RECEIVED);
        return true;
    }

    // call every loop(); returns true when the whole route is finished
    bool update() {
        bool wall = distance_.delta() > wallDelta_;
        rgb_.setPixelColor(0, rgb_.Color(0, 100, 150));   // normal duo color; signals override it

        switch (currentStep_) {
            // ---- Bot #1 ----
            case B1_SIGNAL_START:     if (signal(WHITE))                              nextStep(B1_TO_BOT2);        break;
            case B1_TO_BOT2:          forward();      if (wall)                       nextStep(B1_TURN_AROUND);    break;
            case B1_TURN_AROUND:      pivotRight();   if (turned(turn180RightMs_))    nextStep(B1_FIND_BLUE);      break;
            case B1_FIND_BLUE:        forwardFind();  showFindColor();
                                      if (seesAfterYellowThenBlack(ColorSensor::BLUE)) nextStep(B1_FACE_BLUE);
                                      else if (wall && !sees(ColorSensor::BLUE)) stuckAtWall();                                            break;
            case B1_FACE_BLUE:        if (creepThenPivot(LEFT))  { send(DUO_BLUE_FOUND); nextStep(B1_FOLLOW_BLUE); } break;
            case B1_FOLLOW_BLUE:      followLane();   if (wall)                       nextStep(B1_TURN_NORTH);     break;
            case B1_TURN_NORTH:       if (pivot90(LEFT))                              nextStep(B1_FIND_YELLOW);    break;
            case B1_FIND_YELLOW:      forward();      if (seesFor(ColorSensor::YELLOW)) nextStep(B1_FACE_YELLOW);
                                                      else if (wall && !sees(ColorSensor::YELLOW)) stuckAtWall();                    break;
            case B1_FACE_YELLOW:      if (creepThenPivotOnto(LEFT, ColorSensor::YELLOW)) nextStep(B1_WAIT_RED);    break;
            case B1_WAIT_RED:         drive_.stop();  if (gotRedFound_) { send(DUO_ACK); nextStep(B1_SIGNAL_ACK); } break;
            case B1_SIGNAL_ACK:       if (signal(RAINBOW))                            nextStep(B1_FOLLOW_YELLOW);  break;
            case B1_FOLLOW_YELLOW:    followLane();   if (wall)                       nextStep(B1_TURN_HOME);      break;
            case B1_TURN_HOME:        if (pivot90(LEFT))                              nextStep(B1_DRIVE_HOME);     break;
            case B1_DRIVE_HOME:       forward();      if (wall)                       nextStep(B1_SIGNAL_HOME);    break;
            case B1_SIGNAL_HOME:      if (signal(PURPLE)) { send(DUO_BOT1_HOME); nextStep(B1_WAIT_BOT2_HOME); } break;
            case B1_WAIT_BOT2_HOME:   drive_.stop();  if (gotBot2Home_)               nextStep(B1_SIGNAL_BOT2_HOME); break;
            case B1_SIGNAL_BOT2_HOME: if (signal(RAINBOW))                            nextStep(DONE);              break;

            // ---- Bot #2 ----
            case B2_WAIT_BLUE:        drive_.stop();  if (gotBlueFound_ && !receivedShowing()) nextStep(B2_SIGNAL_START); break;   // rainbow first, then white
            case B2_SIGNAL_START:     if (signal(WHITE))                              nextStep(B2_TO_WALL);        break;
            case B2_TO_WALL:          forward();      if (wall)                       nextStep(B2_TURN_AROUND);    break;
            case B2_TURN_AROUND:      pivotLeft();    if (turned(turn180LeftMs_))     nextStep(B2_FIND_RED);       break;
            case B2_FIND_RED:         forwardFind();  showFindColor();
                                      if (seesAfterYellowThenBlack(ColorSensor::RED)) nextStep(B2_FACE_RED);
                                      else if (wall && !sees(ColorSensor::RED)) stuckAtWall();                                            break;
            case B2_FACE_RED:         if (creepThenPivotOnto(RIGHT, ColorSensor::RED)) { send(DUO_RED_FOUND); nextStep(B2_FOLLOW_RED); } break;
            case B2_FOLLOW_RED:       followLane();   if (wall)                       nextStep(B2_WAIT_ACK);       break;
            case B2_WAIT_ACK:         drive_.stop();  if (gotAck_)                    nextStep(B2_SIGNAL_ACK);     break;
            case B2_SIGNAL_ACK:       if (signal(RAINBOW))                            nextStep(B2_TURN_SOUTH);     break;
            case B2_TURN_SOUTH:       if (pivot90(RIGHT))                             nextStep(B2_FIND_YELLOW);    break;
            case B2_FIND_YELLOW:      forward();      if (seesFor(ColorSensor::YELLOW)) nextStep(B2_FACE_YELLOW);
                                                      else if (wall && !sees(ColorSensor::YELLOW)) stuckAtWall();                    break;
            case B2_FACE_YELLOW:      if (creepThenPivotOnto(RIGHT, ColorSensor::YELLOW)) nextStep(B2_WAIT_RETURNED); break;
            case B2_WAIT_RETURNED:    drive_.stop();  if (gotBot1Home_)               nextStep(B2_SIGNAL_RETURNED); break;
            case B2_SIGNAL_RETURNED:  if (signal(RAINBOW))                            nextStep(B2_FOLLOW_YELLOW);  break;
            case B2_FOLLOW_YELLOW:    followLane();   if (wall)                       nextStep(B2_TURN_HOME);      break;
            case B2_TURN_HOME:        if (pivot90(RIGHT))                             nextStep(B2_DRIVE_HOME);     break;
            case B2_DRIVE_HOME:       forward();      if (wall)                       nextStep(B2_SIGNAL_HOME);    break;
            case B2_SIGNAL_HOME:      if (signal(PURPLE)) { send(DUO_BOT2_HOME); nextStep(DONE); }             break;

            case STUCK:               drive_.stop();  if (DEBUG_LED) rgb_.setPixelColor(0, stuckColor_); break;

            case DONE:
            default:
                drive_.stop();
                // stay until our last message's echo is back (or echoWaitMs_ passed) and its flashes are over
                if ((awaitingEcho_ && millis() - sentAt_ < echoWaitMs_) || signal_ != NO_SIGNAL) break;
                return true;
        }
        drawSignal();   // the sent / received signal shows on top of the step's color
        return false;
    }

private:
    enum Dir { LEFT, RIGHT };
    enum SignalColor { WHITE, PURPLE, RAINBOW };
    enum MessageSignal { NO_SIGNAL, SENT, RECEIVED };   // shown on top of whatever the step is doing

    Drive& drive_;
    LaneFollower& lane_;
    Distance& distance_;
    ColorSensor::Surface& surface1_;
    ColorSensor::Surface& surface2_;
    Websocket& ws_;
    Adafruit_NeoPixel& rgb_;
    ColorSensor::Surface activeLane_ = ColorSensor::BLACK;   // color the lane follower is allowed to see
    Bot botNumber_;
    // B1_FIND_BLUE / B2_FIND_RED: the lane only counts after yellow, then black (see seesAfterYellowThenBlack)
    bool passedYellow_ = false;      // true once we have driven onto the yellow stripe
    bool passedBlack_ = false;       // true once we have seen the black gap after yellow
    unsigned long blackSince_ = 0;   // when both sensors started reading black (0 = not black)
    unsigned long yellowSince_ = 0;  // when a sensor started reading yellow (0 = not yellow)
    bool sawLaneBriefly_ = false;    // after the black gap, the lane color showed up but not for seeMs_
    uint32_t stuckColor_ = 0;        // STUCK: the find color code at the moment we hit the wall
    unsigned long creepEnd_ = 0;     // creepThenPivot: when the creep ended and the turn began (0 = still creeping)

    // messages from the other bot (set by handleMessage)
    bool gotBlueFound_ = false, gotRedFound_ = false, gotAck_ = false;
    bool gotBot1Home_ = false, gotBot2Home_ = false;

    // message signals: the one showing now, and one waiting for it to finish
    // (Bot #1 gets "red lane found" and sends "ack" right away: the rainbow, then the green flashes)
    MessageSignal signal_ = NO_SIGNAL, queuedSignal_ = NO_SIGNAL;
    unsigned long signalStart_ = 0;
    bool awaitingEcho_ = false;    // we sent a message and its echo hasn't come back yet
    unsigned long sentAt_ = 0;

    Step currentStep_ = DONE;
    unsigned long stepStart_ = 0;
    unsigned long seenSince_ = 0;   // when the color we are looking for was first seen (0 = not seen)

    // ---- settings: same values as SoloNav (keep them in sync when recalibrating) ----
    const int   forwardSpeed_ = 1500;   // counts/s, same as FORWARD
    const int   pivotSpeed_   = 800;    // counts/s, same as PIVOTCW / PIVOTCCW
    const int   approachSpeed_ = 700;   // counts/s, after the black gap while looking for blue/red (tune)
    const unsigned long creepMs_ = 580;   // forward time before turning onto a stripe
    const unsigned long seeMs_   = 60;    // a color must be seen this long to count
    const unsigned long yellowMs_ = 150;  // finding the lane: yellow must last this long (edge flickers ~0.1 s)
    // yellowOptional note: Bot #1 stops in front of Bot #2, so after its 180 it can already be past
    // yellow; for it, black gap then blue is enough (yellow, if crossed, still restarts the count).
    // Bot #2 turns at the wall and always crosses yellow, so it keeps yellow, black, red: without
    // yellow first, a red misread at yellow's edge made it turn onto yellow (12/14).
    const float wallDelta_       = 0.950f; // distance.delta() above this = wall (or Bot #2)
    const unsigned long turn90LeftMs_   = 1200;
    const unsigned long turn90RightMs_  = 1200;
    const unsigned long turn180LeftMs_  = 2480;   // Bot #2 turn-around
    const unsigned long turn180RightMs_ = 2480;   // Bot #1 turn-around
    const unsigned long signalMs_       = 1500;   // how long each signal shows
    const unsigned long rainbowCycleMs_ = 300;    // RAINBOW: one full trip around the colors
    const unsigned long flashPeriodMs_  = 750;    // SENT: two flashes in signalMs_, each on flashOnMs_
    const unsigned long flashOnMs_      = 400;
    const unsigned long echoWaitMs_     = 1000;   // DONE: how long to wait for our last message's echo

    bool sees(ColorSensor::Surface c) const { return surface1_ == c || surface2_ == c; }

    // coming back after the turn-around: only accept our lane color after yellow, then black, then the lane.
    // On or at the edges of the yellow tape a sensor can briefly misread yellow as blue; those fake
    // readings come before the black gap, so they are ignored. The real lane always comes after it.
    // "Yellow" only counts when seen continuously for yellowMs_: half-on a stripe's edge a sensor
    // can report yellow for ~0.1 s (red's near edge did in a 12/7 solo run, restarting the count so
    // the real red was ignored), while crossing the real yellow lane takes ~0.4 s.
    bool seesAfterYellowThenBlack(ColorSensor::Surface c) {
        bool onYellow = surface1_ == ColorSensor::YELLOW && surface2_ == ColorSensor::YELLOW;   // both sensors (see SoloNav)
        if (!onYellow)              yellowSince_ = 0;
        else if (yellowSince_ == 0) yellowSince_ = millis();
        if (onYellow && millis() - yellowSince_ >= yellowMs_) {   // on the yellow lane (or back on it): start counting from here
            if (!passedYellow_) Serial.println("[DUO] passed yellow");
            passedYellow_ = true;
            passedBlack_ = false;
            blackSince_ = 0;
            seenSince_ = 0;
            return false;
        }
        if (!passedYellow_) { seenSince_ = 0; return false; }

        if (!passedBlack_) {
            // the black gap: both sensors black for seeMs_, so one stray reading doesn't count
            if (surface1_ == ColorSensor::BLACK && surface2_ == ColorSensor::BLACK) {
                if (blackSince_ == 0) blackSince_ = millis();
                if (millis() - blackSince_ >= seeMs_) {
                    passedBlack_ = true;
                    Serial.println("[DUO] passed black after yellow");
                }
            } else {
                blackSince_ = 0;
            }
            seenSince_ = 0;
            return false;
        }
        if (sees(c)) sawLaneBriefly_ = true;
        return seesFor(c);
    }

    // LED code for the "find" steps (shown live while driving, and held in STUCK):
    //   green  = has not seen yellow yet
    //   yellow = crossed yellow, still waiting for the black gap (both sensors black for seeMs_)
    //   white  = passed the black gap, has not seen the lane color yet
    //   red    = saw the lane color, but never for a full seeMs_
    uint32_t findColor() const {
        if (sawLaneBriefly_) return rgb_.Color(150, 0, 0);
        if (passedBlack_)    return rgb_.Color(150, 150, 150);
        if (passedYellow_)   return rgb_.Color(150, 120, 0);
        return rgb_.Color(0, 150, 0);
    }
    void showFindColor() { if (DEBUG_LED) rgb_.setPixelColor(0, findColor()); }

    // a find step reached the wall without finding its color: stop instead of crashing
    void stuckAtWall() {
        stuckColor_ = findColor();   // save it before nextStep clears the flags
        Serial.printf("[DUO] STUCK: step %d hit the wall (yellow=%d black=%d laneBriefly=%d)\n",
                      (int)currentStep_, passedYellow_, passedBlack_, sawLaneBriefly_);
        nextStep(STUCK);
        drive_.stop();
    }

    // true once color c has been seen continuously for seeMs_ (ignores one-sample misreads)
    bool seesFor(ColorSensor::Surface c) {
        if (!sees(c)) { seenSince_ = 0; return false; }
        if (seenSince_ == 0) seenSince_ = millis();
        return millis() - seenSince_ >= seeMs_;
    }

    void nextStep(Step s) {
        currentStep_ = s;
        stepStart_ = millis();
        seenSince_ = 0;
        passedYellow_ = (botNumber_ == BOT1);   // Bot #1 only: yellow optional (see yellowOptional note)
        passedBlack_ = false;
        blackSince_ = 0;
        yellowSince_ = 0;
        sawLaneBriefly_ = false;
        creepEnd_ = 0;
        if (s == B1_FOLLOW_BLUE)                             activeLane_ = ColorSensor::BLUE;
        else if (s == B2_FOLLOW_RED)                            activeLane_ = ColorSensor::RED;
        else if (s == B1_FOLLOW_YELLOW || s == B2_FOLLOW_YELLOW) activeLane_ = ColorSensor::YELLOW;
        lane_.reset();
        Serial.printf("[DUO] step %d\n", (int)s);
    }

    void send(const char* msg) {
        bool sent = ws_.sendText(msg);
        Serial.printf("[DUO] sent \"%s\"%s\n", msg, sent ? "" : "  NOT SENT (not authenticated)");
        if (sent) { awaitingEcho_ = true; sentAt_ = millis(); }   // green flashes when the echo comes back
    }

    // start a message signal now, or after the one showing (only one can wait)
    void showSignal(MessageSignal s) {
        if (signal_ == NO_SIGNAL) { signal_ = s; signalStart_ = millis(); }
        else                      queuedSignal_ = s;
    }

    // draws the message signal over the step's LED color: rainbow = received, two green flashes = sent
    void drawSignal() {
        if (signal_ != NO_SIGNAL && millis() - signalStart_ >= signalMs_) {
            signal_ = queuedSignal_;
            queuedSignal_ = NO_SIGNAL;
            signalStart_ = millis();
        }
        unsigned long t = millis() - signalStart_;
        if (signal_ == RECEIVED) {
            // hue runs 0..65535 once every rainbowCycleMs_ (uint16_t wraps it around)
            uint16_t hue = (uint16_t)(t * 65536UL / rainbowCycleMs_);
            rgb_.setPixelColor(0, rgb_.gamma32(rgb_.ColorHSV(hue, 255, 150)));
        } else if (signal_ == SENT) {
            bool on = t % flashPeriodMs_ < flashOnMs_;
            rgb_.setPixelColor(0, on ? rgb_.Color(0, 150, 0) : rgb_.Color(0, 0, 0));
        }
    }
    bool receivedShowing() const { return signal_ == RECEIVED || queuedSignal_ == RECEIVED; }

    bool turned(unsigned long ms) const { return millis() - stepStart_ >= ms; }

    void forward() { drive_.setWheelSpeeds(forwardSpeed_, forwardSpeed_); }

    // B1_FIND_BLUE / B2_FIND_RED: full speed until the black gap after yellow, then slow, because
    // the lane is next. The sensors give a new reading only every ~60 ms, so at full speed the bot
    // can cross the whole stripe before the color has been seen for seeMs_.
    void forwardFind() {
        int s = passedBlack_ ? approachSpeed_ : forwardSpeed_;
        drive_.setWheelSpeeds(s, s);
    }

    bool onLane(ColorSensor::Surface s) const {
        return s == activeLane_ || (activeLane_ == ColorSensor::BLUE && s == ColorSensor::YELLOW);
    }

    void followLane() {
        // DEBUG_LED: LED = the lane color while following (red / blue / yellow), so a test run shows this step
        if (DEBUG_LED)
            rgb_.setPixelColor(0, activeLane_ == ColorSensor::RED  ? rgb_.Color(150, 0, 0)
                                : activeLane_ == ColorSensor::BLUE ? rgb_.Color(0, 0, 150)
                                :                                    rgb_.Color(150, 120, 0));
        // Only pass the target color to LaneFollower.
        // All other colors are treated as BLACK.
        // Exception: on the blue lane, YELLOW also counts. The left sensor (S1) often reads blue
        // as yellow (12/7 run: 3 s straight of "yellow" while sitting on blue, so the bot drove
        // blind). Plain FOLLOW_LANE mode counts any non-black, which is why it follows blue fine.
        ColorSensor::Surface left  = onLane(surface1_) ? activeLane_ : ColorSensor::BLACK;
        ColorSensor::Surface right = onLane(surface2_) ? activeLane_ : ColorSensor::BLACK;

        lane_.update(left, right);
    }

    void pivotLeft()  { drive_.setWheelSpeeds(-pivotSpeed_,  pivotSpeed_); }   // CCW
    void pivotRight() { drive_.setWheelSpeeds( pivotSpeed_, -pivotSpeed_); }   // CW
    void pivot(Dir d) { if (d == LEFT) pivotLeft(); else pivotRight(); }
    unsigned long turn90(Dir d) const { return d == LEFT ? turn90LeftMs_ : turn90RightMs_; }

    // pivot 90 degrees in place; true when done
    bool pivot90(Dir d) {
        pivot(d);
        return turned(turn90(d));
    }
    // drive forward creepMs_ so the wheels are over the stripe, then pivot 90; true when done
    // The creep stops early if the wall is close (on the left side red is near the top wall,
    // so a full creep can run into it). DEBUG_LED: LED is orange during the creep.
    bool creepThenPivot(Dir d) {
        if (creepEnd_ == 0) {
            if (DEBUG_LED) rgb_.setPixelColor(0, rgb_.Color(150, 40, 0));
            forward();
            bool wall = distance_.delta() > wallDelta_;
            if (turned(creepMs_) || wall) {
                if (wall) Serial.printf("[DUO] step %d: wall during creep, turning early\n", (int)currentStep_);
                creepEnd_ = millis();
            }
            return false;
        }
        pivot(d);
        return millis() - creepEnd_ >= turn90(d);
    }

    // Same creep, but the turn stops when BOTH sensors are on lane color c (lined up with the lane)
    // instead of after a fixed time. Limits: the lane color doesn't count before half the normal 90 turn
    // (a sensor may still be on the stripe edge), and the turn stops at 1.5x the normal 90 time
    // even without the lane.
    bool creepThenPivotOnto(Dir d, ColorSensor::Surface c) {
        if (creepEnd_ == 0) return creepThenPivot(d);   // the creep part (ends by setting creepEnd_)
        pivot(d);
        unsigned long t = millis() - creepEnd_;
        if (t < turn90(d) / 2) return false;
        if (surface1_ == c && surface2_ == c) {
            Serial.printf("[DUO] step %d: both sensors on the lane after %lu ms of turning\n", (int)currentStep_, t);
            return true;
        }
        if (t >= turn90(d) * 3 / 2) {
            Serial.printf("[DUO] step %d: lane not found while turning, stopped at %lu ms\n", (int)currentStep_, t);
            return true;
        }
        return false;
    }

    // stand still and show the signal color solid; true when finished.
    // RAINBOW: the received rainbow started when the message arrived (drawSignal), so just stand
    // still until it ends. If the message came early, it already ended and we go on at once.
    bool signal(SignalColor c) {
        drive_.stop();
        if (c == RAINBOW) return !receivedShowing();
        uint32_t color = (c == WHITE) ? rgb_.Color(150, 150, 150)
                       :                rgb_.Color(100, 0, 150);
        rgb_.setPixelColor(0, color);   // solid: blinking is reserved for low battery
        return turned(signalMs_);
    }
};
