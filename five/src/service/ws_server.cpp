#include "five/service/ws_server.hpp"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  pragma comment(lib, "ws2_32.lib")
#else
#  include <sys/socket.h>
#  include <netinet/in.h>
#  include <arpa/inet.h>
#  include <unistd.h>
#endif

namespace five::service {
namespace {

// ---- minimal SHA-1 + Base64 for the RFC 6455 handshake (no dependencies) ----

std::uint32_t rol(std::uint32_t v, std::uint32_t n) { return (v << n) | (v >> (32 - n)); }

std::string sha1_bytes(const std::string& input) {
    std::uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    std::string data = input;
    const std::uint64_t bit_len = static_cast<std::uint64_t>(data.size()) * 8;
    data.push_back(static_cast<char>(0x80));
    while (data.size() % 64 != 56) data.push_back('\0');
    for (int i = 7; i >= 0; --i) data.push_back(static_cast<char>((bit_len >> (i * 8)) & 0xFF));
    for (std::size_t chunk = 0; chunk < data.size(); chunk += 64) {
        std::uint32_t w[80]{};
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<std::uint32_t>(static_cast<unsigned char>(data[chunk + i * 4])) << 24) |
                   (static_cast<std::uint32_t>(static_cast<unsigned char>(data[chunk + i * 4 + 1])) << 16) |
                   (static_cast<std::uint32_t>(static_cast<unsigned char>(data[chunk + i * 4 + 2])) << 8) |
                   static_cast<std::uint32_t>(static_cast<unsigned char>(data[chunk + i * 4 + 3]));
        }
        for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            std::uint32_t f = 0, k = 0;
            if (i < 20) { f = (b & c) | ((~b) & d); k = 0x5A827999u; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6u; }
            const std::uint32_t temp = rol(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol(b, 30); b = a; a = temp;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    std::string out;
    out.resize(20);
    for (int i = 0; i < 5; ++i) {
        for (int j = 0; j < 4; ++j) out[static_cast<std::size_t>(i * 4 + j)] = static_cast<char>((h[i] >> (24 - j * 8)) & 0xFF);
    }
    return out;
}

std::string base64(const std::string& input) {
    static const char* table = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    int val = 0, valb = -6;
    for (const unsigned char c : input) {
        val = (val << 8) + c;
        valb += 8;
        while (valb >= 0) {
            out.push_back(table[(val >> valb) & 0x3F]);
            valb -= 6;
        }
    }
    if (valb > -6) out.push_back(table[((val << 8) >> (valb + 8)) & 0x3F]);
    while (out.size() % 4) out.push_back('=');
    return out;
}

std::string to_lower(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

std::string ws_accept_key(const std::string& client_key) {
    return base64(sha1_bytes(client_key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"));
}

#ifdef _WIN32

bool send_all(SOCKET sock, const char* data, std::size_t size) {
    std::size_t sent = 0;
    while (sent < size) {
        const int n = ::send(sock, data + sent, static_cast<int>(size - sent), 0);
        if (n <= 0) return false;
        sent += static_cast<std::size_t>(n);
    }
    return true;
}

bool recv_exact(SOCKET sock, char* data, std::size_t size) {
    std::size_t got = 0;
    while (got < size) {
        const int n = ::recv(sock, data + got, static_cast<int>(size - got), 0);
        if (n <= 0) return false;
        got += static_cast<std::size_t>(n);
    }
    return true;
}

std::string encode_text_frame(const std::string& text) {
    std::string frame;
    frame.push_back(static_cast<char>(0x81));
    const std::size_t n = text.size();
    if (n < 126) {
        frame.push_back(static_cast<char>(n));
    } else if (n <= 0xFFFF) {
        frame.push_back(static_cast<char>(126));
        frame.push_back(static_cast<char>((n >> 8) & 0xFF));
        frame.push_back(static_cast<char>(n & 0xFF));
    } else {
        frame.push_back(static_cast<char>(127));
        for (int i = 7; i >= 0; --i) frame.push_back(static_cast<char>((static_cast<std::uint64_t>(n) >> (i * 8)) & 0xFF));
    }
    frame += text;
    return frame;
}

struct WsClient {
    SOCKET socket = INVALID_SOCKET;
    std::mutex send_mutex;
    std::atomic<bool> closed{false};
    std::atomic<bool> done{false};
    std::thread thread;
    std::shared_ptr<ProtocolConnection> connection;
};

#endif  // _WIN32

}  // namespace

struct WebSocketServer::Impl {
    explicit Impl(GameService& svc) : service(&svc) {}
    GameService* service = nullptr;
    std::uint16_t port_value = 0;
    std::atomic<bool> running{false};
#ifdef _WIN32
    SOCKET listen_socket = INVALID_SOCKET;
    std::thread accept_thread;
    std::mutex clients_mutex;
    std::vector<std::shared_ptr<WsClient>> clients;
    std::atomic<std::uint64_t> next_conn{0};
#endif
};

WebSocketServer::WebSocketServer(GameService& service) : impl_(std::make_unique<Impl>(service)) {}

WebSocketServer::~WebSocketServer() { stop(); }

std::uint16_t WebSocketServer::port() const noexcept { return impl_->port_value; }

void WebSocketServer::stop() {
#ifdef _WIN32
    if (!impl_->running.exchange(false)) return;
    if (impl_->listen_socket != INVALID_SOCKET) {
        ::closesocket(impl_->listen_socket);
        impl_->listen_socket = INVALID_SOCKET;
    }
    {
        std::lock_guard<std::mutex> lock(impl_->clients_mutex);
        for (auto& client : impl_->clients) {
            if (!client->closed.exchange(true)) {
                ::shutdown(client->socket, SD_BOTH);
                ::closesocket(client->socket);
                client->socket = INVALID_SOCKET;
            }
        }
    }
    if (impl_->accept_thread.joinable()) impl_->accept_thread.join();
    std::vector<std::shared_ptr<WsClient>> leftover;
    {
        std::lock_guard<std::mutex> lock(impl_->clients_mutex);
        leftover = impl_->clients;
        impl_->clients.clear();
    }
    for (auto& client : leftover) {
        if (client->thread.joinable()) client->thread.join();
        client->closed.store(true);
    }
    WSACleanup();
#else
    impl_->running.store(false);
#endif
}

bool WebSocketServer::start(std::uint16_t port, std::string* error) {
#ifdef _WIN32
    if (impl_->running.load()) return true;
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        if (error != nullptr) *error = "WSAStartup failed";
        return false;
    }
    SOCKET listener = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == INVALID_SOCKET) {
        if (error != nullptr) *error = "socket() failed";
        WSACleanup();
        return false;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    if (::bind(listener, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        if (error != nullptr) *error = "bind(127.0.0.1:" + std::to_string(port) + ") failed";
        ::closesocket(listener);
        WSACleanup();
        return false;
    }
    if (::listen(listener, SOMAXCONN) != 0) {
        if (error != nullptr) *error = "listen() failed";
        ::closesocket(listener);
        WSACleanup();
        return false;
    }
    sockaddr_in bound{};
    int bound_len = sizeof(bound);
    if (::getsockname(listener, reinterpret_cast<sockaddr*>(&bound), &bound_len) == 0) {
        impl_->port_value = ntohs(bound.sin_port);
    } else {
        impl_->port_value = port;
    }
    impl_->listen_socket = listener;
    impl_->running.store(true);
    impl_->accept_thread = std::thread([this] {
        auto& self = *impl_;
        while (self.running.load()) {
            sockaddr_in peer{};
            int peer_len = sizeof(peer);
            SOCKET client_socket = ::accept(self.listen_socket, reinterpret_cast<sockaddr*>(&peer), &peer_len);
            if (client_socket == INVALID_SOCKET) {
                if (!self.running.load()) break;
                continue;
            }
            auto client = std::make_shared<WsClient>();
            client->socket = client_socket;
            {
                std::lock_guard<std::mutex> lock(self.clients_mutex);
                self.clients.push_back(client);
            }
            client->thread = std::thread([this, client] {
                SOCKET sock = client->socket;
                // --- HTTP upgrade handshake ---
                std::string request;
                char buffer[1024];
                while (request.find("\r\n\r\n") == std::string::npos && request.size() < 16384) {
                    const int n = ::recv(sock, buffer, sizeof(buffer), 0);
                    if (n <= 0) break;
                    request.append(buffer, static_cast<std::size_t>(n));
                }
                std::string key;
                const auto header_end = request.find("\r\n\r\n");
                if (header_end != std::string::npos) {
                    const std::string headers = request.substr(0, header_end);
                    std::size_t pos = 0;
                    while (pos < headers.size()) {
                        const std::size_t eol = headers.find("\r\n", pos);
                        const std::string line = headers.substr(pos, eol == std::string::npos ? std::string::npos : eol - pos);
                        const auto colon = line.find(':');
                        if (colon != std::string::npos) {
                            const std::string name = to_lower(line.substr(0, colon));
                            std::string value = line.substr(colon + 1);
                            while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.erase(value.begin());
                            if (name == "sec-websocket-key") key = value;
                        }
                        if (eol == std::string::npos) break;
                        pos = eol + 2;
                    }
                }
                if (!key.empty()) {
                    const std::string response = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n"
                                                 "Connection: Upgrade\r\nSec-WebSocket-Accept: " +
                                                 ws_accept_key(key) + "\r\n\r\n";
                    send_all(sock, response.data(), response.size());
                    auto service = impl_->service;
                    auto sink = [client](const std::string& line) {
                        if (client->closed.load()) return;
                        const std::string frame = encode_text_frame(line);
                        std::lock_guard<std::mutex> lock(client->send_mutex);
                        if (client->closed.load()) return;
                        send_all(client->socket, frame.data(), frame.size());
                    };
                    client->connection = std::make_shared<ProtocolConnection>(
                        *service, sink, "ws" + std::to_string(impl_->next_conn.fetch_add(1) + 1));
                    // --- WebSocket frame loop ---
                    std::string message;
                    bool closed_by_peer = false;
                    while (!client->closed.load() && !closed_by_peer) {
                        unsigned char header[2];
                        if (!recv_exact(sock, reinterpret_cast<char*>(header), 2)) break;
                        const bool fin = (header[0] & 0x80) != 0;
                        const unsigned opcode = header[0] & 0x0F;
                        const bool masked = (header[1] & 0x80) != 0;
                        std::uint64_t length = header[1] & 0x7F;
                        if (length == 126) {
                            unsigned char ext[2];
                            if (!recv_exact(sock, reinterpret_cast<char*>(ext), 2)) break;
                            length = (static_cast<std::uint64_t>(ext[0]) << 8) | ext[1];
                        } else if (length == 127) {
                            unsigned char ext[8];
                            if (!recv_exact(sock, reinterpret_cast<char*>(ext), 8)) break;
                            length = 0;
                            for (int i = 0; i < 8; ++i) length = (length << 8) | ext[i];
                        }
                        if (length > 4u * 1024u * 1024u) break;
                        unsigned char mask[4]{};
                        if (masked && !recv_exact(sock, reinterpret_cast<char*>(mask), 4)) break;
                        std::string payload(static_cast<std::size_t>(length), '\0');
                        if (length > 0 && !recv_exact(sock, payload.data(), static_cast<std::size_t>(length))) break;
                        if (masked) {
                            for (std::size_t i = 0; i < payload.size(); ++i) {
                                payload[i] = static_cast<char>(static_cast<unsigned char>(payload[i]) ^ mask[i % 4]);
                            }
                        }
                        if (opcode == 0x8) {  // close
                            const std::string close_frame{static_cast<char>(0x88), static_cast<char>(0x00)};
                            std::lock_guard<std::mutex> lock(client->send_mutex);
                            send_all(sock, close_frame.data(), close_frame.size());
                            closed_by_peer = true;
                            break;
                        }
                        if (opcode == 0x9) {  // ping -> pong
                            std::string pong;
                            pong.push_back(static_cast<char>(0x8A));
                            if (payload.size() < 126) pong.push_back(static_cast<char>(payload.size()));
                            else {
                                pong.push_back(static_cast<char>(126));
                                pong.push_back(static_cast<char>((payload.size() >> 8) & 0xFF));
                                pong.push_back(static_cast<char>(payload.size() & 0xFF));
                            }
                            pong += payload;
                            std::lock_guard<std::mutex> lock(client->send_mutex);
                            send_all(sock, pong.data(), pong.size());
                            continue;
                        }
                        if (opcode == 0xA) continue;
                        if (opcode == 0x1) {
                            message = payload;
                            if (fin) {
                                client->connection->handle_line(message);
                                message.clear();
                            }
                        } else if (opcode == 0x0) {
                            message += payload;
                            if (fin) {
                                client->connection->handle_line(message);
                                message.clear();
                            }
                        }
                    }
                    if (client->connection) client->connection->on_disconnect();
                }
                client->closed.store(true);
                {
                    std::lock_guard<std::mutex> lock(client->send_mutex);
                    if (client->socket != INVALID_SOCKET) {
                        ::shutdown(client->socket, SD_BOTH);
                        ::closesocket(client->socket);
                        client->socket = INVALID_SOCKET;
                    }
                }
                client->done.store(true);
            });
        }
    });
    return true;
#else
    (void)port;
    if (error != nullptr) *error = "WebSocketServer is implemented for Windows (Winsock) in P2";
    return false;
#endif
}

}  // namespace five::service
