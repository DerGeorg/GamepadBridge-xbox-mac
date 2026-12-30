/*
 * Copyright (C) 2026 GamepadBridge contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The real Xbox Wireless Controller's Bluetooth HID profile (045e:0b13).
 *
 * Why a copy of the real controller's descriptor instead of our own tidy one:
 * macOS recognises this vendor/product pair and then parses its reports as an
 * Xbox pad. A structurally different report is not rejected with an error —
 * it is silently dropped, which looks exactly like a controller that sends
 * nothing.
 *
 * The descriptor is the one dumped from a physical Xbox Series X|S controller
 * (283 bytes; xpadneo, docs/descriptors/xbxs.md), byte for byte. Up to 1.2.2
 * this was a different one, with 12 buttons instead of 15 — see XboxBtButton
 * for what that cost.
 */

#pragma once

#include "output.h"
#include "../driverkit/shared/gamepad_report.h"

#include <stdint.h>
#include <string.h>

#include <algorithm>
#include <vector>

static const uint8_t kXboxBtReportDescriptor[] =
{
    0x05, 0x01, 0x09, 0x05, 0xa1, 0x01, 0x85, 0x01, 0x09, 0x01,
    0xa1, 0x00, 0x09, 0x30, 0x09, 0x31, 0x15, 0x00, 0x27, 0xff,
    0xff, 0x00, 0x00, 0x95, 0x02, 0x75, 0x10, 0x81, 0x02, 0xc0,
    0x09, 0x01, 0xa1, 0x00, 0x09, 0x32, 0x09, 0x35, 0x15, 0x00,
    0x27, 0xff, 0xff, 0x00, 0x00, 0x95, 0x02, 0x75, 0x10, 0x81,
    0x02, 0xc0, 0x05, 0x02, 0x09, 0xc5, 0x15, 0x00, 0x26, 0xff,
    0x03, 0x95, 0x01, 0x75, 0x0a, 0x81, 0x02, 0x15, 0x00, 0x25,
    0x00, 0x75, 0x06, 0x95, 0x01, 0x81, 0x03, 0x05, 0x02, 0x09,
    0xc4, 0x15, 0x00, 0x26, 0xff, 0x03, 0x95, 0x01, 0x75, 0x0a,
    0x81, 0x02, 0x15, 0x00, 0x25, 0x00, 0x75, 0x06, 0x95, 0x01,
    0x81, 0x03, 0x05, 0x01, 0x09, 0x39, 0x15, 0x01, 0x25, 0x08,
    0x35, 0x00, 0x46, 0x3b, 0x01, 0x66, 0x14, 0x00, 0x75, 0x04,
    0x95, 0x01, 0x81, 0x42, 0x75, 0x04, 0x95, 0x01, 0x15, 0x00,
    0x25, 0x00, 0x35, 0x00, 0x45, 0x00, 0x65, 0x00, 0x81, 0x03,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x0f, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x0f, 0x81, 0x02, 0x15, 0x00, 0x25, 0x00,
    0x75, 0x01, 0x95, 0x01, 0x81, 0x03, 0x05, 0x0c, 0x0a, 0xb2,
    0x00, 0x15, 0x00, 0x25, 0x01, 0x95, 0x01, 0x75, 0x01, 0x81,
    0x02, 0x15, 0x00, 0x25, 0x00, 0x75, 0x07, 0x95, 0x01, 0x81,
    0x03, 0x05, 0x0f, 0x09, 0x21, 0x85, 0x03, 0xa1, 0x02, 0x09,
    0x97, 0x15, 0x00, 0x25, 0x01, 0x75, 0x04, 0x95, 0x01, 0x91,
    0x02, 0x15, 0x00, 0x25, 0x00, 0x75, 0x04, 0x95, 0x01, 0x91,
    0x03, 0x09, 0x70, 0x15, 0x00, 0x25, 0x64, 0x75, 0x08, 0x95,
    0x04, 0x91, 0x02, 0x09, 0x50, 0x66, 0x01, 0x10, 0x55, 0x0e,
    0x15, 0x00, 0x26, 0xff, 0x00, 0x75, 0x08, 0x95, 0x01, 0x91,
    0x02, 0x09, 0xa7, 0x15, 0x00, 0x26, 0xff, 0x00, 0x75, 0x08,
    0x95, 0x01, 0x91, 0x02, 0x65, 0x00, 0x55, 0x00, 0x09, 0x7c,
    0x15, 0x00, 0x26, 0xff, 0x00, 0x75, 0x08, 0x95, 0x01, 0x91,
    0x02, 0xc0, 0xc0
};

