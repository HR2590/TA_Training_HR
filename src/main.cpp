
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <thread>

#include <iostream>
#include <cstdio>
#include <cerrno>
#include <unistd.h>

#include <poll.h>




void handle_session(int client, sockaddr_in auth_addr);
bool send_all(int fd, const char* data, size_t len);


int main(int argc, char* argv[])
{
    
     // 1. Declare socket addresses
    sockaddr_in addr{};
    sockaddr_in auth_addr{};

    // 5. Create TCP listening socket
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd == -1) { 
        perror("Socket creation failed");
        return 1; 
    }
    std::string endpoint = argv[1];
    std::string auth_end=argv[2];

    size_t pos = endpoint.find(':');
    size_t p_auth= auth_end.find(':');

    std::string ip = endpoint.substr(0, pos);
    std::string port = endpoint.substr(pos + 1);

    std::string a_ip=auth_end.substr(0,p_auth);
    std::string a_port=auth_end.substr(p_auth+1);
    

    addr.sin_family = AF_INET;
    addr.sin_port = htons(std::atoi(port.c_str()));

    auth_addr.sin_family=AF_INET;
    auth_addr.sin_port=htons(std::atoi(a_port.c_str()));

    inet_pton(addr.sin_family, ip.c_str(), &addr.sin_addr);
    inet_pton(auth_addr.sin_family, a_ip.c_str(), &auth_addr.sin_addr);
    
    int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr);
    listen(fd, 64);
    
    std::cout << "Gateway listening on: "
              << argv[1] << std::endl;

    std::cout << "Authorizer endpoint: "
              << argv[2] << std::endl;

    // 9. Accept incoming connections
    while (true) {
    int client = accept(fd, nullptr, nullptr);
    if (client == -1) {
        if (errno == EINTR) continue;
        // log the error and keep accepting
        continue;
        }
        std::thread(handle_session, client, auth_addr).detach();
    }

    return 0;
}

void handle_session(int client, sockaddr_in auth_addr)
{
    std::cout << "Handling client: " << client << std::endl;

    int upstream = socket(AF_INET, SOCK_STREAM, 0);

    if (upstream == -1)
    {
        perror("Socket creation failed");
        close(client);
        return;
    }

    if (connect(upstream,
                reinterpret_cast<sockaddr*>(&auth_addr),
                sizeof(auth_addr)) == -1)
    {
        perror("Connection failed");
        close(upstream);
        close(client);
        return;
    }

    std::cout << "Connected to authorizer" << std::endl;

    // Configure poll
    pollfd fds[2]{};

    fds[0].fd = client;
    fds[0].events = POLLIN;

    fds[1].fd = upstream;
    fds[1].events = POLLIN;

    char buffer[4096];

    while (true)
    {
        int ready = poll(fds, 2, -1);

        if (ready == -1)
        {
            if (errno == EINTR)
                continue;

            perror("Poll failed");
            break;
        }

        // Client -> Authorizer
        if (fds[0].revents & POLLIN)
        {
            ssize_t bytes_received = recv(client, buffer,
                                          sizeof(buffer), 0);

            if (bytes_received > 0)
            {
                if (!send_all(upstream, buffer, bytes_received))
                    break;

                std::cout << "Client -> Authorizer: "
                          << bytes_received << " bytes" << std::endl;
            }
            else if (bytes_received == 0)
            {
                std::cout << "Client disconnected" << std::endl;
                break;
            }
            else
            {
                if (errno == EINTR)
                    continue;

                perror("Receive failed");
                break;
            }
        }

        // Authorizer -> Client
        if (fds[1].revents & POLLIN)
        {
            ssize_t bytes_received = recv(upstream, buffer,
                                          sizeof(buffer), 0);

            if (bytes_received > 0)
            {
                if (!send_all(client, buffer, bytes_received))
                    break;

                std::cout << "Authorizer -> Client: "
                          << bytes_received << " bytes" << std::endl;
            }
            else if (bytes_received == 0)
            {
                std::cout << "Authorizer disconnected" << std::endl;
                break;
            }
            else
            {
                if (errno == EINTR)
                    continue;

                perror("Receive failed");
                break;
            }
        }

        // Handle socket errors and disconnections
        if (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL))
            break;

        if (fds[1].revents & (POLLERR | POLLHUP | POLLNVAL))
            break;
    }

    close(upstream);
    close(client);
}

bool send_all(int fd, const char* data, size_t len) {
    while (len > 0) {
        ssize_t n = send(fd, data, len, MSG_NOSIGNAL);
        if (n == -1) {
            if (errno == EINTR) continue;  // interrupted: try again
            return false;                  // broken connection
        }
        data += n;
        len  -= static_cast<size_t>(n);
    }
    return true;
}