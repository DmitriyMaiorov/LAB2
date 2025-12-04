#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstring>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    const char* host = "127.0.0.1";
    int port = 5555;
    if (argc >= 2) host = argv[1];
    if (argc >= 3) port = std::stoi(argv[2]);

    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        perror("socket");
        return 1;
    }

    sockaddr_in serv{};
    serv.sin_family = AF_INET;
    serv.sin_port = htons(port);
    if (inet_pton(AF_INET, host, &serv.sin_addr) <= 0) {
        std::cerr << "[CLIENT] Invalid address\n";
        close(sock);
        return 1;
    }

    if (connect(sock, (sockaddr*)&serv, sizeof(serv)) < 0) {
        perror("connect");
        close(sock);
        return 1;
    }

    std::cout << "[CLIENT] Connected to " << host << ":" << port << "\n";
    std::cout << "Commands: ping | msg TEXT | history | exit\n";

    fd_set readfds;
    int maxfd = sock > STDIN_FILENO ? sock : STDIN_FILENO;

    std::string sendline;
    char buf[4096];

    bool running = true;
    while (running) {
        FD_ZERO(&readfds);
        FD_SET(STDIN_FILENO, &readfds);
        FD_SET(sock, &readfds);

        int ready = select(maxfd + 1, &readfds, nullptr, nullptr, nullptr);
        if (ready < 0) {
            if (errno == EINTR) continue;
            perror("select");
            break;
        }

        if (FD_ISSET(STDIN_FILENO, &readfds)) {
            if (!std::getline(std::cin, sendline)) {
                running = false;
                break;
            }
            sendline.push_back('\n');
            ssize_t n = send(sock, sendline.data(), sendline.size(), 0);
            if (n < 0) {
                perror("send");
                running = false;
                break;
            }
        }

        if (FD_ISSET(sock, &readfds)) {
            ssize_t n = recv(sock, buf, sizeof(buf)-1, 0);
            if (n <= 0) {
                if (n == 0) {
                    std::cout << "[CLIENT] Server closed connection\n";
                } else {
                    perror("recv");
                }
                break;
            }
            buf[n] = '\0';
            std::cout << "[SERVER] " << buf;

            std::string s(buf, buf + n);
            if (s.find("bye") != std::string::npos) {
                std::cout << "[CLIENT] Received bye, closing.\n";
                break;
            }
        }
    }

    close(sock);
    std::cout << "[CLIENT] Exiting.\n";
    return 0;
}