/*
 * Input report 0x01 — 17 bytes including the report ID:
 *
 *   0      report ID (always 1)
 *   1-4    X, Y            uint16, 0..65535, centre 32768, 0 = left / up
 *   5-8    Z, Rz           uint16, same convention (right stick)
 *   9-10   Brake       (left trigger)   10 bits used, 0..1023, 6 bits padding
 *   11-12  Accelerator (right trigger)  same
 *   13     hat switch      low nibble, 0 = centred (null), 1..8 = N..NW
 *   14-15  buttons         low 15 bits, with gaps: see XboxBtButton
 *   16     share           bit 0, on no controller the adapter supports
 */
typedef struct __attribute__((packed))
{
    uint8_t  reportId;
    uint16_t leftX;
    uint16_t leftY;
    uint16_t rightX;
    uint16_t rightY;
    uint16_t leftTrigger;
    uint16_t rightTrigger;
    uint8_t  hat;
    uint16_t buttons;
    uint8_t  share;
} XboxBtReport;

/*
 * Button bit positions: the real controller's, with gaps.
 *
 * Three kinds of reader see this report, and none asks the descriptor what a
 * single bit means:
 *
 *   GameController.framework reads the gaps with this descriptor. With the one
 *   used up to 1.2.2 (12 buttons) it read the field consecutively. Both
 *   measured with tools/gc-probe.m; how it decides is not known.
 *
 *   SDL — and with it Wine/CrossOver and Steam Input — goes by the LENGTH of
 *   the report (SDL_hidapi_xboxone.c): 16 bytes consecutive, more than that
 *   with gaps.
 *
 *   Unity's Input System finds the pad by its product name and always reads
 *   the gaps (XInputControllerWirelessOSXStateV2).
 *
 * So descriptor, length and positions only work together. docs/PORTING.md has
 * the layouts that failed, and how.
 *
 * The Xbox button opens the Games app from bit 12, as on the real pad. Up to
 * 1.2.2 it needed a report of its own.
 */
enum XboxBtButton
{
    XBT_BTN_A    = 1u << 0,
    XBT_BTN_B    = 1u << 1,
    XBT_BTN_X    = 1u << 3,
    XBT_BTN_Y    = 1u << 4,
    XBT_BTN_LB   = 1u << 6,
    XBT_BTN_RB   = 1u << 7,
    XBT_BTN_VIEW = 1u << 10,
    XBT_BTN_MENU = 1u << 11,
    XBT_BTN_XBOX = 1u << 12,
    XBT_BTN_LS   = 1u << 13,
    XBT_BTN_RS   = 1u << 14,
};

/*
 * GamepadState -> the 17-byte report. Kept here rather than in the backend so
 * the test in test/xbox_bt/ exercises this exact code instead of a copy.
 */
inline uint16_t xboxBtAxisRight(int16_t value)
{
    return static_cast<uint16_t>(value + 32768);
}

// HID puts 0 at the top of the vertical axis; GamepadState keeps +Y = up.
inline uint16_t xboxBtAxisUp(int16_t value)
{
    return static_cast<uint16_t>(32767 - value);
}

inline XboxBtReport makeXboxBtReport(const GamepadState &s)
{
    XboxBtReport r;
    memset(&r, 0, sizeof(r));

    r.reportId = 0x01;

    r.leftX  = xboxBtAxisRight(s.stickLeftX);
    r.leftY  = xboxBtAxisUp(s.stickLeftY);
    r.rightX = xboxBtAxisRight(s.stickRightX);
    r.rightY = xboxBtAxisUp(s.stickRightY);

    r.leftTrigger  = s.triggerLeft;
    r.rightTrigger = s.triggerRight;

    r.hat = gamepad_hat(s.dpadUp, s.dpadDown, s.dpadLeft, s.dpadRight);

    uint16_t b = 0;
    if (s.a)           b |= XBT_BTN_A;
    if (s.b)           b |= XBT_BTN_B;
    if (s.x)           b |= XBT_BTN_X;
    if (s.y)           b |= XBT_BTN_Y;
    if (s.bumperLeft)  b |= XBT_BTN_LB;
    if (s.bumperRight) b |= XBT_BTN_RB;
    if (s.select)      b |= XBT_BTN_VIEW;
    if (s.start)       b |= XBT_BTN_MENU;
    if (s.guide)       b |= XBT_BTN_XBOX;
    if (s.thumbLeft)   b |= XBT_BTN_LS;
    if (s.thumbRight)  b |= XBT_BTN_RS;
    r.buttons = b;

    return r;
}

