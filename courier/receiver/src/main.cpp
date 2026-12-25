//
// Created by Terry on 2026-12-25.
//

#include "FileTransferConnection.h"

#include "common/Channel.hpp"
#include "common/EnumUtils.hpp"
#include "common/RwLock.hpp"
#include "protocol/courier/Handshake.h"
#include "protocol/Transport.h"
#include "tcp/Server.h"

#include <print>
#include <string>
#include <thread>

#define DEFAULT_PORT 54315

int main(int argc, char* argv[]) {
    uint16_t port = argc >= 2 ? atoi(argv[1]) : DEFAULT_PORT;
    auto result = network::TcpServer::CreateServer(port);
    if (!result.has_value()) {
        std::println("failed to create server");
        return 1;
    }
    network::TcpServer& server = result.value();

    auto [tx, rx] = syncc::Channel<std::optional<uint32_t>>::createChannel();
    syncc::RwLock<std::unordered_map<uint32_t, std::jthread>> controlThreads({});
    std::atomic<uint32_t> threadId{0};

    // idea: each connection establishes a "control" connection on a thread, which spawns a number of worker threads that connects to the requester
    server.onAccept([&threadId, &controlThreads, tx](network::AddrInfo addrInfo, network::ConnectionSocket connectionSocket, network::TcpServer& server) {
        using namespace network;
        std::println("accepted new connection from {}:{}", addrInfo.address, addrInfo.port);
        std::array<char, sizeof(TransportHeader)> buffer{};
        std::expected<void, int> recvResult = connectionSocket.recv(buffer, buffer.size());
        if (!recvResult.has_value()) {
            std::println("failed to recv with error {}", recvResult.error());
            return;
        }
        std::expected<TransportHeader, std::string> deserializeResult = deserializeClientHeader(buffer);
        if (!deserializeResult.has_value()) {
            std::println("failed to deserialize header with error {}", deserializeResult.error());
            return;
        }

        TransportHeader header = std::move(deserializeResult).value();
        if (header.getMessageTypeClient() != ClientMessageType::CourierHandshake) {
            std::println("expected handshake, got {}", enum_utils::toString(header.getMessageTypeClient()));
            return;
        }

        const uint32_t controlThreadId = threadId.fetch_add(1);
        std::jthread controlThread = courier::establishFileReceiverConnection(std::move(connectionSocket), server, controlThreadId, tx);
        controlThreads.lockMut()->insert_or_assign(controlThreadId, std::move(controlThread));
    });

    std::jthread serverPoll([&server, tx = std::move(tx)]() {
        while (true) {
            auto acceptResult = server.accept();
            if (!acceptResult.has_value()) {
                if (acceptResult.error() == network::kAcceptAborted) {
                    std::println("server closed");
                    break;
                }
                std::println("failed to accept new connection");
            }
        }
        tx->send(std::nullopt);
    });

    while (auto message = rx.get()) {
        if (!message || !*message) {
            break;
        }
        const uint32_t controlThreadId = message.value().value();
        controlThreads.lockMut()->erase(controlThreadId);
    }

    return 0;
}