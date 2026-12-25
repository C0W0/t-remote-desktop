//
// Created by Terry on 2026-12-25.
//

//
// Created by Terry on 2026-12-25.
//

#include "common/Channel.hpp"
#include "common/EnumUtils.hpp"
#include "common/RwLock.hpp"
#include "protocol/Transport.h"
#include "tcp/Server.h"

#include <string_view>
#include <print>
#include <string>
#include <thread>
#include <ranges>

#include "protocol/server/Response.h"

#define DEFAULT_PORT 54316

// arguments: sender [file_path] [receiver_address:port] [(optional) sender_server_port]
int main(int argc, char* argv[]) {
    if (argc < 3) {
        std::println("Usage: {} [file_path] [receiver_address:port] [(optional) sender_server_port]", argv[0]);
        return 1;
    }

    uint16_t port = argc >= 4 ? atoi(argv[3]) : DEFAULT_PORT;
    std::string targetAddr(argv[2]);
    using namespace std::string_view_literals;
    auto parts = std::string_view(targetAddr)
        | std::views::split(":"sv)
        | std::views::transform([](auto r) { return std::string(r.data(), r.size()); })
        | std::ranges::to<std::vector>();
    if (parts.size() != 2) {
        std::println("invalid target address format");
        return 1;
    }

    auto result = network::TcpServer::CreateServer(port);
    if (!result.has_value()) {
        std::println("failed to create server");
        return 1;
    }
    network::TcpServer& server = result.value();

    auto [tx, rx] = syncc::Channel<std::optional<uint32_t>>::createChannel();
    syncc::RwLock<std::unordered_map<uint32_t, std::vector<std::jthread>>> fileThreads({});
    std::atomic<uint32_t> threadId{0};

    // idea: each connection establishes a "control" connection on a thread, which spawns a number of worker threads that connects to the requester
    server.onAccept([&threadId, &fileThreads, tx](network::AddrInfo addrInfo, network::ConnectionSocket connectionSocket, network::TcpServer& server) {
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
        if (header.getMessageTypeServer() != ServerMessageType::FileChunkRequest) {
            std::println("expected file request, got {}", enum_utils::toString(header.getMessageTypeServer()));
            return;
        }

        const uint32_t controlThreadId = threadId.fetch_add(1);
        std::vector<std::jthread> sendWorkerThreads;
        // spawn worker threads
        fileThreads.lockMut()->insert_or_assign(controlThreadId, std::move(sendWorkerThreads));
    });

    std::jthread serverPoll([&server, tx]() {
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

    std::jthread requestThread([parts = std::move(parts), &server]() {
        std::println("Connecting to target address {}:{}", parts[0], parts[1]);
        auto connectResult = network::ConnectionSocket::Connect(parts[0].data(), std::atoi(parts[1].data()));
        if (!connectResult.has_value()) {
            std::println("failed to connect to target address: {}", connectResult.error());
            server.abortListening();
            return;
        }
        network::ConnectionSocket& socket = connectResult.value();
        auto _ = socket.send(network::serializeHeaderA(network::TransportHeader {
            network::ClientMessageType::CourierHandshake,
            0,
            0
        }));
        std::array<char, 1024> buffer{};
        auto recvResult = socket.recv(buffer, sizeof(network::TransportHeader));
        if (!recvResult.has_value()) {
            std::println("failed to recv with error {}", recvResult.error());
            return;
        }
        auto deserialized = network::deserializeServerHeader(
            {buffer.data(), sizeof(network::TransportHeader)}
        );
        if (!deserialized.has_value()) {
            std::println("failed to deserialize header");
            return;
        }
        auto header = deserialized.value();
        if (header.getMessageTypeServer() != network::ServerMessageType::Response) {
            std::println("expected response, got {}", enum_utils::toString(header.getMessageTypeServer()));
            return;
        }
        recvResult = socket.recv(buffer, sizeof(network::ServerRespMeta));
        if (!recvResult.has_value()) {
            std::println("failed to recv with error {}", recvResult.error());
            return;
        }
        auto deserializedMeta = network::deserializeServerRespMeta({buffer.data(), sizeof(network::ServerRespMeta)});
        if (!deserializedMeta.has_value()) {
            std::println("failed to deserialize response meta");
            return;
        }
        auto respMeta = deserializedMeta.value();
        if (respMeta.messageLength != 0) {
            recvResult = socket.recv(buffer, respMeta.messageLength);
            if (!recvResult.has_value()) {
                std::println("failed to recv with error {}", recvResult.error());
                return;
            }
            std::string message(buffer.data(), respMeta.messageLength);
            std::println("Received server response '{}' with message \"{}\"", enum_utils::toString(respMeta.status), message);
        } else {
            std::println("Received server response '{}'", enum_utils::toString(respMeta.status));
        }
    });

    while (auto message = rx.get()) {
        if (!message || !*message) {
            break;
        }
        const uint32_t controlThreadId = message.value().value();
        fileThreads.lockMut()->erase(controlThreadId);
    }

    return 0;
}