/*
 * The Elite Series 2 over classic Bluetooth (045e:0b05), for the paddles: the
 * report above has no place for them.
 *
 * Input report 0x01 — 39 bytes including the report ID:
 *
 *   0-16   as in XboxBtReport
 *   17     paddles         low nibble, bit 0 = P1
 *   19     profile         0 = default. Always 0 here: in the others the
 *                          paddles are other buttons already (see gip.cpp)
 *   18, 20-38              unused
 *
 * This is the form of the older firmware (4.8), on purpose. macOS reads the
 * paddles by the length of the report, 39 or 55 bytes, and does not know the
 * 20 bytes of current firmware. SDL reads 39 bytes the same way. docs/PORTING.md
 * has the details.
 */
typedef struct __attribute__((packed))
{
    XboxBtReport pad;
    uint8_t      paddles;
    uint8_t      reserved;
    uint8_t      profile;
    uint8_t      padding[19];
} XboxElite2Report;

inline XboxElite2Report makeXboxElite2Report(const GamepadState &s)
{
    XboxElite2Report r = {};

    r.pad = makeXboxBtReport(s);
    r.paddles = s.paddles;

    return r;
}

// The descriptor above with the 22 extra bytes declared at the end of report 1.
inline std::vector<uint8_t> xboxElite2ReportDescriptor()
{
    static const uint8_t extra[] =
    {
        0x0a, 0x81, 0x00,               // Usage (Assign Selection): paddles
        0x15, 0x00, 0x25, 0x0f,
        0x75, 0x04, 0x95, 0x01, 0x81, 0x02,
        0x75, 0x0c, 0x95, 0x01, 0x81, 0x03,
        0x0a, 0x85, 0x00,               // Usage (Order Movie): profile
        0x26, 0xff, 0x00,
        0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
        0x75, 0x08, 0x95, 0x13, 0x81, 0x03,
    };

    // Physical Interface Device page: the rumble report, right behind report 1
    static const uint8_t rumble[] = { 0x05, 0x0f, 0x09, 0x21 };

    std::vector<uint8_t> d(kXboxBtReportDescriptor,
                           kXboxBtReportDescriptor
                               + sizeof(kXboxBtReportDescriptor));
    d.insert(std::search(d.begin(), d.end(), rumble, rumble + sizeof(rumble)),
             extra, extra + sizeof(extra));

    return d;
}

/*
 * Output report 0x03 — rumble, 9 bytes including the report ID:
 *
 *   0      report ID (always 3)
 *   1      enable, low nibble: 0x01 right, 0x02 left, 0x04 RT, 0x08 LT
 *   2-5    magnitude LT, RT, left, right   0..100
 *   6      duration     in 10 ms steps
 *   7      start delay  in 10 ms steps
 *   8      loop count
 *
 * This is the "Set Effect Report" collection at the end of the descriptor.
 * SDL — Steam, and Wine/CrossOver with it — sends `03 0F LT RT L R FF 00 EB`
 * and a second one with zero magnitudes to stop.
 *
 * Whether the report ID arrives in front of the data or beside it depends on
 * the path the report took, so both shapes are accepted: nine bytes starting
 * with 0x03, or eight with the ID given separately.
 */
enum { XBT_RUMBLE_REPORT_ID = 0x03, XBT_RUMBLE_MAX = 100 };

inline bool parseXboxBtRumble(uint8_t reportId, const uint8_t *data,
                              size_t length, RumbleEffect &effect)
{
    if (length == 9 && data[0] == XBT_RUMBLE_REPORT_ID)
    {
        data++;
        length--;
    }

    else if (!(length == 8 && reportId == XBT_RUMBLE_REPORT_ID))
    {
        return false;
    }

    // The descriptor caps magnitudes at 100. Anything above that did not come
    // from a well-behaved sender, and the controller should not get it raw.
    auto magnitude = [](uint8_t value) {
        return static_cast<uint8_t>(value > XBT_RUMBLE_MAX ? XBT_RUMBLE_MAX
                                                           : value);
    };

    effect.enable       = data[0] & 0x0f;
    effect.leftTrigger  = magnitude(data[1]);
    effect.rightTrigger = magnitude(data[2]);
    effect.left         = magnitude(data[3]);
    effect.right        = magnitude(data[4]);
    effect.duration     = data[5];
    effect.delay        = data[6];
    effect.repeat       = data[7];

    return true;
}
