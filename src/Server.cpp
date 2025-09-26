#include "../includes/Server.hpp"

void	ThrowIfNegative(int ret, const char *msg) {
	if (ret < 0) {
		std::string full = msg;
		full += ": ";
		full += strerror(errno);
		throw std::runtime_error(full);
	}
}

Server::Server(const std::string &ConfigPath) : configPath(ConfigPath), sockfd(-1) {
}

Server::~Server() {
	if (sockfd != -1)
		close(sockfd);
}


void	Server::setupSocket() {
	struct addrinfo	hints, *servinfo;
	int				yes = 1;
	int				rv;

	memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	hints.ai_flags = AI_PASSIVE;
	if ((rv = getaddrinfo(NULL, PORT, &hints, &servinfo)) != 0) {
		throw std::runtime_error(std::string("getaddrinfo: ") + gai_strerror(rv));
	}
	sockfd = socket(servinfo->ai_family, servinfo->ai_socktype, servinfo->ai_protocol);
	if (sockfd < 0) {
		freeaddrinfo(servinfo);
		ThrowIfNegative(sockfd, "socket");
	}
	if ((rv = setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes))) == -1) {
		freeaddrinfo(servinfo);
		ThrowIfNegative(rv, "setsockopt");
	}
	if ((rv = bind(sockfd, servinfo->ai_addr, servinfo->ai_addrlen)) == -1) {
		freeaddrinfo(servinfo);
		ThrowIfNegative(rv, "bind");
	}
	freeaddrinfo(servinfo);
	if ((rv = listen(sockfd, BACKLOG)) == -1) {
		ThrowIfNegative(rv, "listen");
	}
	if ((rv = fcntl(sockfd, F_SETFL, O_NONBLOCK)) == -1) {
		ThrowIfNegative(rv, "fcntl");
	}
	if (!eventPoller.addFd(sockfd, true, false)) {
		throw std::runtime_error("Failed to add server socket to event poller");
	}
}

void	Server::acceptNewClient() {
	struct sockaddr_in	clientAddr;
	socklen_t			clientLen;
	int					clientFd;
	int					rv;

	clientLen = sizeof(clientAddr);
	clientFd = accept(sockfd, (struct sockaddr *)&clientAddr, &clientLen);
	if (clientFd < 0) {
		if (errno != EAGAIN && errno != EWOULDBLOCK) {
			ThrowIfNegative(clientFd, "accept");
		}
		return ;
	}
	if ((rv = fcntl(clientFd, F_SETFL, O_NONBLOCK)) == -1) {
		close(clientFd);
		return ;
	}
	if (!eventPoller.addFd(clientFd, true, false)) {
		close(clientFd);
		return ;
	}
	clientBuffer[clientFd] = "";
}

void	Server::handleClient(int clientFd) {
	try {
		char		buffer[BUFFER_SIZE];
		ssize_t		bytes;
		size_t		pos;

		bytes = recv(clientFd, buffer, BUFFER_SIZE, 0);
		if (bytes < 0) {
			if (errno == EAGAIN || errno == EWOULDBLOCK) {
				return ;
			}
			throw std::runtime_error("recv failed: " + std::string(strerror(errno)));
		}
		if (bytes == 0) {
			removeClient(clientFd);
			return ;
		}
		buffer[bytes] = '\0';
		clientBuffer[clientFd] += buffer;
		pos = clientBuffer[clientFd].find("\r\n\r\n");
		if (pos != std::string::npos) {
			std::string response = generateResponse(clientBuffer[clientFd]);
			ssize_t sent = send(clientFd, response.c_str(), response.length(), 0);
			if (sent < 0) {
				throw std::runtime_error("send failed: " + std::string(strerror(errno)));
			}
			removeClient(clientFd);
		}
	}
	catch (const std::exception &e) {
		std::string errorResponse = "HTTP/1.1 500 Internal Server Error\r\n"
								"Content-Type: text/html\r\n"
								"Content-Length: 21\r\n\r\n"
								"Internal Server Error";
		send(clientFd, errorResponse.c_str(), errorResponse.length(), 0);
		removeClient(clientFd);
		std::cerr << "Error handling client " << clientFd << ": " << e.what() << std::endl;
	}
}

std::string	Server::generateResponse(const std::string &request) {
	// Parse request line
	HttpRequest	Request(request);
	std::cout << request << std::endl;
	
	return ("Hello, World!");
	// size_t firstLine = request.find("\r\n");
	// if (firstLine == std::string::npos) {
	// 	return "HTTP/1.1 400 Bad Request\r\nContent-Length: 11\r\n\r\nBad Request";
	// }
	
	// std::string requestLine = request.substr(0, firstLine);
	// size_t methodEnd = requestLine.find(' ');
	// size_t pathEnd = requestLine.find(' ', methodEnd + 1);
	
	// if (methodEnd == std::string::npos || pathEnd == std::string::npos) {
	// 	return "HTTP/1.1 400 Bad Request\r\nContent-Length: 11\r\n\r\nBad Request";
	// }
	
	// std::string method = requestLine.substr(0, methodEnd);
	// std::string path = requestLine.substr(methodEnd + 1, pathEnd - methodEnd - 1);
	
	// if (method == "GET") {
	// 	return handleGetRequest(path);
	// } else if (method == "POST") {
	// 	return handlePostRequest(path, request);
	// } else {
	// 	return "HTTP/1.1 405 Method Not Allowed\r\nContent-Length: 18\r\n\r\nMethod Not Allowed";
	// }
}

std::string	Server::handleGetRequest(const std::string &path) {
	// Simple file serving - serve index.html for root path
	if (path == "/" || path == "/index.html") {
		std::string body = "<html><body><h1>Welcome to webserv!</h1></body></html>";
		return "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: " + 
			   std::string(1, '0' + body.length() / 10) + std::string(1, '0' + body.length() % 10) + 
			   "\r\n\r\n" + body;
	}
	return "HTTP/1.1 404 Not Found\r\nContent-Length: 9\r\n\r\nNot Found";
}

std::string	Server::handlePostRequest(const std::string &path, const std::string &request) {
	(void)path;
	(void)request;
	std::string body = "POST request received";
	return "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: 21\r\n\r\nPOST request received";
}

void	Server::removeClient(int clientFd) {
	eventPoller.removeFd(clientFd);
	clientBuffer.erase(clientFd);
	close(clientFd);
}

void Server::init() {
	setupSocket();
}

void Server::run() {
	std::cout << "Server running on port " << PORT << std::endl;
	std::vector<Event>	events;
	while (true) {
		int n = eventPoller.waitEvent(events, 1000);
		for (int i = 0; i < n; i++) {
			if (events[i].fd == sockfd && events[i].readable) {
				acceptNewClient();
			} else if (events[i].readable) {
				handleClient(events[i].fd);
			}
		}
	}
}

void Server::stop() {
	// TODO: Implement cleanup
	// TODO: clean up
}
