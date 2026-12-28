/*
 * Copyright (C) 2019 Medusalix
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

#include "dongle.h"
#include "../status.h"
#include "../utils/log.h"

#include <cstdio>
#include <string>

namespace
{
    // Both as in xone.
    const auto PAIRING_TIMEOUT = std::chrono::seconds(60);
    const auto PAIRING_SCAN_INTERVAL = std::chrono::seconds(2);
}

Dongle::Dongle(
    std::unique_ptr<UsbDevice> usbDevice
) : Mt76(std::move(usbDevice)), stopThread(false)
{
    Log::info("Dongle initialized");

    usbThread = std::thread(&Dongle::usbThreadMain, this);
}

Dongle::~Dongle()
{
    stopThread = true;

    if (usbThread.joinable())
    {
        usbThread.join();
    }
}

void Dongle::enablePairing()
{
    post([this] { startPairing(); });
}

void Dongle::startPairing()
{
    const auto now = std::chrono::steady_clock::now();

    // Asking again while it is on only gives it more time.
    pairingDeadline = now + PAIRING_TIMEOUT;

    if (pairingActive)
    {
        return;
    }

    if (!setPairing(true))
    {
        Log::error("Failed to enable pairing");

        // It may have got halfway.
        setPairing(false);

        return;
    }

    resetPairingChannelScan();
    pairingActive = true;
    lastWlanRx = now;
}

void Dongle::stopPairing()
{
    if (!pairingActive)
    {
        return;
    }

    pairingActive = false;

    if (!setPairing(false))
    {
        Log::error("Failed to disable pairing");
    }
}

/*
 * A controller looking for an adapter transmits on one channel at a time, so
 * while pairing the adapter walks the channels until it hears one (xone
 * commit 78a5bbf).
 */
void Dongle::servicePairing()
{
    if (!pairingActive)
    {
        return;
    }

    const auto now = std::chrono::steady_clock::now();

    // Without an end, an adapter nobody pairs with would hop forever.
    if (now >= pairingDeadline)
    {
        Log::info("No controller paired, giving up");
        stopPairing();

        return;
    }

    if (now - lastWlanRx < PAIRING_SCAN_INTERVAL)
    {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(controllerMutex);

        // A connected controller stays on its channel, and leaving it would
        // cut that controller off.
        for (const std::unique_ptr<Controller> &controller : controllers)
        {
            if (controller)
            {
                return;
            }
        }
    }

    if (!advancePairingChannel())
    {
        Log::error("Failed to switch the pairing channel");
    }

    lastWlanRx = now;
}

void Dongle::post(std::function<void()> task)
{
    {
        std::lock_guard<std::mutex> lock(taskMutex);

        tasks.push(std::move(task));
    }

    // Otherwise it waits for the next USB event, up to 100 ms when the
    // controllers are idle — long enough to feel in a rumble.
    usbDevice->wake();
}

void Dongle::usbThreadMain()
{
    // Every libusb call (the two async readers, all writes and control
    // transfers triggered while handling packets, and any posted tasks) runs
    // on this one thread. On macOS, concurrent synchronous transfers from
    // multiple threads deadlock libusb's darwin backend, so single-threading
    // the access is mandatory (the Linux original used two reader threads).
    usbDevice->addReader(MT_EP_READ, [this](const Bytes &data) {
        inbound.push(data);
    });
    usbDevice->addReader(MT_EP_READ_PACKET, [this](const Bytes &data) {
        inbound.push(data);
    });

    while (!stopThread)
    {
        // Service read completions; the callbacks above fill `inbound`.
        usbDevice->pumpEvents(100);

        // Handle received packets. This may issue writes, which is safe
        // because we are on the USB thread.
        while (!inbound.empty())
        {
            Bytes data = std::move(inbound.front());

            inbound.pop();

            handleBulkData(data);
        }

        servicePairing();

        // Run work posted from other threads (e.g. pairing on a signal).
        for (;;)
        {
            std::function<void()> task;

            {
                std::lock_guard<std::mutex> lock(taskMutex);

                if (tasks.empty())
                {
                    break;
                }

                task = std::move(tasks.front());
                tasks.pop();
            }

            task();
        }
    }

    // Tear down the readers before the Mt76/UsbDevice destructors issue their
    // shutdown writes, so no callback references this Dongle afterwards.
    usbDevice->stopReaders();
}

// The radio address, as the virtual pad's serial number: unique per
// controller and the same every time it reconnects.
std::string Dongle::formatAddress(const Bytes &address)
{
    std::string text;
    char part[4];

    for (uint8_t byte : address)
    {
        snprintf(part, sizeof(part), text.empty() ? "%02x" : ":%02x", byte);
        text += part;
    }

    return text;
}

void Dongle::handleControllerConnect(Bytes address)
{
    std::lock_guard<std::mutex> lock(controllerMutex);

    uint8_t wcid = associateClient(address);

    if (wcid == 0)
    {
        Log::error("Failed to associate controller");

        return;
    }

    GipDevice::SendPacket sendPacket = std::bind(
        &Dongle::sendClientPacket,
        this,
        wcid,
        address,
        std::placeholders::_1
    );

    // Looked up again when the work runs: by then the controller may have
    // disconnected. Disconnects happen on the USB thread as well, so it is
    // either still there or already gone, never halfway.
    Controller::Post postToController = [this, wcid](
        std::function<void(Controller &)> work
    ) {
        post([this, wcid, work] {
            std::lock_guard<std::mutex> lock(controllerMutex);

            if (controllers[wcid - 1])
            {
                work(*controllers[wcid - 1]);
            }
        });
    };

    lastPacket[wcid - 1] = std::chrono::steady_clock::now();

    controllers[wcid - 1].reset(new Controller(
        wcid,
        formatAddress(address),
        sendPacket,
        postToController
    ));

    Log::info("Controller '%d' connected", wcid);

    Status::controllerConnected(wcid, "Controller " + std::to_string(wcid));
}

