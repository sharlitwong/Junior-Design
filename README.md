# Blue's Clues: EE31 Junior Design

Firmware for **Blue's Clues**, a two-wheeled ESP32-S3 robot built for EE31 Junior Design at Tufts University (Professor Lidia Al-Zogbi). The bot follows colored lanes on a track, detects walls and other bots with an IR distance sensor, and talks to a controller and a partner team's bot over a WebSocket server.

Team: Rakshi Rangaprasad, Phuong Dao, Charlotte Wong, Vaughan Ingram

See the **EE31 User Manual** for schematics, the full parts list and cost, pictures, and track photos.

---

## What it does

- **Remote control:** a breadboard controller (a second ESP32 with pushbuttons) sends drive commands over WebSockets.
- **Solo navigation:** the bot runs the solo track on its own, finding and following the red or blue lane, then the yellow lane, and returning home.
- **Duo navigation:** two bots share the track and take turns. They tell each other when it's safe to go by posting messages to the WebSocket server.
- **Partner demo:** the bot reacts to the partner team's command, and can send one to their bot.
- **Battery monitoring:** the onboard LED blinks when the 9 V battery is low.

## Hardware

| Part | Notes |
|---|---|
| ESP32-S3 DevKitC-1 (N32R16V) | Main controller, on a custom PCB |
| L293D dual H-bridge | Drives both motors |
| 2× Pololu 120:1 mini plastic gearmotors + magnetic encoders | Speed control holds each wheel at a target encoder rate |
| 2× color sensors (TEPT4400 phototransistors + red/blue/green LEDs) | Under the bot, one on each side of the lane |
| IR distance sensor (IR LED + TEFD4300 photodiode) | Front of the bot, in a 3D-printed enclosure |
| 2× L7805 regulators | One for the motors, one for the ESP32 |
| 9 V Li-ion battery | Voltage read through a divider on GPIO 3 |

The chassis is laser-cut acrylic designed in Onshape, with 3D-printed sensor enclosures.

## Repository layout

```
src/
  main_rx.*      robot firmware
  main_tx.*      controller firmware
  websockets.txt early WebSocket test sketch (not built)
lib/
  battery/       battery voltage reading and low-battery detection
  color/         lane color sensing (black, red, blue, yellow)
  distance/      IR distance sensor (wall / bot detection)
  drive/         per-wheel speed control using the encoders
  encoder/       quadrature encoder reading
  lane_following/ two-sensor lane follower
  motor/         motor direction and PWM
  pwm/           PWM helper
  websocket/     WebSocket client wrapper
  solonav/       solo track state machine
  duonav/        duo track state machine and bot-to-bot messages
  runlog/        in-RAM run log, readable after a run over USB
  partner protocol/ messages agreed with the partner team
include/
  esp32_secrets.h Wi-Fi network name and password
boards/
  esp32s3_n32r16v.json custom board definition (32 MB flash, 16 MB PSRAM)
```

## Building and flashing

