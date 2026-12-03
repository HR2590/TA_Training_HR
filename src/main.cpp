

#include "tcp_utils.hpp"
#include "logger.hpp"

#include <netinet/in.h>
#include <thread>
#include <iostream>
#include <unistd.h>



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
         tcp_utils::parse_endpoint(pos_addr,argv[1]);
         tcp_utils::parse_endpoint(auth_addr,argv[2]);

        // Create TCP listening socket
        tcp_utils::create_tcp(fd);

        tcp_utils::bind_tcp(fd,pos_addr);
        tcp_utils::listen_tcp(fd);
    
        Logger::log("INFO", std::string("Gateway listening on: ") + argv[1]);
        Logger::log("INFO", std::string("Authorizer endpoint: ") + argv[2]);

         tcp_utils::accept_connections(fd,auth_addr);

        }
       catch (const std::exception& e)
       {
         Logger::log("ERROR", e.what());

          result=EXIT_FAILURE;
       }
        if (fd != -1) close(fd);

return result;
    
};

