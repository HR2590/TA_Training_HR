
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <thread>

#include <iostream>
#include <cerrno>
#include <unistd.h>

#include <poll.h>
#include "logger.hpp"
#include <cstring>


void handle_session(int client, sockaddr_in auth_addr);
bool send_all(int fd, const char* data, size_t len);
void parse_endpoint(sockaddr_in& addr,char* ar);
void accept_connections(int socket_fd,sockaddr_in addr);
void create_tcp(int& fd);
void bind_tcp(int fd, sockaddr_in& addr);
void listen_tcp(int fd);

int main(int argc, char* argv[])
{
    int fd=-1;
    int result=EXIT_SUCCESS;
    try{
        if (argc != 3)
        {
            throw std::runtime_error("Invalid number of arguments");
        }
            
        sockaddr_in pos_addr{},auth_addr{};
        parse_endpoint(pos_addr,argv[1]);
        parse_endpoint(auth_addr,argv[2]);

        // Create TCP listening socket
        create_tcp(fd);

        bind_tcp(fd,pos_addr);
        listen_tcp(fd);
    
        Logger::log("INFO", std::string("Gateway listening on: ") + argv[1]);
        Logger::log("INFO", std::string("Authorizer endpoint: ") + argv[2]);

        accept_connections(fd,auth_addr);

        }
       catch (const std::exception& e)
       {
         //std::cerr << e.what() << std::endl;
         Logger::log("ERROR", e.what());

          result=EXIT_FAILURE;
       }
        if (fd != -1) close(fd);

return result;
    
}



void handle_session(int client, sockaddr_in auth_addr)
{
    
    Logger::log("INFO", "Handling client: " + std::to_string(client));

    int upstream = socket(AF_INET, SOCK_STREAM, 0);

    if (upstream == -1)
    {
        Logger::log("ERROR", std::string("Socket creation failed: ")+ std::strerror(errno));
        close(client);
        return;
    }

    if (connect(upstream,reinterpret_cast<sockaddr*>(&auth_addr),sizeof(auth_addr)) == -1)
    {
        Logger::log("ERROR", std::string("Connection failed: ")+ std::strerror(errno));
        close(upstream);
        close(client);
        return;
    }

    Logger::log("INFO", "Connected to authorizer");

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

            Logger::log("ERROR", std::string("Poll failed: ")+ std::strerror(errno));
            break;
        }

        // Client -> Authorizer
        if (fds[0].revents & POLLIN)
        {
            ssize_t bytes_received = recv(client, buffer,sizeof(buffer), 0);

            if (bytes_received > 0)
            {
                if (!send_all(upstream, buffer, bytes_received))
                    break;

                    Logger::log("INFO", "Client -> Authorizer: "+std::to_string(bytes_received) + " bytes");
            }
            else if (bytes_received == 0)
            {
                Logger::log("INFO", "Client disconnected");
                break;
            }
            else
            {
                if (errno == EINTR)
                    continue;

                Logger::log("ERROR", std::string("Receive failed: ")+std::strerror(errno));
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

                Logger::log("INFO", "Authorizer -> Client: "+std::to_string(bytes_received)+" bytes");
            }
            else if (bytes_received == 0)
            {
                Logger::log("INFO", "Authorizer disconnected");
                break;
            }
            else
            {
                if (errno == EINTR)
                    continue;

                Logger::log("ERROR", std::string("Receive failed: ")+std::strerror(errno));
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
        else if(n==0) return false;
        data += n;
        len  -= static_cast<size_t>(n);
    }
    return true;
}

void parse_endpoint(sockaddr_in &addr,char* ar)
{
    std::string s = ar;
    size_t pos = s.find(':');

    if (pos == std::string::npos)
        throw std::runtime_error("Invalid endpoint format: " + s);

    std::string ip = s.substr(0, pos);
    std::string port = s.substr(pos + 1);

    if (ip.empty() || port.empty())
        throw std::runtime_error("Empty IP or port: " + s);

    if (port.find_first_not_of("0123456789") != std::string::npos)
        throw std::runtime_error("Invalid port: " + port);

    int port_number = std::stoi(port);

    if (port_number < 1 || port_number > 65535)
        throw std::runtime_error("Port out of range: " + port);

    addr.sin_family = AF_INET;
    addr.sin_port = htons(port_number);

    if (inet_pton(AF_INET, ip.c_str(), &addr.sin_addr) != 1)
        throw std::runtime_error("Invalid IPv4 address: " + ip);
}


void accept_connections(int socket_fd,sockaddr_in addr)
{
    while (true) {
    int client = accept(socket_fd, nullptr, nullptr);
    if (client == -1) {
        if (errno == EINTR || errno == ECONNABORTED) continue;
        // log the error and keep accepting
       
        throw std::runtime_error("Accept failed");
        }
        try
        {
            std::thread(handle_session, client, addr).detach();
        }
        catch (const std::exception& e)
        {
            close(client);
            std::cerr << e.what() << std::endl;
        }
    }

}

void create_tcp(int& fd)
{
    fd = socket(AF_INET, SOCK_STREAM, 0);

    if (fd == -1)
        throw std::runtime_error("Socket creation failed");

    int yes = 1;

    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR,
                   &yes, sizeof yes) == -1)
        throw std::runtime_error("setsockopt failed");
}

void listen_tcp(int fd)
{
      if (listen(fd, 64) == -1)
        throw std::runtime_error("Listen failed");
}

void bind_tcp(int fd, sockaddr_in& addr)
{
    if (bind(fd, reinterpret_cast<sockaddr*>(&addr),sizeof(addr)) == -1)
        throw std::runtime_error("Bind failed");
}