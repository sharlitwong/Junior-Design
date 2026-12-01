#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

namespace PartnerProtocol {
    constexpr int PROTOCOL_VERSION = 1;

    // Identifies if a message is a command or a status update
    enum class MessageType {
        Invalid, 
        Command, 
        Event
    };

    // Commands to send to the other robot
    enum class Command {
        Invalid, 
        MoveForward, 
        Stop
    };

    // Status updates on command progress
    enum class Event {
        Invalid,
        Received,
        Completed,
        Obstacle
    };

    struct PartnerMessage {
        
    }

};