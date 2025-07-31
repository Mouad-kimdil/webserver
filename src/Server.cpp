#include "../includes/Server.hpp"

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

void Server::init() {
	setupSocket();
}

void Server::run() {
	std::cout << "Server running... (basic test - no event loop yet)" << std::endl;
	// Minimal test - just keep server alive
	std::cout << "hmouid is codin without g hehehe\n";
	while (true) {
		sleep(1);
	}
}

void Server::stop() {
	// TODO: Implement cleanup
	// TODO: clean up
}
