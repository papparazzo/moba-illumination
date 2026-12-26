/*
 *  Project:    moba-environment
 *
 *  Copyright (C) 2016 Stefan Paproth <pappi-@gmx.de>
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

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "monitor.h"
#include "serialport.h"
#include "moba/endpoint.h"
#include "moba/environmentmessages.h"
#include "moba/systemmessages.h"
#include "moba/clientmessages.h"

class MsgHandler final {
public:
    MsgHandler(unsigned int deviceId, EndpointPtr endpoint, MonitorPtr monitor);

    ~MsgHandler() noexcept = default;

    MsgHandler(const MsgHandler&) = delete;
    MsgHandler(MsgHandler&&) = default;
    MsgHandler& operator=(const MsgHandler&) = delete;
    
    void operator()();

private:
    void setHardwareState(SystemHardwareStateChanged &&data) const;
    void setFunctions(EnvironmentSetFunctions &&data) const;

    void init();
    void shutdown() const;
    void selfTesting() const;
    void reset(ClientReset &&data) const;
    void sendAll(const std::string &msg) const;

    static bool isOriginalArduino(std::string_view tty_name);
    static std::optional<std::uint16_t> requestId(const SerialPort &port);
    static std::optional<std::uint16_t> toUint16(std::string_view str);

    EndpointPtr    endpoint;
    MonitorPtr     monitor;
    unsigned int   deviceId;
    std::map<std::uint16_t, SerialPortPtr> arduinos;
};
