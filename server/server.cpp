#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

constexpr int BACKLOG = 10;
constexpr size_t RECV_BUF = 4096;
const std::string HISTORY_FILE = "history.txt";

enum class ClientState {
    CONNECTED,
    PROCESSING,
    SENDING,
    DISCONNECTED
};

struct Client {
    int fd;
    ClientState state;
    std::string recv_buf;
    std::string send_buf;
    Client(int fd_) : fd(fd_), state(ClientState::CONNECTED) {}
};

static inline std::string &rtrim(std::string &s) {
    while(!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    return s;
}

static inline std::string trim_copy(const std::string &s) {
    size_t a = 0; while (a < s.size() && isspace((unsigned char)s[a])) ++a;
    size_t b = s.size(); while (b > a && isspace((unsigned char)s[b-1])) --b;
    return s.substr(a, b-a);
}

int set_listen_socket(int port) {
    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        perror("socket");
        return -1;
    }

    int opt = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(port);

    if (bind(listen_fd, (sockaddr*)&addr, sizeof(addr)) < 0) {
        perror("bind");
        return -1;
    }

    if (listen(listen_fd, BACKLOG) < 0) {
        perror("listen");
        return -1;
    }

    return listen_fd;
}

int main(int argc, char** argv) {
    int port = 5555;
    if (argc >= 2) port = std::stoi(argv[1]);

    int listen_fd = set_listen_socket(port);
    if (listen_fd < 0) return 1;

    std::cout << "[SERVER] Listening on port " << port << "...\n";

    std::vector<std::string> history;
    {
        std::ifstream in(HISTORY_FILE);
        if (in.is_open()) {
            std::string line;
            while (std::getline(in, line)) history.push_back(line);
        }
    }

    std::map<int, Client> clients;

    fd_set readfds, writefds;
    int maxfd = listen_fd;

    while (true) {
        FD_ZERO(&readfds);
        FD_ZERO(&writefds);

        FD_SET(listen_fd, &readfds);

        maxfd = listen_fd;

        for (auto &kv : clients) {
            int fd = kv.first;
            Client &c = kv.second;

            if (c.state == ClientState::CONNECTED || c.state == ClientState::PROCESSING)
                FD_SET(fd, &readfds);

            if (!c.send_buf.empty())
                FD_SET(fd, &writefds);

            if (fd > maxfd) maxfd = fd;
        }

        if (select(maxfd + 1, &readfds, &writefds, nullptr, nullptr) < 0) {
            perror("select");
            break;
        }

        if (FD_ISSET(listen_fd, &readfds)) {
            sockaddr_in cli_addr{};
            socklen_t cli_len = sizeof(cli_addr);

            int cfd = accept(listen_fd, (sockaddr*)&cli_addr, &cli_len);
            if (cfd >= 0) {
                clients.emplace(cfd, Client(cfd));

                char cli_ip[INET_ADDRSTRLEN];
                inet_ntop(AF_INET, &cli_addr.sin_addr, cli_ip, sizeof(cli_ip));

                std::cout << "[SERVER] New connection: fd=" << cfd
                          << " from " << cli_ip << ":" << ntohs(cli_addr.sin_port) << "\n";
            }
        }

        std::vector<int> to_close;

        for (auto &kv : clients) {
            int fd = kv.first;
            Client &c = kv.second;

            if (FD_ISSET(fd, &readfds)) {
                char buf[RECV_BUF];
                ssize_t n = recv(fd, buf, sizeof(buf), 0);

                if (n <= 0) {
                    c.state = ClientState::DISCONNECTED;
                    to_close.push_back(fd);
                    continue;
                }

                c.recv_buf.append(buf, buf + n);

                size_t pos;
                while ((pos = c.recv_buf.find('\n')) != std::string::npos) {
                    std::string line = c.recv_buf.substr(0, pos);
                    c.recv_buf.erase(0, pos + 1);

                    rtrim(line);
                    std::string cmd = trim_copy(line);

                    if (cmd.empty()) continue;

                    std::cout << "[SERVER] fd=" << fd << " CMD: " << cmd << "\n";

                    if (cmd == "ping") {
                        c.send_buf += "pong\n";

                    } else if (cmd.rfind("msg ", 0) == 0) {
                        std::string text = cmd.substr(4);
                        history.push_back(text);

                        std::ofstream out(HISTORY_FILE, std::ios::app);
                        out << text << "\n";

                        c.send_buf += "ok\n";

                    } else if (cmd == "history") {
                        if (history.empty()) c.send_buf += "(no history yet)\n";
                        else {
                            for (auto &h : history) {
                                c.send_buf += h + "\n";
                            }
                        }

                    } else if (cmd == "exit" || cmd == "quit") {
                        c.send_buf += "bye\n";
                        c.state = ClientState::DISCONNECTED;
                        to_close.push_back(fd);

                    } else {
                        c.send_buf += "ERR: Unknown command\n";
                    }

                    c.state = ClientState::SENDING;
                }
            }
        }

        for (auto &kv : clients) {
            int fd = kv.first;
            Client &c = kv.second;

            if (!c.send_buf.empty() && FD_ISSET(fd, &writefds)) {
                ssize_t sent = send(fd, c.send_buf.data(), c.send_buf.size(), 0);

                if (sent <= 0) {
                    c.state = ClientState::DISCONNECTED;
                    to_close.push_back(fd);
                } else {
                    c.send_buf.erase(0, sent);
                    if (c.send_buf.empty()) c.state = ClientState::CONNECTED;
                }
            }
        }

        for (int fd : to_close) {
            close(fd);
            clients.erase(fd);
            std::cout << "[SERVER] Closed fd=" << fd << "\n";
        }
    }

    for (auto &kv : clients) close(kv.first);
    close(listen_fd);

    return 0;
}
