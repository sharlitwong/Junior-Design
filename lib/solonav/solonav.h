#pragma once
#include <Arduino.h>
#include <drive.h>
#include <lane.h>
#include <distance.h>
#include <color.h>

// Solo Track Navigation. BOT1 uses the blue lane, BOT2 uses the red lane.
// BOT1 turns left for every turn except the turn-around (step 2), which goes right.
// BOT2 turns right for every turn except the turn-around (step 2), which goes left.
//
// Usage:  solo.start();                 once, when the run begins
//         if (solo.update()) { ... }    every loop(); returns true when finished
class SoloNav {
public:
    enum Bot { BOT1, BOT2 };

    enum Step {
        step1,   // drive forward to the wall
        step2,   // turn 180 degrees (opposite direction of the other turns)
        step3,   // drive forward until we find our lane
        step4,   // creep forward, then turn to face along the lane
        step5,   // follow the lane until wall
        step6,   // turn toward the yellow line
        step7,   // drive forward until we find yellow
        step8,   // creep forward, then turn to face along yellow
        step9,   // follow yellow until wall
        step10,  // turn toward start point
        step11,  // drive back to the wall near the start point
        step12   // done
    };

    // surface1/surface2 are references to main's variables, so they are always up to date
    SoloNav(Drive& drive, LaneFollower& lane, Distance& distance,
            ColorSensor::Surface& surface1, ColorSensor::Surface& surface2,
            Bot botNumber = BOT1)
    : drive_(drive), lane_(lane), distance_(distance),
      surface1_(surface1), surface2_(surface2), botNumber_(botNumber) {}

    void setBot(Bot botNumber) { botNumber_ = botNumber; }
    Step step() const { return currentStep_; }

    void start() { nextStep(step1); }

    // call every loop(); returns true when the whole route is finished
    bool update() {
        bool wall = distance_.delta() > wallDelta_;

        switch (currentStep_) {
            case step1:  forward();       if (wall)                        nextStep(step2);  break;
            case step2:  pivotAround();   if (turned(turn180()))           nextStep(step3);  break;
            case step3:  forward();       if (seesLaneAfterYellow())       nextStep(step4);  break;
            case step4:  if (creepThenPivot(turn90()))                     nextStep(step5);  break;
            case step5:  followLane();    if (wall)                        nextStep(step6);  break;
            case step6:  pivot();         if (turned(turn90()))            nextStep(step7);  break;
            case step7:  forward();       if (seesFor(ColorSensor::YELLOW)) nextStep(step8); break;
            case step8:  if (creepThenPivot(turn90()))                     nextStep(step9);  break;
            case step9:  followLane();    if (wall)                        nextStep(step10); break;
            case step10: pivot();         if (turned(turn90()))            nextStep(step11); break;
            case step11: forward();       if (wall)                        nextStep(step12); break;
            case step12:
            default:
                drive_.stop();
                return true;
        }
        return false;
    }

private:
    Drive& drive_;
    LaneFollower& lane_;
    Distance& distance_;
    ColorSensor::Surface& surface1_;
    ColorSensor::Surface& surface2_;
    ColorSensor::Surface activeLane_ = ColorSensor::BLACK;   // color the lane follower is allowed to see
    Bot botNumber_;
    bool passedYellow_ = false;   // step 3: true once we have driven over the yellow stripe

    Step currentStep_ = step12;
    unsigned long stepStart_ = 0;
    unsigned long seenSince_ = 0;   // when the color we are looking for was first seen (0 = not seen)

    // ---- settings (calibrate on the board) ----
    const int   forwardSpeed_ = 1500;   // counts/s, same as FORWARD
    const int   pivotSpeed_   = 800;    // counts/s, same as PIVOTCW / PIVOTCCW
    const unsigned long creepMs_ = 580;   // TODO calibrate: forward time before turning onto a stripe
    const unsigned long seeMs_   = 60;    // TODO tune: a color must be seen this long to count
    const float wallDelta_       = 0.500f; // distance.delta() above this = wall

    // turn times, named by the direction of the turn (BOT1 pivots left, BOT2 pivots right,
    // except the turn-around which goes the other way)
    const unsigned long turn90LeftMs_   = 1200;   // BOT1 steps 4, 6, 8, 10   TODO tune
    const unsigned long turn90RightMs_  = 1200;   // BOT2 steps 4, 6, 8, 10
    const unsigned long turn180LeftMs_  = 2480;   // BOT2 step 2 (turns left)
    const unsigned long turn180RightMs_ = 2480;   // BOT1 step 2 (turns right) TODO tune

    unsigned long turn90()  const { return botNumber_ == BOT1 ? turn90LeftMs_   : turn90RightMs_; }
    unsigned long turn180() const { return botNumber_ == BOT1 ? turn180RightMs_ : turn180LeftMs_; }

    ColorSensor::Surface laneColor() const {
        return (botNumber_ == BOT1) ? ColorSensor::BLUE : ColorSensor::RED;
    }

    bool sees(ColorSensor::Surface c) const { return surface1_ == c || surface2_ == c; }

    // step 3: only accept our lane color after we have crossed yellow
    bool seesLaneAfterYellow() {
        if (sees(ColorSensor::YELLOW)) passedYellow_ = true;
        if (!passedYellow_ || sees(ColorSensor::YELLOW)) { seenSince_ = 0; return false; }
        return seesFor(laneColor());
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
        passedYellow_ = false;
        if (s == step5) {
            // Follow the bot's assigned lane
            activeLane_ = laneColor();
        }
        else if (s == step9) {
            // Both bots follow yellow in the second lane
            activeLane_ = ColorSensor::YELLOW;
        }
        lane_.reset();
        Serial.printf("[SOLO] step %d\n", (int)s + 1);
    }

    bool turned(unsigned long ms) const { return millis() - stepStart_ >= ms; }

    void forward() { drive_.setWheelSpeeds(forwardSpeed_, forwardSpeed_); }

    void followLane() {
        // Only pass the target color to LaneFollower.
        // All other colors are treated as BLACK.
        ColorSensor::Surface left =
            (surface1_ == activeLane_) ? activeLane_ : ColorSensor::BLACK;

        ColorSensor::Surface right =
            (surface2_ == activeLane_) ? activeLane_ : ColorSensor::BLACK;

        lane_.update(left, right);
    }

    void pivotLeft()  { drive_.setWheelSpeeds(-pivotSpeed_,  pivotSpeed_); }   // CCW
    void pivotRight() { drive_.setWheelSpeeds( pivotSpeed_, -pivotSpeed_); }   // CW

    // BOT1 pivots left, BOT2 pivots right (steps 4, 6, 8, 10)
    void pivot()       { if (botNumber_ == BOT1) pivotLeft();  else pivotRight(); }
    // the turn-around (step 2) goes the other way
    void pivotAround() { if (botNumber_ == BOT1) pivotRight(); else pivotLeft();  }

    // drive forward creepMs_ so the wheels are over the stripe, then pivot; true when done
    bool creepThenPivot(unsigned long turnMs) {
        if (!turned(creepMs_)) forward();
        else                   pivot();
        return turned(creepMs_ + turnMs);
    }
};