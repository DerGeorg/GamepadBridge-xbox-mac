/*
 * Copyright (C) 2026 GamepadBridge contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The paddles of an Elite Series 2, from the controller's packets to the
 * report games read. No one here owns that controller, so the packets are
 * built from what SDL, xpad and xone agree on, not recorded.
 *
 *   clang++ -std=c++11 -I src test/elite/main.cpp src/controller/gip.cpp \
 *       src/utils/log.cpp -o /tmp/elite && /tmp/elite
 */

#include "controller/gip.h"
#include "utils/bytes.h"
#include "xbox_bt_profile.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace
{
    int failures = 0;

    void expect(bool ok, const std::string &what)
    {
        printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());

        if (!ok) failures++;
    }

    struct Pad : GipDevice
    {
        Pad() : GipDevice([this](const Bytes &data) {
            sent.assign(data.begin(), data.end());
            return true;
        }) {}

        std::vector<uint8_t> sent;
        int paddles = -1;   // -1: never reported
        int inputs = 0;

        void deviceAnnounced(uint8_t, const AnnounceData *) override {}
        void statusReceived(uint8_t, const StatusData *) override {}
        void guideButtonPressed(const GuideButtonData *) override {}
        void serialNumberReceived(const SerialData *) override {}
        void inputReceived(const InputData *) override { inputs++; }
        void paddlesReceived(uint8_t value) override { paddles = value; }

        void announce(uint16_t productId)
        {
            AnnounceData data = {};
            data.vendorId = 0x045e;
            data.productId = productId;

            Bytes packet = { 0x02, 0x20, 0x01, sizeof(data) };
            packet.append(data);
            handlePacket(packet);
        }

        // A packet with `length` bytes after its header, of which `present`
        // arrived, all 0xff but for the given paddle and profile bytes.
        void receive(uint8_t command, uint8_t length, size_t present,
                     size_t paddleAt, uint8_t bits,
                     size_t profileAt, uint8_t profile)
        {
            Bytes packet(4 + present);
            memset(packet.raw(), 0xff, packet.size());

            packet.raw()[0] = command;
            packet.raw()[1] = 0x00;
            packet.raw()[2] = 0x01;
            packet.raw()[3] = length;

            if (paddleAt < present) packet.raw()[4 + paddleAt] = bits;
            if (profileAt < present) packet.raw()[4 + profileAt] = profile;

            handlePacket(packet);
        }

        using GipDevice::requestExtraInput;
    };
}

int main()
{
    const uint8_t INPUT = 0x20, UNMAPPED = 0x0c;

    struct Format { const char *name; uint8_t command, length; size_t paddles, profile; };

    const Format formats[] = {
        { "firmware 4.x",         INPUT,    34, 14, 15 },
        { "firmware 5.0 to 5.10", INPUT,    46, 18, 19 },
        { "firmware 5.17+",       INPUT,    47, 14, 20 },
        { "separate packet",      UNMAPPED, 17, 14, 15 },
    };

    for (const Format &f : formats)
    {
        printf("%s:\n", f.name);

        bool each = true;

        for (int bits = 0; bits < 16; bits++)
        {
            Pad pad;
            pad.announce(PID_ELITE_SERIES_2);

            // The upper half of the byte is not ours
            pad.receive(f.command, f.length, f.length, f.paddles,
                        uint8_t(0xf0 | bits), f.profile, 0);
            each = each && pad.paddles == bits;
        }

        expect(each, "every combination of the four paddles");

        Pad mapped;
        mapped.announce(PID_ELITE_SERIES_2);
        mapped.receive(f.command, f.length, f.length, f.paddles, 0x0f,
                       f.profile, 2);
        expect(mapped.paddles == 0, "silent in a custom profile");

        Pad other;
        other.announce(0x0b12);
        other.receive(f.command, f.length, f.length, f.paddles, 0x0f,
                      f.profile, 0);
        expect(other.paddles == -1, "ignored from any other controller");

        Pad cut;
        cut.announce(PID_ELITE_SERIES_2);
        cut.receive(f.command, f.length, 14, f.paddles, 0x0f, f.profile, 0);
        expect(cut.paddles == -1, "a packet cut short is not read past its end");
    }

    printf("together:\n");

    Pad pad;
    pad.announce(PID_ELITE_SERIES_2);
    pad.receive(UNMAPPED, 17, 17, 14, 0x05, 15, 0);
    pad.receive(INPUT, 46, 46, 18, 0x00, 19, 0);
    expect(pad.paddles == 0x05 && pad.inputs == 1,
           "once they have their own packet, the input packet has no say");

    pad.requestExtraInput();
    const std::vector<uint8_t> xpad = { 0x4d, 0x10, 0x01, 0x02, 0x07, 0x00 };
    expect(pad.sent == xpad, "the request is the bytes xpad sends");

    GamepadState state;
    state.a = true;
    state.guide = true;
    state.stickLeftX = 1234;
    state.paddles = 0x09;

    const XboxElite2Report report = makeXboxElite2Report(state);
    const XboxBtReport plain = makeXboxBtReport(state);
    const uint8_t *data = reinterpret_cast<const uint8_t *>(&report);

    expect(sizeof(report) == 39 && memcmp(data, &plain, sizeof(plain)) == 0,
           "39 bytes, the first 17 as on every other pad");
    expect(data[17] == 0x09 && data[19] == 0,
           "default profile, and the paddles where macOS and SDL read them");

    printf(failures ? "\n%d failed\n" : "\nall passed\n", failures);

    return failures ? 1 : 0;
}
