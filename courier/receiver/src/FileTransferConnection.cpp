//
// Created by Terry on 2026-12-25.
//

#include "FileTransferConnection.h"

#include "protocol/server/Response.h"
#include "protocol/shared/Disconnect.h"
#include "protocol/shared/Message.h"

std::jthread courier::establishFileReceiverConnection(
    network::ConnectionSocket connectionSocket,
    network::TcpServer& server,
    uint32_t controlThreadId,
    syncc::Channel<std::optional<uint32_t>>::Tx tx
    ) {
    return std::jthread([connectionSocket = std::move(connectionSocket), &server, controlThreadId, tx = std::move(tx)]() mutable  {
        auto _ = connectionSocket.send(network::serializeServerResponse(network::ResponseStatus::Ok, "handshake received"));
        _ = connectionSocket.send(network::serializeDisconnect());
        tx->send(controlThreadId);
    });
}