This is a [PlatformIO](https://platformio.org/) project (environment `esp32s3_n32r16v`). Dependencies (Adafruit NeoPixel, WebSockets) install automatically.

PlatformIO builds every `.cpp` file in `src/`, so **only one of the two main files can be a `.cpp` at a time**. The other is parked as `.txt`:

| To flash | Rename to |
|---|---|
| The robot | `src/main_rx.cpp` and `src/main_tx.txt` |
| The controller | `src/main_tx.cpp` and `src/main_rx.txt` |

Then build, upload, and open the serial monitor:

```
pio run -t upload
pio device monitor
```

If PlatformIO doesn't recognize the board, copy `boards/esp32s3_n32r16v.json` into `~/.platformio/platforms/espressif32/boards/`.

Wi-Fi settings are in `include/esp32_secrets.h`. The server address (`SERVER_IP`) and client ID (`CLIENT_ID`) are at the top of each main file.

## Running the bot

1. Plug the battery into the bot (the connector only fits one way).
2. Wait for the ESP32's small red LED, then the onboard RGB LED turns solid dark blue. If the blue LED is blinking, the battery is low: charge or replace it.
3. Place the bot at its starting spot for the run (see the track photos in the user manual).
4. Power the controller over micro USB and wait for its red LED.
5. Press a run button on the controller. When the run is finished, the LED returns to dark blue.

### Controller buttons

Each button connects its GPIO to GND (internal pull-up, triggers on press).

| Button | GPIO | Sends |
|---|---|---|
| Forward | 42 | `BLUESCLUES:1` |
| Backward | 41 | `BLUESCLUES:2` |
| Rotate clockwise | 4 | `BLUESCLUES:3` |
| Rotate counter-clockwise | 5 | `BLUESCLUES:4` |
| Stop | 40 | `BLUESCLUES:5` |
| Turn right | 2 | `BLUESCLUES:6` |
| Turn left | 1 | `BLUESCLUES:7` |
| Start partner demo | 21 | `BLUESCLUES:9` |
| Partner test (stands in for the partner's forward command) | 39 | the partner's command |
| Solo, Bot #1 (red lane) | 6 | `BLUESCLUES:A` |
| Solo, Bot #2 (blue lane) | 17 | `BLUESCLUES:B` |
| Duo, Bot #1 | 15 | `BLUESCLUES:C` |
| Duo, Bot #2 | 16 | `BLUESCLUES:D` |
| Fake partner (sends the other duo bot's next message) | 18 | next duo message |

The same `BLUESCLUES:` commands can be sent to the server from any WebSocket client. The bot ignores everything else, so these strings act as its password (see "Bot Security Against Hacking" in the manual).

**Note on solo bot numbers:** the solo spec and the duo spec number the bots oppositely. The `A`/`B` buttons follow the solo spec (`A` = red lane), so `A` runs `SoloNav::BOT2` and `B` runs `SoloNav::BOT1` in code.

### Testing duo without a partner

Press **Duo, Bot #1** or **Duo, Bot #2**, then press **Fake partner** each time the bot is waiting for the other bot. It sends the other bot's messages in order.

## Duo navigation

The two bots coordinate with these WebSocket messages ([lib/duonav/duonav.h](lib/duonav/duonav.h)):

| Message | From → to | Meaning |
|---|---|---|
| `bot1-blue-lane-found` | Bot #1 → Bot #2 | Bot #1 has turned onto blue: Bot #2 may start |
| `bot2-red-lane-found` | Bot #2 → Bot #1 | Bot #2 has turned onto red: Bot #1 may follow yellow |
| `bot1-ack` | Bot #1 → Bot #2 | Bot #2 may go to the yellow lane |
| `bot1-returned` | Bot #1 → Bot #2 | Bot #1 is home: Bot #2 may follow yellow |
| `bot2-returned` | Bot #2 → Bot #1 | Bot #2 is home: both done |

Each message names its sender because the server echoes every message back to everyone, including the bot that sent it.

**LED signals during a duo run:**

| LED | Meaning |
|---|---|
| Teal | Driving its route |
| White (1.5 s) | About to start |
| Two green flashes | Its message went out (the server echoed it back) |
| Rainbow (1.5 s) | Got the other bot's message |
| Purple (1.5 s) | Home |
| Blinking | Low battery |

To keep the two bots' IR sensors from seeing each other as walls, a bot turns its IR LED off while it waits or signals, and Bot #2 keeps it off until Bot #1's first message. A wall only counts after two high readings in a row.

## Serial monitor commands

At 115200 baud, type a letter and press Enter:

| Key | Does |
|---|---|
| `d` | Print the run log (kept in RAM, so you can drive unplugged and read it afterward; lost on reset or power-off) |
| `c` | Toggle printing both color sensors 5 times a second |
| `r` | Reset the learned wheel speeds |

Opening the serial monitor does not reset the board, so the run log survives plugging the cable back in.

## Tuning

| What | Where |
|---|---|
| Wall / bot stop distance (`wallDelta_`, bigger = closer) | `lib/duonav/duonav.h`, `lib/solonav/solonav.h` |
| Remote-control stop distance | `DISTANCE_STOP` check in `main_rx` |
| Turn times (`turn90…Ms_`, `turn180…Ms_`) | `lib/duonav/duonav.h`, `lib/solonav/solonav.h` |
| Color thresholds | `color1.setThresholds` / `color2.setThresholds` in `main_rx` setup |
| Battery calibration gain | `battery` setup in `main_rx` |
| Debug LED codes (find-lane progress, stuck) | `DEBUG_LED` in `lib/duonav/duonav.h` |
