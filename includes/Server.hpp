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
#include "HttpRequest.hpp"

#define PORT "8080"
#define BACKLOG 128
#define	BUFFER_SIZE 4096

class Server {
	private:
		void						setupSocket();								  // Create, bind, and listen on sockets
		void						acceptNewClient();							  // Accept new connections
		void						handleClient(int clientFd);				  	  // Read/Write to specific client
		void						removeClient(int clientFd);				  	  // Close client connection
		std::string					generateResponse(const std::string &request); // Generate HTTP response
		std::string					handleGetRequest(const std::string &path);	  // Handle GET requests
		std::string					handlePostRequest(const std::string &path, const std::string &request); // Handle POST requests

		std::string					configPath;
		int							sockfd;								 		  // Main server socket file descriptor
		std::map<int, std::string>	clientBuffer;								  // Buffer per client socket
		EventPoller					eventPoller;

	public:
		Server(const std::string &ConfigPath);
		~Server();

		void						init(); // this initialize the server: load config, setup sockets
		void						run();  // this start the event loop
		void						stop(); // this clean (Shutdown)
};

void	ThrowIfNegative(int ret, const char *msg);