// Checks the packet code. No dongle needed: `make test`.
#include <stdio.h>
#include "../Driver/Protocol.h"

using namespace x360;

static int failures = 0;
#define CHECK(condition) \
    do { if (!(condition)) { failures++; printf("FAILED line %d: %s\n", __LINE__, #condition); } } while (0)

static int word(const uint8_t *report, int offset) { return report[offset] | report[offset + 1] << 8; }

// The report macOS gets for one pressed button, stick or trigger.
static const uint8_t *press(int byte, uint8_t value) {
    static uint8_t packet[kPacketSize], report[kReportSize];
    memset(packet, 0, sizeof(packet));
    packet[1] = 0x01;
    packet[byte] = value;
    translate(report, packet);
    return report;
}

int main() {
    // An input packet captured from a real dongle (045e:0719): four sticks slightly off center.
    const uint8_t a[29] = {0x00, 0x01, 0x00, 0xF0, 0x00, 0x13, 0x00, 0x00, 0x00, 0x00,
                           0x2C, 0xE2, 0xEC, 0xFC, 0xB4, 0xEB, 0xCA, 0x05};
    CHECK(read(a, 29) == Event::Input);
    uint8_t report[kReportSize];
    translate(report, a);
    CHECK(report[0] == 1);
    CHECK(word(report, 1) == 32768 + (int16_t)0xE22C);   // right is positive
    CHECK(word(report, 3) == 32767 - (int16_t)0xFCEC);   // down is positive
    CHECK(word(report, 5) == 32768 + (int16_t)0xEBB4);
    CHECK(word(report, 7) == 32767 - 0x05CA);
    for (uint32_t i = 9; i < kReportSize; i++) CHECK(report[i] == 0);

    // Every button lands on its own bit, and only there.
    struct { int byte; uint8_t bit; int outByte; uint8_t outBit; } buttons[] = {
        {6, 0x10, 15, 0x08}, {6, 0x20, 16, 0x01},                         // Start, Back
        {6, 0x40, 15, 0x20}, {6, 0x80, 15, 0x40},                         // stick clicks
        {7, 0x01, 14, 0x40}, {7, 0x02, 14, 0x80}, {7, 0x04, 15, 0x10},    // LB, RB, Guide
        {7, 0x10, 14, 0x01}, {7, 0x20, 14, 0x02},                         // A, B
        {7, 0x40, 14, 0x08}, {7, 0x80, 14, 0x10},                         // X, Y
    };
    for (auto &button : buttons) {
        const uint8_t *out = press(button.byte, button.bit);
        for (int i = 13; i < 17; i++) CHECK(out[i] == (i == button.outByte ? button.outBit : 0));
    }

    // D-pad, clockwise from up.
    const uint8_t directions[] = {0x01, 0x09, 0x08, 0x0A, 0x02, 0x06, 0x04, 0x05};
    for (int i = 0; i < 8; i++) CHECK(press(6, directions[i])[13] == i + 1);

    // Triggers go from 0 to 1023, never backwards.
    CHECK(word(press(8, 0xFF), 9) == 1023 && word(press(8, 0xFF), 11) == 0);
    CHECK(word(press(9, 0xFF), 11) == 1023 && word(press(9, 0xFF), 9) == 0);
    for (int i = 1; i < 256; i++) {
        CHECK(word(press(8, (uint8_t)i), 9) > word(press(8, (uint8_t)(i - 1)), 9));
    }

    // Connect, connect with a headset, disconnect.
    const uint8_t on[] = {0x08, 0x80}, headset[] = {0x08, 0xC0}, off[] = {0x08, 0x00};
    CHECK(read(on, 2) == Event::Connected);
    CHECK(read(headset, 2) == Event::Connected);
    CHECK(read(off, 2) == Event::Disconnected);

    // Packets that are not input: idle slots, and input cut short.
    const uint8_t idle[29] = {0x00, 0x00, 0x00, 0xF0};
    CHECK(read(idle, 29) == Event::None);
    CHECK(read(a, 18) == Event::Input);
    for (uint32_t length = 0; length < 18; length++) CHECK(read(a, length) == Event::None);

    // Commands.
    uint8_t out[kCommandSize];
    const uint8_t ask[kCommandSize] = {0x08, 0x00, 0x0F, 0xC0};
    askPresence(out);
    CHECK(!memcmp(out, ask, kCommandSize));
    const uint8_t shake[kCommandSize] = {0x00, 0x01, 0x0F, 0xC0, 0x00, 0xFF, 0x40};
    rumble(out, 0xFF, 0x40);
    CHECK(!memcmp(out, shake, kCommandSize));
    const uint8_t player1[kCommandSize] = {0x00, 0x00, 0x08, 0x46};
    light(out, 0);
    CHECK(!memcmp(out, player1, kCommandSize));

    // Rumble commands from macOS: 0...100 becomes 0...255.
    uint8_t strong = 0, weak = 0;
    const uint8_t full[] = {0x03, 0x0F, 0, 0, 100, 50, 0x0A, 0, 0};
    CHECK(readRumble(full, 9, &strong, &weak) && strong == 255 && weak == 127);
    const uint8_t stop[] = {0x03, 0xFF, 0, 0, 0, 0, 0, 0, 0};
    CHECK(readRumble(stop, 9, &strong, &weak) && strong == 0 && weak == 0);
    const uint8_t tooMuch[] = {0x03, 0x0F, 0, 0, 255, 255, 0x0A, 0, 0};
    CHECK(readRumble(tooMuch, 9, &strong, &weak) && strong == 255 && weak == 255);
    CHECK(!readRumble(full, 5, &strong, &weak) && !readRumble(a, 29, &strong, &weak));

    if (failures == 0) puts("All protocol tests passed.");
    return failures != 0;
}
