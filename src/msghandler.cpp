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

#include "moba/registry.h"
#include "moba/timermessages.h"
#include "moba/environmentmessages.h"

#include <thread>

#include "msghandler.h"
#include "moba/clientmessages.h"

#include <functional>
#include <utility>

#include <chrono>
#include <expected>
#include <string>
#include <fstream>

#include <unistd.h>

#include "serialport.h"

MsgHandler::MsgHandler(
    const unsigned int deviceId,
    EndpointPtr endpoint,
    MonitorPtr monitor
) : endpoint{std::move(endpoint)}, monitor{std::move(monitor)}, deviceId{deviceId} {
}

void MsgHandler::operator()() {
    while(!closing) {
        try {
            endpoint->connect();
            init();
            Registry registry;
            registry.registerHandler<ClientShutdown>([this]{shutdown();});
			registry.registerHandler<ClientSelfTesting>([this]{selfTesting();});
            registry.registerHandler<ClientReset>([this]<typename T0>(T0 && PH1) { reset(std::forward<T0>(PH1)); });
            registry.registerHandler<EnvironmentSetFunctions>([this]<typename T0>(T0 && PH1) { setFunctions(std::forward<T0>(PH1)); });
            registry.registerHandler<SystemHardwareStateChanged>([this]<typename T0>(T0 && PH1) { setHardwareState(std::forward<T0>(PH1)); });

            while(!closing) {
                registry.handleMsg(endpoint->waitForNewMsg());
            }
        } catch(const std::exception &e) {
            monitor->printException("MsgHandler::operator()()", e.what());
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{500});
    }
}

void MsgHandler::shutdown() {
    monitor->appendAction(moba::LogLevel::NOTICE, "Shutdown requested by client");
	execl("/sbin/shutdown", "shutdown", "-h", "now", NULL);
    closing = true;
}

void MsgHandler::reset(ClientReset &&data) const {
    monitor->appendAction(moba::LogLevel::NOTICE, "Reset requested by client");
    if (data.hardware) {
        execl("/usr/local/bin/reboot", "reboot", "-f", static_cast<char *>(nullptr));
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
        case SystemHardwareStateChanged::HardwareState::READY:
        case SystemHardwareStateChanged::HardwareState::AUTOMATIC:
            break;

        case SystemHardwareStateChanged::HardwareState::STANDBY:
            sendAll("<S>");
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

        auto controller = iter.address.address.controller;
        auto port = iter.address.address.port;

        if(!arduinos.contains(controller)) {
            endpoint->sendMsg(ClientError{ErrorId::INCORRECT_CONFIGURATION, std::format("Invalid controller: {}", controller)});
            continue;
        }

        if(arduinos[controller]->send(std::format("<S:{}:{}>", port, functionStateEnumToString(iter.functionState)))) {
            endpoint->sendMsg(ClientError{ErrorId::UNKNOWN_ERROR, std::format("Invalid controller: {}", controller)});
        }

        monitor->printSwitchAction(iter.address.address.controller, iter.address.address.port, iter.functionState);
    }
}

void MsgHandler::init() {
    for (
        std::error_code ec;
        const auto& entry : std::filesystem::directory_iterator("/dev", ec)
    ) {
        auto name = entry.path().filename().string();
        if (!name.starts_with("ttyACM") || !isOriginalArduino(name)) {
            continue;
        }

        const auto ctrl = std::make_shared<SerialPort>(entry.path());

        if(!ctrl->send("<I>")) {
            monitor->printException("init", "Arduino did not respond to <I> command");
        }

        ctrl->flush();
        auto id = toUint16(ctrl->readLine());
        arduinos[id] = ctrl;
    }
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
        if(snd->send(msg)) {
            monitor->printException("sendAll", std::format("sending to controller <{}> with message <{}> failed", fst, msg));
        }
    }
}

std::uint16_t MsgHandler::toUint16(const std::string& str) {
    if (!str.empty() && str[0] == '-') {
        throw std::out_of_range("Negative value or empty");
    }

    std::size_t pos = 0;
    const auto val = std::stoul(str, &pos);

    if (pos != str.size() || val > std::numeric_limits<std::uint16_t>::max()) {
        throw std::out_of_range("Invalid or out of uint16_t range");
    }
    return static_cast<std::uint16_t>(val);
}

