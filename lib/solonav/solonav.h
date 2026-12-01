// #pragma once

// #include <pwm.h>
// #include <motor.h>
// #include <drive.h>
// #include <color.h>
// // #define MOTOR_1_PWM    1 //motor 1 is left motor
// // #define MOTOR_2_PWM    2 //motor 2 is right motor

// class SoloNav {
// public:
//     // Pwm motor1_pwm(MOTOR_1_PWM, 0);   // channel 0
//     // Pwm motor2_pwm(MOTOR_2_PWM, 1);   // channel 1
//     // Motor motors(motor1_pwm, motor2_pwm);
//     // Drive drive(motors, leftEnc, rightEnc); 
    
//     enum Bot { BOT1, BOT2 };

//     SoloNav(Motor& motors, ColorSensor::Surface& surface1, ColorSensor::Surface& surface2,
//         Bot botNumber = BOT1)
//     : botNumber_(botNumber), motors_(motors),
//       surface1_(color1), surface2_(color2) {}
    
// private:
//     // Bot botNumber_;
//     void navigate() {
//         // Cross to the other side
//         motors_.moveForward()

//         // Stop when it senses the wall at the top and turn around 

//         // Cross back to find the red lane, 

//         // Follow the red lane until it senses the wall at the right

//         // Turn left and find the yellow lane

//         // Follow the yellow lane until it senses the wall at the left

//         // Turn left and return to the starting position
//     }
// };

// // BOT 1
// // Cross to the other side, 
// // Stop when it senses the wall at the top and turn around 
// // Cross back to find the red lane, 
// // Follow the red lane until it senses the wall at the right
// // Turn left and find the yellow lane
// // Follow the yellow lane until it senses the wall at the left
// // Turn left and return to the starting position

// // BOT 2
// // Cross to the other side 
// // Stop when it senses the wall at the top and turn around 
// // Cross back to find the blue lane
// // Follow the blue lane until it senses the wall at the right
// // Turn right and find the yellow lane
// // Follow the yellow lane until it senses the wall at the left
// // Turn right and return to the starting position


#pragma once
#include <Arduino.h>
#include <drive.h>
#include <lane.h>
#include <distance.h>
#include <color.h>

// Solo Track Navigation. BOT1 uses the blue lane, BOT2 uses the red lane.
// BOT1 turns left for every turn, BOT2 turns right.
//
// Usage:  solo.start();                 once, when the run begins
//         if (solo.update()) { ... }    every loop(); returns true when finished
class SoloNav {
public:
    enum Bot { BOT1, BOT2 };

    enum Step {
        step1,   // drive forward to the wall
        step2,   // turn 180 degrees
        step3,   // drive forward until we find our lane
        step4,   // turn to face along the lane
        step5,   // follow the lane until wall
        step6,   // turn toward the yellow line
        step7,   // drive forward until we find yellow
        step8,   // turn to face along yellow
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
        bool seeLane   = sees(laneColor());
        bool seeYellow = sees(ColorSensor::YELLOW);

        switch (currentStep_) {
            case step1:  forward();      if (wall)      nextStep(step2);  break;
            case step2:  pivot();        if (turned(turn180Ms_)) nextStep(step3);  break;
            case step3:  forward();      if (seeLane)   nextStep(step4);  break;
            case step4:  pivot();        if (turned(turn90Ms_))  nextStep(step5);  break;
            case step5:  followLane();   if (wall)      nextStep(step6);  break;
            case step6:  pivot();        if (turned(turn90Ms_))  nextStep(step7);  break;
            case step7:  forward();      if (seeYellow) nextStep(step8);  break;
            case step8:  pivot();        if (turned(turn90Ms_))  nextStep(step9);  break;
            case step9:  followLane();   if (wall)      nextStep(step10); break;
            case step10: pivot();        if (turned(turn90Ms_))  nextStep(step11); break;
            case step11: forward();      if (wall)      nextStep(step12); break;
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
    ColorSensor::Surface activeLane_ = ColorSensor::BLACK; //just added
    Bot botNumber_;

    Step currentStep_ = step12;
    unsigned long stepStart_ = 0;

    // ---- settings (calibrate on the board) ----
    const int   forwardSpeed_ = 1500;   // counts/s, same as FORWARD
    const int   pivotSpeed_   = 800;    // counts/s, same as PIVOTCW / PIVOTCCW
    const unsigned long turn90Ms_  = 1200;    // TODO calibrate
    const unsigned long turn180Ms_ = 2550;   // TODO calibrate
    const float wallDelta_    = 0.500f; // distance.delta() above this = wall

    ColorSensor::Surface laneColor() const {
        return (botNumber_ == BOT1) ? ColorSensor::BLUE : ColorSensor::RED;
    }

    bool sees(ColorSensor::Surface c) const { return surface1_ == c || surface2_ == c; }

    void nextStep(Step s) {
        currentStep_ = s;
        stepStart_ = millis();
        if (s == step5) {
            // Follow the bot's assigned lane
            activeLane_ = laneColor();
        }
        else if (s == step9) {
            // Both bots follow yellow in the second lane
            activeLane_ = ColorSensor::YELLOW;
        }
        lane_.reset();
    }

    bool turned(unsigned long ms) const { return millis() - stepStart_ >= ms; }

    void forward()    { drive_.setWheelSpeeds(forwardSpeed_, forwardSpeed_); }
    // void followLane() { lane_.update(surface1_, surface2_); }

    void followLane() {
        // Only pass the target color to LaneFollower.
        // All other colors are treated as BLACK.

        ColorSensor::Surface left =
            (surface1_ == activeLane_) ? activeLane_ : ColorSensor::BLACK;

        ColorSensor::Surface right =
            (surface2_ == activeLane_) ? activeLane_ : ColorSensor::BLACK;

        lane_.update(left, right);
    }

    // BOT1 pivots left (CCW), BOT2 pivots right (CW)
    void pivot() {
        if (botNumber_ == BOT1) drive_.setWheelSpeeds(-pivotSpeed_,  pivotSpeed_);
        else                    drive_.setWheelSpeeds( pivotSpeed_, -pivotSpeed_);
    }
};