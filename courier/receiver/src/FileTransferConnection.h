//
// Created by Terry on 2026-12-25.
//

#ifndef TRDP_FILETRANSFERCONNECTION_H
#define TRDP_FILETRANSFERCONNECTION_H

#include <thread>

#include "tcp/Server.h"
#include "common/Channel.hpp"

namespace courier {
std::jthread establishFileReceiverConnection(
    network::ConnectionSocket connectionSocket,
    network::TcpServer& server,
    uint32_t controlThreadId,
    syncc::Channel<std::optional<uint32_t>>::Tx tx
);
}

#endif //TRDP_FILETRANSFERCONNECTION_H