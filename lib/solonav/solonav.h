#pragma once

#include <pwm.h>
#include <motor.h>
#include <drive.h>
#include <color.h>
// #define MOTOR_1_PWM    1 //motor 1 is left motor
// #define MOTOR_2_PWM    2 //motor 2 is right motor

class SoloNav {
public:
    // Pwm motor1_pwm(MOTOR_1_PWM, 0);   // channel 0
    // Pwm motor2_pwm(MOTOR_2_PWM, 1);   // channel 1
    // Motor motors(motor1_pwm, motor2_pwm);
    // Drive drive(motors, leftEnc, rightEnc); 
    
    enum Bot { BOT1, BOT2 };

    SoloNav(Motor& motors, ColorSensor::Surface& surface1, ColorSensor::Surface& surface2,
        Bot botNumber = BOT1)
    : botNumber_(botNumber), motors_(motors),
      surface1_(color1), surface2_(color2) {}
    
private:
    // Bot botNumber_;
    void navigate() {
        // Cross to the other side
        motors_.moveForward()

        // Stop when it senses the wall at the top and turn around 

        // Cross back to find the red lane, 

        // Follow the red lane until it senses the wall at the right

        // Turn left and find the yellow lane

        // Follow the yellow lane until it senses the wall at the left

        // Turn left and return to the starting position
    }
};

// BOT 1
// Cross to the other side, 
// Stop when it senses the wall at the top and turn around 
// Cross back to find the red lane, 
// Follow the red lane until it senses the wall at the right
// Turn left and find the yellow lane
// Follow the yellow lane until it senses the wall at the left
// Turn left and return to the starting position

// BOT 2
// Cross to the other side 
// Stop when it senses the wall at the top and turn around 
// Cross back to find the blue lane
// Follow the blue lane until it senses the wall at the right
// Turn right and find the yellow lane
// Follow the yellow lane until it senses the wall at the left
// Turn right and return to the starting position