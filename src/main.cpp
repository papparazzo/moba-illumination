/*
 *  Project:    moba-environment
 *
 *  Copyright (C) 2025 Stefan Paproth <pappi-@gmx.de>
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
 *  along with this program. If not, see <https://www.gnu.org/licenses/agpl.txt>.
 *
 */

#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

#include <moba-common/ini.h>
#include <moba-common/version.h>

#include "config.h"
#include "msghandler.h"

#include "moba/socket.h"
#include "moba/endpoint.h"
#include "monitor.h"

namespace {
    moba::AppData appData = {
        PACKAGE_NAME,
        moba::Version{PACKAGE_VERSION},
        __DATE__,
        __TIME__,
        "::1",
        7000
    };

    // A local ./config takes precedence (development), otherwise the installed file is used
    std::filesystem::path getConfigFile() {
        const auto fileName = std::string{PACKAGE_NAME} + ".conf";

        if(
            const auto local = std::filesystem::path{"config"} / fileName;
            std::filesystem::exists(local)
        ) {
            return local;
        }

        const auto global = std::filesystem::path{SYS_CONF_DIR} / fileName;
        if(std::filesystem::exists(global)) {
            return global;
        }
        throw std::runtime_error{"configuration file <" + global.string() + "> not found"};
    }
}

int main(const int argc, char *argv[]) try {
    unsigned int deviceId = 0;

    //    moba::Daemon daemon{appData.appName};
    //    daemon.daemonize();

    {
        moba::Ini ini{getConfigFile().string()};

        appData.port = ini.getInt("settings", "port", appData.port);
        appData.host = ini.getString("settings", "host", appData.host);
        deviceId = ini.getInt("settings", "device_id", deviceId);
    }

    if(argc == 2) {
        appData.host = argv[1];
    }

    const auto socket = std::make_shared<Socket>(appData.host, appData.port);
    const auto endpoint = EndpointPtr{new Endpoint{
        socket,
        appData.appName,
        std::string{"environment #"} + std::to_string(deviceId),
        appData.version,
        {Message::SYSTEM, Message::ENVIRONMENT}
    }};

    const auto monitor = std::make_shared<Monitor>();

    monitor->appendAction(moba::LogLevel::NOTICE, std::format("starting device #{}...", deviceId));

    MsgHandler handler{deviceId, endpoint, monitor};
    handler();

    return EXIT_SUCCESS;
} catch(const std::exception &e) {
    std::cerr << moba::LogLevel::CRITICAL << "main " << e.what() << std::endl;
    return EXIT_FAILURE;
}
