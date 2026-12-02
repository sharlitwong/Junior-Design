/*

Bot #1 will start in the lower left corner and Bot #2 will start in the upper left corner. To signal that you will start or that you receive the message, you can use such as flashing LEDs, displaying a message, or making a noise. Be clear to the customer what this means. 

(A) Bot 1 signals* that it will start. Bot 2 waits (W). Bot 1 moves forward, detects Bot 2, and turns around.

Once Bot 1 has started moving along the blue lane, it posts a “blue lane found" signal to the websocket. This tells Bot 2 that it is safe to start.

(B) Bot 2 signal* that it will start.  Bot 1 proceeds to the start of the yellow lane and waits.   Once bot 2 has started moving along the red lane, it posts a "red lane found" signal to the websocket.   This tells bot 1 that it is safe to proceed along the yellow lane.  Bot 1 sends an acknowledgment signal*, which tells bot 2 that it is safe to continue to the start of the yellow lane.
(C) Bot 1 follows the yellow lane and returns home.   Once home, it signals* it is home and posts a "returned" signal to the websocket.   This tells bot 2 that it is safe to proceed along the yellow lane.
(D) Bot 2 follows the yellow lane and returns home.  Once home, it signals* it is home and posts a "returned" signal to the websocket.  Bot 1 acknowledges the Bot 2 home with a signal*.


Our Bot's signal: Rainbow flashing of colors

Functions to implement:
Waiting for websocket command

*/


#pragma once
#include <Arduino.h>
#include <Adafruit_NeoPixel.h>
#include <drive.h>
#include <lane.h>
#include <distance.h>
#include <encoder.h>
#include <color.h>
#include <websocket.h>

class DuoNav {
    public:
        enum Role { BOT1, BOT2 };

        enum Step {
        IDLE,
        // Bot #1
        B1_SIGNAL_START,   // (A) white blink, standing still
        B1_TO_BOT2,        //     forward until the distance sensor sees Bot #2
        B1_TURN_AROUND,    //     pivot 180
        B1_FIND_BLUE,      //     forward until blue (the first lane)
        B1_FACE_BLUE,      //     turn left onto blue -> post "blue lane found"
        B1_FOLLOW_BLUE,    //     follow blue to the right wall
        B1_TURN_SOUTH,     // (B) turn right, toward yellow
        B1_FIND_YELLOW,    //     forward until yellow
        B1_FACE_YELLOW,    //     turn right onto yellow (now pointing west)
        B1_WAIT_RED,       //     wait for "red lane found" -> green blink + post "ack"
        B1_FOLLOW_YELLOW,  // (C) follow yellow; straight on after it ends, to the left wall
        B1_TURN_HOME,      //     turn left (south)
        B1_DRIVE_HOME,     //     forward to the bottom wall
        B1_SIGNAL_HOME,    //     purple blink + post "returned"
        B1_WAIT_BOT2_HOME, // (D) wait for Bot #2's "returned" -> green blink, done
        // Bot #2 
        B2_WAIT_BLUE,      // (A) wait for "blue lane found"
        B2_SIGNAL_START,   // (B) white blink, standing still
        B2_FIND_RED,       //     forward (south), past blue and yellow, until red
        B2_FACE_RED,       //     turn left onto red -> post "red lane found"
        B2_FOLLOW_RED,     //     follow red to the right wall
        B2_WAIT_ACK,       //     wait for Bot #1's "ack"
        B2_TURN_NORTH,     //     turn left, toward yellow
        B2_FIND_YELLOW,    //     forward until yellow
        B2_FACE_YELLOW,    //     turn left onto yellow (pointing west)
        B2_WAIT_RETURNED,  // (C) wait for Bot #1's "returned"
        B2_FOLLOW_YELLOW,  // (D) follow yellow to the left wall
        B2_TURN_HOME,      //     turn right (north)
        B2_DRIVE_HOME,     //     forward to the top wall
        B2_SIGNAL_HOME,    //     purple blink + post "returned"
        DONE
    };

    // TODO: choose bot 1 functionality or bot 2 functionality
    // Follow partner protocol
    // IMplement waiting function
    // Implement signaling function, which executes upon receipt of a command

    private:   
};

