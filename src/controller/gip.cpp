/*
 * Copyright (C) 2020 Medusalix
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */

#include "gip.h"
#include "../output.h"
#include "../utils/log.h"
#include "../utils/bytes.h"

enum FrameCommand
{
    CMD_ACKNOWLEDGE = 0x01,
    CMD_ANNOUNCE = 0x02,
    CMD_STATUS = 0x03,
    CMD_IDENTIFY = 0x04,
    CMD_POWER_MODE = 0x05,
    CMD_AUTHENTICATE = 0x06,
    CMD_GUIDE_BTN = 0x07,
    CMD_AUDIO_CONFIG = 0x08,
    CMD_RUMBLE = 0x09,
    CMD_LED_MODE = 0x0a,
    CMD_UNMAPPED_INPUT = 0x0c,
    CMD_SERIAL_NUM = 0x1e,
    CMD_INPUT = 0x20,
    CMD_EXTRA_INPUT = 0x4d,
    CMD_AUDIO_SAMPLES = 0x60,
};

// Different frame types
// Command: controller doesn't respond
// Request: controller responds with data
// Request (ACK): controller responds with ack + data
enum FrameType
{
    TYPE_COMMAND = 0x00,
    TYPE_ACK = 0x01,
    TYPE_REQUEST = 0x02,
};

struct Frame
{
    uint8_t command;
    uint8_t deviceId : 4;
    uint8_t type : 4;
    uint8_t sequence;
    uint8_t length;
} __attribute__((packed));

GipDevice::GipDevice(SendPacket sendPacket) : sendPacket(sendPacket) {}

bool GipDevice::handlePacket(const Bytes &packet)
{
    // Ignore invalid packets
    if (packet.size() < sizeof(Frame))
    {
        return true;
    }

    const Frame *frame = packet.toStruct<Frame>();

    if (frame->type & TYPE_ACK && !acknowledgePacket(*frame))
    {
        Log::error("Failed to acknowledge packet");

        return false;
    }

    // Ignore packets from accessories
    if (frame->deviceId > 0)
    {
        return true;
    }

    const Bytes data(packet, sizeof(Frame));

    // Data is 32-bit aligned, check for minimum size
    if (
        frame->command == CMD_ANNOUNCE &&
        frame->length == sizeof(AnnounceData) &&
        data.size() >= sizeof(AnnounceData)
    ) {
        const AnnounceData *announce = data.toStruct<AnnounceData>();

        eliteSeries2 = announce->vendorId == 0x045e &&
            announce->productId == PID_ELITE_SERIES_2;
        separatePaddles = false;

        deviceAnnounced(frame->deviceId, announce);
    }

    else if (
        frame->command == CMD_STATUS &&
        frame->length == sizeof(StatusData) &&
        data.size() >= sizeof(StatusData)
    ) {
        statusReceived(
            frame->deviceId,
            data.toStruct<StatusData>()
        );
    }

    else if (
        frame->command == CMD_GUIDE_BTN &&
        frame->length == sizeof(GuideButtonData) &&
        data.size() >= sizeof(GuideButtonData)
    ) {
        guideButtonPressed(data.toStruct<GuideButtonData>());
    }

    else if (
        frame->command == CMD_SERIAL_NUM &&
        frame->length == sizeof(SerialData) &&
        data.size() >= sizeof(SerialData)
    ) {
        serialNumberReceived(data.toStruct<SerialData>());
    }

    // Elite controllers send a larger input packet
    // The button remapping is done in hardware
    // The "non-remapped" input is appended to the packet
    else if (
        frame->command == CMD_INPUT &&
        frame->length >= sizeof(InputData) &&
        data.size() >= sizeof(InputData)
    ) {
        // Before the rest, so that one report carries both
        if (eliteSeries2)
        {
            readPaddles(data, frame->length);
        }

        inputReceived(data.toStruct<InputData>());
    }

    // Elite Series 2 from firmware 5.11 on, once requestExtraInput() asked:
    // the input without the profile's remapping, then paddles and profile
    else if (
        eliteSeries2 &&
        frame->command == CMD_UNMAPPED_INPUT &&
        frame->length >= sizeof(InputData) + 2 &&
        data.size() >= sizeof(InputData) + 2
    ) {
        if (!separatePaddles)
        {
            Log::info("Elite Series 2: paddles arrive in packets of their own");
        }

        separatePaddles = true;

        const uint8_t *paddles = data.raw() + sizeof(InputData);

        paddlesReceived(paddles[1] == 0 ? paddles[0] & 0x0f : 0);
    }

    // Ignore any unknown packets
    return true;
}

