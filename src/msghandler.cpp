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

#include <unistd.h>

#include "arduinolist.h"

MsgHandler::MsgHandler(
    const unsigned int deviceId,
    EndpointPtr endpoint,
    MonitorPtr monitor,
    ArduinoListPtr arduinoList
) : endpoint{std::move(endpoint)}, monitor{std::move(monitor)}, arduinoList{std::move(arduinoList)}, deviceId{deviceId} {
}

void MsgHandler::operator()() {
    while(!closing) {
        try {
            endpoint->connect();
            arduinoList->init();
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
    arduinoList->selfTesting();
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
            arduinoList->standBy();
            break;

        case SystemHardwareStateChanged::HardwareState::SHUTDOWN:
            arduinoList->shutDown();
            break;
    }
}

void MsgHandler::setFunctions(EnvironmentSetFunctions &&data) const {
    for(const auto& iter : data.functions) {
        if (iter.address.deviceId != deviceId) {
            continue;
        }

        monitor->printSwitchAction(iter.address.address.controller, iter.address.address.port, iter.functionState);
    }
}