void Dongle::handleControllerDisconnect(uint8_t wcid, const char *reason)
{
    // Ignore invalid WCIDs
    if (wcid == 0 || wcid > MT_WCID_COUNT)
    {
        return;
    }

    std::lock_guard<std::mutex> lock(controllerMutex);

    // Ignore unconnected controllers
    if (!controllers[wcid - 1])
    {
        return;
    }

    controllers[wcid - 1].reset();

    if (!removeClient(wcid))
    {
        Log::error("Failed to remove controller");

        return;
    }

    const long quiet = static_cast<long>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::now() - lastPacket[wcid - 1]
        ).count()
    );

    Log::info(
        "Controller '%d' disconnected (%s, last packet %lds ago)",
        wcid,
        reason,
        quiet
    );

    Status::controllerDisconnected(wcid);
}

void Dongle::handleControllerPair(Bytes address, const Bytes &packet)
{
    // Ignore invalid packets
    if (packet.size() < sizeof(ReservedFrame))
    {
        return;
    }

    const ReservedFrame *frame = packet.toStruct<ReservedFrame>();

    // Type 0x01 is for pairing requests
    if (frame->type != 0x01)
    {
        return;
    }

    if (!pairClient(address))
    {
        Log::error("Failed to pair controller");

        return;
    }

    stopPairing();

    Log::debug(
        "Controller paired: %s",
        Log::formatBytes(address).c_str()
    );
}

void Dongle::handleControllerPacket(uint8_t wcid, const Bytes &packet)
{
    // Invalid WCID
    if (wcid == 0 || wcid > MT_WCID_COUNT)
    {
        return;
    }

    // Ignore invalid or empty packets
    if (packet.size() <= sizeof(QosFrame) + sizeof(uint16_t))
    {
        return;
    }

    // Skip 2 bytes of padding
    const Bytes data(packet, sizeof(QosFrame) + sizeof(uint16_t));

    std::lock_guard<std::mutex> lock(controllerMutex);

    // Ignore unconnected controllers
    if (!controllers[wcid - 1])
    {
        return;
    }

    lastPacket[wcid - 1] = std::chrono::steady_clock::now();

    if (!controllers[wcid - 1]->handlePacket(data))
    {
        Log::error("Error handling packet for controller '%d'", wcid);
    }
}

void Dongle::handleWlanPacket(const Bytes &packet)
{
    // Ignore invalid or empty packets
    if (packet.size() <= sizeof(RxWi) + sizeof(WlanFrame))
    {
        return;
    }

    const RxWi *rxWi = packet.toStruct<RxWi>();
    const WlanFrame *wlanFrame = packet.toStruct<WlanFrame>(sizeof(RxWi));

    const Bytes source(
        wlanFrame->source,
        wlanFrame->source + macAddress.size()
    );
    const Bytes destination(
        wlanFrame->destination,
        wlanFrame->destination + macAddress.size()
    );

    // Packet has wrong destination address
    if (destination != macAddress)
    {
        return;
    }

    uint8_t type = wlanFrame->frameControl.type;
    uint8_t subtype = wlanFrame->frameControl.subtype;

    if (type == MT_WLAN_MANAGEMENT)
    {
        // Somebody is on this channel: the pairing scan waits before moving on.
        lastWlanRx = std::chrono::steady_clock::now();

        switch (subtype)
        {
            case MT_WLAN_ASSOCIATION_REQ:
                handleControllerConnect(source);
                break;

            // Only kept for compatibility with 1537 controllers
            // They associate, disassociate and associate again during pairing
            // Disassociations happen without triggering EVT_CLIENT_LOST
            case MT_WLAN_DISASSOCIATION:
                handleControllerDisconnect(rxWi->wcid, "disassociated");
                break;

            // Reserved frames are used for different purposes
            // Most of them are yet to be discovered
            case MT_WLAN_RESERVED:
                const Bytes innerPacket(
                    packet,
                    sizeof(RxWi) + sizeof(WlanFrame)
                );

                handleControllerPair(source, innerPacket);
                break;
        }
    }

    else if (type == MT_WLAN_DATA && subtype == MT_WLAN_QOS_DATA)
    {
        const Bytes innerPacket(
            packet,
            sizeof(RxWi) + sizeof(WlanFrame)
        );

        handleControllerPacket(rxWi->wcid, innerPacket);
    }
}

void Dongle::handleBulkData(const Bytes &data)
{
    // Ignore invalid or empty data
    if (data.size() <= sizeof(RxInfoGeneric) + sizeof(uint32_t))
    {
        return;
    }

    // Skip packet end marker (4 bytes, identical to header)
    const RxInfoGeneric *rxInfo = data.toStruct<RxInfoGeneric>();
    const Bytes packet(data, sizeof(RxInfoGeneric), sizeof(uint32_t));

    if (rxInfo->port == CPU_RX_PORT)
    {
        const RxInfoCommand *info = data.toStruct<RxInfoCommand>();

        switch (info->eventType)
        {
            case EVT_BUTTON_PRESS:
                // Setting the pairing status doesn't require locking the mutex
                startPairing();
                break;

            case EVT_PACKET_RX:
                handleWlanPacket(packet);
                break;

            case EVT_CLIENT_LOST:
                // Packet is guaranteed not to be empty
                handleControllerDisconnect(packet[0], "lost by the adapter");
                break;
        }
    }

    else if (rxInfo->port == WLAN_PORT)
    {
        const RxInfoPacket *info = data.toStruct<RxInfoPacket>();

        if (info->is80211)
        {
            handleWlanPacket(packet);
        }
    }
}