/*
 * Where the paddles are in the input packet depends on the firmware. Told
 * apart by the packet's length, as SDL does (SDL_hidapi_xboxone.c); xpad and
 * xone go by the firmware version and agree on the first two:
 *
 *   length  paddles  profile
 *       34       14       15   firmware 4.x
 *       46       18       19   5.0 to 5.10
 *       47       14       20   5.17 and later
 *
 * In any profile but the default one the controller itself turns the paddles
 * into other buttons, so they must not count a second time.
 */
void GipDevice::readPaddles(const Bytes &data, uint8_t length)
{
    if (!inputLogged)
    {
        inputLogged = true;

        Log::info("Elite Series 2: input packets of %d bytes", length);
    }

    const size_t paddles = length == 46 ? 18 : 14;
    const size_t profile = length == 34 ? 15 : length == 46 ? 19 : 20;

    if (
        separatePaddles ||
        (length != 34 && length != 46 && length != 47) ||
        data.size() < length
    ) {
        return;
    }

    paddlesReceived(data.raw()[profile] == 0 ? data.raw()[paddles] & 0x0f : 0);
}

bool GipDevice::setPowerMode(uint8_t id, PowerMode mode)
{
    Frame frame = {};

    frame.command = CMD_POWER_MODE;
    frame.deviceId = id;
    frame.type = TYPE_REQUEST;
    frame.sequence = getSequence();
    frame.length = sizeof(uint8_t);

    Bytes out;

    out.append(frame);
    out.append(static_cast<uint8_t>(mode));

    return sendPacket(out);
}

bool GipDevice::performRumble(RumbleData rumble)
{
    Frame frame = {};

    frame.command = CMD_RUMBLE;
    frame.type = TYPE_COMMAND;
    frame.sequence = getSequence();
    frame.length = sizeof(rumble);

    Bytes out;

    out.append(frame);
    out.append(rumble);

    return sendPacket(out);
}

bool GipDevice::setLedMode(LedModeData mode)
{
    Frame frame = {};

    frame.command = CMD_LED_MODE;
    frame.type = TYPE_REQUEST;
    frame.sequence = getSequence();
    frame.length = sizeof(mode);

    Bytes out;

    out.append(frame);
    out.append(mode);

    return sendPacket(out);
}

bool GipDevice::requestSerialNumber()
{
    Frame frame = {};

    frame.command = CMD_SERIAL_NUM;
    frame.type = TYPE_REQUEST | TYPE_ACK;
    frame.sequence = getSequence();
    frame.length = sizeof(uint8_t);

    Bytes out;

    // The purpose of other values is still to be discovered
    out.append(frame);
    out.append(static_cast<uint8_t>(0x04));

    return sendPacket(out);
}

// Makes an Elite Series 2 send its paddles. The bytes are xpad's and xone's;
// what they mean is not documented.
bool GipDevice::requestExtraInput()
{
    Frame frame = {};

    frame.command = CMD_EXTRA_INPUT;
    frame.type = TYPE_ACK;
    frame.sequence = getSequence();
    frame.length = 2;

    Bytes out;

    out.append(frame);
    out.append(static_cast<uint8_t>(0x07));
    out.append(static_cast<uint8_t>(0x00));

    return sendPacket(out);
}

bool GipDevice::acknowledgePacket(Frame frame)
{
    Frame header = {};

    header.command = CMD_ACKNOWLEDGE;
    header.deviceId = frame.deviceId;
    header.type = TYPE_REQUEST;
    header.sequence = frame.sequence;
    header.length = sizeof(header) + 5;

    frame.type = TYPE_REQUEST;
    frame.sequence = frame.length;
    frame.length = 0;

    Bytes out;

    out.append(header);
    out.pad(1);
    out.append(frame);
    out.pad(4);

    return sendPacket(out);
}

uint8_t GipDevice::getSequence(bool accessory)
{
    if (accessory)
    {
        // Zero is an invalid sequence number
        if (accessorySequence == 0x00)
        {
            accessorySequence = 0x01;
        }

        return accessorySequence++;
    }

    if (sequence == 0x00)
    {
        sequence = 0x01;
    }

    return sequence++;
}
