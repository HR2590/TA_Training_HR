#pragma once

#include <netinet/in.h>
#include <cstddef>


namespace tcp_utils
{
    void handle_session(int client, sockaddr_in auth_addr);

    bool send_all(int fd, const char* data, std::size_t len);

    void parse_endpoint(sockaddr_in& addr, char* ar);

    void accept_connections(int socket_fd, sockaddr_in addr);

    void create_tcp(int& fd);

    void bind_tcp(int fd, sockaddr_in& addr);

    void listen_tcp(int fd);
}