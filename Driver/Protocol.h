// The whole Xbox 360 wireless protocol, as far as this driver needs it.
//
// macOS only lets other people's drivers use its Xbox support for newer controllers, so
// every packet from the dongle is rewritten as a report from an Xbox Wireless Controller
// (the Xbox One one). The buttons and sticks are the same, only in another order.
//
// Plain C++ with no Apple headers, so Tests/ can run it without a dongle.
#pragma once
#include <stdint.h>
#include <string.h>

namespace x360 {

constexpr uint32_t kPacketSize = 18;    // what we need of a packet from the dongle
constexpr uint32_t kCommandSize = 12;   // every command we send to the dongle
constexpr uint32_t kReportSize = 17;    // what we give to macOS

enum class Event { None, Connected, Disconnected, Input };

// Says what a packet from the dongle is about.
inline Event read(const uint8_t *packet, uint32_t length) {
    if (length < 2) return Event::None;
    if (packet[0] & 0x08) return (packet[1] & 0x80) ? Event::Connected : Event::Disconnected;
    // Input is header 00 01, then a report of type 0 that starts at byte 4.
    bool isInput = packet[1] == 0x01 && length >= kPacketSize && packet[4] == 0x00;
    return isInput ? Event::Input : Event::None;
}

// Rewrites an Event::Input packet for macOS.
//
//   packet from the dongle                           report for macOS
//    6      up, down, left, right,                    0      report number, always 1
//           Start, Back, left click, right click      1-8    sticks, 0...65535, down is positive
//    7      LB, RB, Guide, -, A, B, X, Y              9-12   triggers, 0...1023
//    8-9    triggers, 0...255                        13      D-pad, 1 is up, then clockwise to 8
//   10-17   sticks, -32768...32767, up is positive   14      A, B, -, X, Y, -, LB, RB
//                                                    15      -, -, -, Start, Guide, left click, right click
//                                                    16      Back
inline void translate(uint8_t out[kReportSize], const uint8_t *packet) {
    static const uint8_t kDirections[16] = {0, 1, 5, 0, 7, 8, 6, 7, 3, 2, 4, 3, 0, 1, 5, 0};
    const uint8_t a = packet[6], b = packet[7];

    out[0] = 1;
    for (int i = 0; i < 8; i += 4) {   // left stick, then right stick
        out[1 + i] = packet[10 + i];
        out[2 + i] = packet[11 + i] ^ 0x80;
        out[3 + i] = packet[12 + i] ^ 0xFF;
        out[4 + i] = packet[13 + i] ^ 0x7F;
    }
    for (int i = 0; i < 2; i++) {      // left trigger, then right trigger
        out[9 + 2 * i] = (uint8_t)(packet[8 + i] << 2 | packet[8 + i] >> 6);
        out[10 + 2 * i] = packet[8 + i] >> 6;
    }
    out[13] = kDirections[a & 0x0F];
    out[14] = (uint8_t)((b & 0x30) >> 4 | (b & 0xC0) >> 3 | (b & 0x03) << 6);
    out[15] = (uint8_t)((a & 0x10) >> 1 | (b & 0x04) << 2 | (a & 0xC0) >> 1);
    out[16] = (a & 0x20) >> 5;
}

// Reads a rumble command from a game: 03, -, two motors the 360 controller doesn't have,
// then the left and right motor, 0...100.
inline bool readRumble(const uint8_t *report, uint64_t length, uint8_t *strong, uint8_t *weak) {
    if (length < 6 || report[0] != 0x03) return false;
    *strong = (uint8_t)((report[4] < 100 ? report[4] : 100) * 255 / 100);
    *weak = (uint8_t)((report[5] < 100 ? report[5] : 100) * 255 / 100);
    return true;
}

// Asks the dongle whether a controller is already connected.
inline void askPresence(uint8_t out[kCommandSize]) {
    static const uint8_t command[kCommandSize] = {0x08, 0x00, 0x0F, 0xC0};
    memcpy(out, command, kCommandSize);
}

// Motor speeds: `strong` is the left motor, `weak` the right one.
inline void rumble(uint8_t out[kCommandSize], uint8_t strong, uint8_t weak) {
    const uint8_t command[kCommandSize] = {0x00, 0x01, 0x0F, 0xC0, 0x00, strong, weak};
    memcpy(out, command, kCommandSize);
}

// Ring of light: lights up the quarter for player 0...3.
inline void light(uint8_t out[kCommandSize], uint32_t player) {
    const uint8_t command[kCommandSize] = {0x00, 0x00, 0x08, (uint8_t)(0x46 + player % 4)};
    memcpy(out, command, kCommandSize);
}

}  // namespace x360
