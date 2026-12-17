#pragma once
#include <Arduino.h>
#include <drive.h>
#include <lane.h>
#include <distance.h>
#include <color.h>
#include <runlog.h>

// Solo Track Navigation. BOT1 uses the blue lane, BOT2 uses the red lane.
// NOTE: BOT1/BOT2 here follow the duo spec's picture. The solo spec names them the other way
// (its Bot #1 follows red), so the controller's A button runs BOT2 and B runs BOT1.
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
        step8,   // creep forward, then turn until both sensors are on yellow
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

    void start() {
        runLog().clear();   // each run starts a fresh log
        runLog().add("[SOLO] start as SoloNav::%s (%s lane)",
                     botNumber_ == BOT1 ? "BOT1" : "BOT2", botNumber_ == BOT1 ? "blue" : "red");
        nextStep(step1);
    }

    // call every loop(); returns true when the whole route is finished
    bool update() {
        bool wall = distance_.delta() > wallDelta_;

        switch (currentStep_) {
            case step1:  forward();       if (wall)                        nextStep(step2);  break;
            case step2:  pivotAround();   if (turned(turn180()))           nextStep(step3);  break;
            case step3:  forward();       if (seesLaneAfterYellow())       nextStep(step4);
                                          else if (wall)                   lost("our lane"); break;
            case step4:  if (creepThenPivot(turn90()))                     nextStep(step5);  break;
            case step5:  followLane();    if (wall)                        nextStep(step6);  break;
            case step6:  pivot();         if (turned(turn90()))            nextStep(step7);  break;
            case step7:  forward();       if (seesFor(ColorSensor::YELLOW)) nextStep(step8);
                                          else if (wall)                   lost("yellow");   break;
            case step8:  if (creepThenPivotOnto(turn90(), ColorSensor::YELLOW)) nextStep(step9); break;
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
    bool passedBlack_ = false;    // step 3: true once we have seen the black gap after yellow
    unsigned long blackSince_ = 0; // step 3: when both sensors started reading black (0 = not)
    unsigned long yellowSince_ = 0; // step 3: when both sensors started reading yellow (0 = not)

    Step currentStep_ = step12;
    unsigned long stepStart_ = 0;
    unsigned long seenSince_ = 0;   // when the color we are looking for was first seen (0 = not seen)

    // ---- settings (calibrate on the board) ----
    const int   forwardSpeed_ = 1500;   // counts/s, same as FORWARD
    const int   pivotSpeed_   = 800;    // counts/s, same as PIVOTCW / PIVOTCCW
    const unsigned long creepMs_ = 580;   // TODO calibrate: forward time before turning onto a stripe
    const unsigned long seeMs_   = 60;    // TODO tune: a color must be seen this long to count
    const unsigned long yellowMs_ = 150;  // step 3: both sensors yellow this long = the real yellow lane
    const float wallDelta_       = 0.950f; // distance.delta() above this = wall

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

    // step 3: only accept our lane color after yellow, THEN the black gap after yellow
    // (same check as DuoNav's seesAfterYellowThenBlack).
    // "Yellow" only counts when BOTH sensors read yellow continuously for yellowMs_.
    // One sensor alone isn't enough: on 12/7 the left sensor read the blue lane's edge as yellow
    // for 0.26 s, which restarted the count and the real blue was ignored. Both sensors together:
    // real yellow lane 0.21-0.39 s, red/blue stripe edges at most 0.07 s.
    bool seesLaneAfterYellow() {
        bool onYellow = surface1_ == ColorSensor::YELLOW && surface2_ == ColorSensor::YELLOW;
        if (!onYellow)              yellowSince_ = 0;
        else if (yellowSince_ == 0) yellowSince_ = millis();
        bool realYellow = onYellow && millis() - yellowSince_ >= yellowMs_;

        if (realYellow) {   // on the yellow lane (or back on it): start counting from here
            if (!passedYellow_) runLog().add("[SOLO] passed yellow");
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
                    runLog().add("[SOLO] passed black after yellow");
                }
            } else {
                blackSince_ = 0;
            }
            seenSince_ = 0;
            return false;
        }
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
        passedBlack_ = false;
        blackSince_ = 0;
        yellowSince_ = 0;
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
        runLog().add("[SOLO] step %d  (dist=%.3f)", (int)s + 1, distance_.delta());
    }

    // reached a wall while still looking for a color: we're lost, so stop instead of
    // pushing into the wall forever (the run ends, like finishing)
    void lost(const char* lookingFor) {
        Serial.printf("[SOLO] LOST: hit a wall in step %d before finding %s, stopping\n",
                      (int)currentStep_ + 1, lookingFor);
        runLog().add("[SOLO] LOST: hit a wall in step %d before finding %s, stopping (dist=%.3f)",
                     (int)currentStep_ + 1, lookingFor, distance_.delta());
        nextStep(step12);
    }

    bool turned(unsigned long ms) const { return millis() - stepStart_ >= ms; }

    void forward() { drive_.setWheelSpeeds(forwardSpeed_, forwardSpeed_); }

    bool onLane(ColorSensor::Surface s) const {
        return s == activeLane_ || (activeLane_ == ColorSensor::BLUE && s == ColorSensor::YELLOW);
    }

    void followLane() {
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

    // Same creep, but the turn stops when BOTH sensors are on lane color c (lined up with the lane)
    // instead of after a fixed time (same as DuoNav's creepThenPivotOnto). Limits: c doesn't count
    // before half the normal turn (a sensor may still be on the stripe edge), and the turn stops at
    // 1.5x the normal turn time even without the lane.
    bool creepThenPivotOnto(unsigned long turnMs, ColorSensor::Surface c) {
        if (!turned(creepMs_)) { forward(); return false; }
        pivot();
        unsigned long t = millis() - stepStart_ - creepMs_;   // time spent turning
        if (t < turnMs / 2) return false;
        if (surface1_ == c && surface2_ == c) {
            runLog().add("[SOLO] step %d: both sensors on the lane after %lu ms of turning",
                         (int)currentStep_ + 1, t);
            return true;
        }
        if (t >= turnMs * 3 / 2) {
            runLog().add("[SOLO] step %d: lane not found while turning, stopped at %lu ms",
                         (int)currentStep_ + 1, t);
            return true;
        }
        return false;
    }
};