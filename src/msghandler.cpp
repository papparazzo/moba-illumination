/*
 *  Project:    moba-environment
 *
 *  Copyright (C) 2022 Stefan Paproth <pappi-@gmx.de>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU Affero General Public License as
 *  published by the Free Software Foundation, either version 3 of the
 *  License, or (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 *  GNU Affero General Public License for more details.
 *
 *  You should have received a copy of the GNU Affero General Public License
 *  along with this program. If not, see <http://www.gnu.org/licenses/agpl.txt>.
 *
 */

#include "msghandler.h"

#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <thread>
#include <utility>

#include <unistd.h>

#include "moba/registry.h"

namespace {
    // Opening the port resets many boards, their bootloader needs up to two seconds
    constexpr int INIT_ATTEMPTS = 4;
}

MsgHandler::MsgHandler(
    const unsigned int deviceId,
    EndpointPtr endpoint,
    MonitorPtr monitor
) : endpoint{std::move(endpoint)}, monitor{std::move(monitor)}, deviceId{deviceId} {
}

void MsgHandler::operator()() {
    while(true) {
        try {
            endpoint->connect();
            init();
            Registry registry;
            registry.registerHandler<ClientShutdown>([this]{shutdown();});
            registry.registerHandler<ClientSelfTesting>([this]{selfTesting();});
            registry.registerHandler<ClientReset>([this]<typename T0>(T0 && PH1) { reset(std::forward<T0>(PH1)); });
            registry.registerHandler<EnvironmentSetFunctions>([this]<typename T0>(T0 && PH1) { setFunctions(std::forward<T0>(PH1)); });
            registry.registerHandler<SystemHardwareStateChanged>([this]<typename T0>(T0 && PH1) { setHardwareState(std::forward<T0>(PH1)); });

            while(true) {
                const auto msg = endpoint->waitForNewMsg();
                try {
                    registry.handleMsg(msg);
                } catch(const SocketException&) {
                    throw; // connection lost -> reconnect
                } catch(const std::exception &e) {
                    monitor->printException("MsgHandler::handleMsg()", e.what());
                }
            }
        } catch(const std::exception &e) {
            monitor->printException("MsgHandler::operator()()", e.what());
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{500});
    }
}

void MsgHandler::shutdown() const {
    monitor->appendAction(moba::LogLevel::NOTICE, "Shutdown requested by client");
    execl("/sbin/shutdown", "shutdown", "-h", "now", static_cast<char *>(nullptr));
    // only reached if execl failed
    monitor->printException("MsgHandler::shutdown()", std::strerror(errno));
}

void MsgHandler::reset(ClientReset &&data) const {
    monitor->appendAction(moba::LogLevel::NOTICE, "Reset requested by client");
    if (data.hardware) {
        execl("/sbin/shutdown", "shutdown", "-r", "now", static_cast<char *>(nullptr));
        // only reached if execl failed
        monitor->printException("MsgHandler::reset()", std::strerror(errno));
    }
}


void MsgHandler::selfTesting() const {
    monitor->appendAction(moba::LogLevel::NOTICE, "self-testing requested by client");
    sendAll("<T>");
}

void MsgHandler::setHardwareState(SystemHardwareStateChanged &&data) const {
    switch(data.hardwareState) {
        case SystemHardwareStateChanged::HardwareState::INCIDENT:
        case SystemHardwareStateChanged::HardwareState::NO_CONNECTION:
        case SystemHardwareStateChanged::HardwareState::MANUAL:
            //- alle Lampen wieder aus?
        case SystemHardwareStateChanged::HardwareState::READY:

        case SystemHardwareStateChanged::HardwareState::AUTOMATIC:
            sendAll("<Continue>");
            break;

        case SystemHardwareStateChanged::HardwareState::STANDBY:
            //- **Standby**: Brauchen die Arduinos nach `<S>` ein Kommando zum Aufwecken, oder erledigt das die Firmware beim nächsten Schaltbefehl?
            sendAll("<Stop>");
            break;

        case SystemHardwareStateChanged::HardwareState::SHUTDOWN:
            sendAll("<SD>");
            break;
    }
}

void MsgHandler::setFunctions(EnvironmentSetFunctions &&data) const {
    for(const auto& iter : data.functions) {
        if (iter.address.deviceId != deviceId) {
            continue;
        }

        const auto controller = iter.address.address.controller;
        const auto port = iter.address.address.port;

        const auto arduino = arduinos.find(controller);

        if(arduino == arduinos.end()) {
            const auto error = std::format("Invalid controller: {}", controller);
            monitor->printException("MsgHandler::setFunctions()", error);
            endpoint->sendMsg(ClientError{ErrorId::INCORRECT_CONFIGURATION, error});
            continue;
        }

        const auto msg = std::format("<S:{}:{}>", port, functionStateEnumToString(iter.functionState));

        if(!arduino->second->send(msg)) {
            const auto error = std::format("sending to controller <{}> with message <{}> failed", controller, msg);
            monitor->printException("MsgHandler::setFunctions()", error);
            endpoint->sendMsg(ClientError{ErrorId::UNKNOWN_ERROR, error});
            continue;
        }

        monitor->printSwitchAction(controller, port, iter.functionState);
    }
}

void MsgHandler::init() {
    arduinos.clear();

    for(const auto& entry : std::filesystem::directory_iterator("/dev")) {
        const auto name = entry.path().filename().string();
        if (!name.starts_with("ttyACM") || !isOriginalArduino(name)) {
            continue;
        }

        try {
            auto ctrl = std::make_shared<SerialPort>(entry.path());
            const auto id = requestId(*ctrl);

            if(!id) {
                monitor->printException("MsgHandler::init()", std::format("<{}> did not respond with a valid id", name));
                continue;
            }

            if(!arduinos.try_emplace(*id, std::move(ctrl)).second) {
                monitor->printException("MsgHandler::init()", std::format("<{}> ignored, id <{}> is already in use", name, *id));
            }
        } catch(const std::exception &e) {
            monitor->printException("MsgHandler::init()", std::format("<{}>: {}", name, e.what()));
        }
    }
}

std::optional<std::uint16_t> MsgHandler::requestId(const SerialPort &port) {
    for(int i = 0; i < INIT_ATTEMPTS; ++i) {
        port.flush();
        if(!port.send("<I>")) {
            continue;
        }
        if(const auto id = toUint16(port.readLine())) {
            return id;
        }
    }
    return std::nullopt;
}

// checks if /sys returns original-arduino vendor-ID (2341 / 2a03)
bool MsgHandler::isOriginalArduino(const std::string_view tty_name) {
    std::filesystem::path vid_path = std::filesystem::path("/sys/class/tty") / tty_name / "device/../idVendor";
    std::ifstream file{vid_path};
    if (!file) {
        return false;
    }

    std::string vid;
    std::getline(file, vid);
    return vid.starts_with("2341") || vid.starts_with("2a03");
}

void MsgHandler::sendAll(const std::string &msg) const {
    for(const auto&[fst, snd]: arduinos) {
        if(!snd->send(msg)) {
            monitor->printException("MsgHandler::sendAll()", std::format("sending to controller <{}> with message <{}> failed", fst, msg));
        }
    }
}

std::optional<std::uint16_t> MsgHandler::toUint16(const std::string_view str) {
    std::uint16_t val{};
    const auto end = str.data() + str.size();

    if(const auto [ptr, ec] = std::from_chars(str.data(), end, val); ec != std::errc{} || ptr != end) {
        return std::nullopt;
    }
    return val;
}
