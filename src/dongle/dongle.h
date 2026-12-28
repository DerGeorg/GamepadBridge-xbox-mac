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

#pragma once

#include "mt76.h"
#include "../controller/controller.h"

#include <cstdint>
#include <array>
#include <chrono>
#include <atomic>
#include <thread>
#include <mutex>
#include <queue>
#include <functional>

// How long pairing mode lasts, and how long it stays on a quiet channel.
// Both as in xone.
#define PAIRING_TIMEOUT std::chrono::seconds(60)
#define PAIRING_CHANNEL_TIME std::chrono::seconds(2)

// How long it waits on the channel it is on before it starts searching, so
// that whatever paired without a search still pairs the same way.
#define PAIRING_HOLD_TIME std::chrono::seconds(10)

// Controllers announce themselves within a second of connecting. One that has
// not after this long never will, and cannot pair until it is dropped.
#define PAIRING_ANNOUNCE_TIME std::chrono::seconds(3)

// Microsoft's vendor ID
#define DONGLE_VID 0x045e

// Product IDs for both versions of the dongle
#define DONGLE_PID_OLD 0x02e6
#define DONGLE_PID_NEW 0x02fe

// Product ID for Microsoft Surface Book 2 built-in dongle
#define DONGLE_PID_SURFACE 0x091e

/*
 * Handles received 802.11 packets
 * Delegates GIP (Game Input Protocol) packets to controllers
 */
class Dongle : public Mt76
{
public:
    Dongle(std::unique_ptr<UsbDevice> usbDevice);
    ~Dongle();

    // Thread-safe request to enter pairing mode. The actual work runs on the
    // USB thread to keep all libusb access single-threaded (see usb.h).
    void enablePairing();

private:
    // Runs `task` on the USB thread, soon.
    void post(std::function<void()> task);

    /* Pairing mode, USB thread only */
    void startPairing();
    void stopPairing();
    void continuePairing();
    void dropSilentControllers();

    static std::string formatAddress(const Bytes &address);

    /* Packet handling */
    void handleControllerConnect(Bytes address);
    void handleControllerDisconnect(uint8_t wcid, const char *reason);
    void handleControllerPair(Bytes address, const Bytes &packet);
    void handleControllerPacket(uint8_t wcid, const Bytes &packet);
    void handleWlanPacket(const Bytes &packet);
    void handleBulkData(const Bytes &data);

    // Single thread that owns all USB I/O: reads, writes and posted tasks.
    void usbThreadMain();

    std::thread usbThread;
    std::atomic<bool> stopThread;

    // Received packets, filled by the async reader callbacks and drained by
    // the USB thread. Touched only from the USB thread, so it needs no lock.
    std::queue<Bytes> inbound;

    // Work posted from other threads (e.g. pairing on a signal), executed on
    // the USB thread.
    std::mutex taskMutex;
    std::queue<std::function<void()>> tasks;

    std::mutex controllerMutex;
    std::array<std::unique_ptr<Controller>, MT_WCID_COUNT> controllers;

    // When each controller last sent anything, so a disconnect can say how
    // long it had been quiet. Guarded by controllerMutex.
    std::array<std::chrono::steady_clock::time_point, MT_WCID_COUNT>
        lastPacket;

    // Touched only from the USB thread.
    bool pairing = false;
    std::chrono::steady_clock::time_point pairingStarted;
    std::chrono::steady_clock::time_point lastManagementFrame;
};
