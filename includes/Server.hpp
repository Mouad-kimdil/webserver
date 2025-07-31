#pragma once

#include <vector>
#include <fcntl.h>
#include <map>
#include <cstring>
#include <sys/socket.h>
#include <sys/types.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netdb.h>
#include <cstdlib>
#include <stdexcept>
#include <cerrno>
#include <unistd.h>
#include "EventPoller.hpp"

#define PORT "8080"
#define BACKLOG 128

class Server {
	private:
		void						setupSocket();								  // Create, bind, and listen on sockets
		void						acceptNewClient();							  // Accept new connections
		void						handleClient(int clientFd);				  	  // Read/Write to specific client
		void						removeClient(int clientFd);				  	  // Close client connection
		std::string					generateResponse(const std::string &request); // temp

		std::string					configPath;
		int							sockfd;								 		  // Main server socket file descriptor
		sockaddr_in					addr;										  // Server address
		std::map<int, std::string>	clientBuffer;								  // Buffer per client socket
		EventPoller					eventPoller;

	public:
		Server(const std::string &ConfigPath);
		~Server();

		void						init(); // this initialize the server: load config, setup sockets
		void						run();  // this start the event loop
		void						stop(); // this clean (Shutdown)
};

inline void ThrowIfNegative(int ret, const char *msg) {
	if (ret < 0) {
		std::string full = msg;
		full += ": ";
		full += strerror(errno);
		throw std::runtime_error(full);
	}
}