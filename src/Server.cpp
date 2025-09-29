#include "../includes/Server.hpp"

Server::Server(const std::string &ConfigPath) :
	_configPath(ConfigPath), _conf(ConfigPath),
	maxConnections(1000), eventPoller()
{
	if (ConfigPath.empty()) {
		throw std::runtime_error("Config path cannot be empty");
	}	
	if (!Config::isAttrSet()) {
		Config::setAllowedAttr();
	}
	
	if (_conf.getConfigList().empty()) {
		throw std::runtime_error("No server configuration found");
	}
}

void	Server::setupSockets() {
	std::map<std::pair<int, std::string>, std::vector<ServerConfig> > configs = _conf.getConfigList();
	WebServeUtils::mapConfIter	it;
	for (it = configs.begin(); it != configs.end(); it++) {
		const std::pair<int, std::string> &listen = it->first; // (port, host)
		const std::vector<ServerConfig> &serverconfigs = it->second;
		setupSocket(serverconfigs[0]);
	}
}

void	Server::setupSocket(const ServerConfig &config) {
	struct addrinfo	hints, *servinfo;
	int				sockfd, yes = 1, rv;

	memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	hints.ai_flags = AI_PASSIVE;
	if ((rv = getaddrinfo(config.host.c_str(), config.listen.c_str(), &hints, &servinfo)) != 0) {
		throw std::runtime_error(std::string("getaddrinfo: ") + gai_strerror(rv));
	}
	sockfd = socket(servinfo->ai_family, servinfo->ai_socktype, servinfo->ai_protocol);
	if (sockfd < 0) {
		ThrowIfNegative(sockfd, "socket");
	}
	if (setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) == -1) {
		close(sockfd);
		throw std::runtime_error("setsockopt failed");
	}
	if (bind(sockfd, servinfo->ai_addr, servinfo->ai_addrlen) == -1) {
		close(sockfd);
		ThrowIfNegative(-1, "bind");
	}
	freeaddrinfo(servinfo);
	if (listen(sockfd, BACKLOG) == -1) {
		close(sockfd);
		ThrowIfNegative(-1, "listen");
	}
	if (fcntl(sockfd, F_SETFL, O_NONBLOCK) == -1) {
		close(sockfd);
		ThrowIfNegative(-1, "fcntl");
	}
	if (!eventPoller.addFd(sockfd, true, false)) {
		close(sockfd);
		throw std::runtime_error("Failed to add server socket to event poller");
	}
	_serverSockets[sockfd] = std::make_pair(atoi(config.listen.c_str()), config.host);
}

bool	Server::isServerSocket(int fd) {
	return (_serverSockets.find(fd) != _serverSockets.end());
}

void	Server::acceptNewConnections(int serverFd) {
	struct sockaddr_in	clientAddr;
	socklen_t			clientLen = sizeof(clientAddr);
	int					clientFd;

	clientFd = accept(serverFd, reinterpret_cast<sockaddr *>(&clientAddr), &clientLen);
	if (clientFd < 0) {
		if (errno != EAGAIN && errno != EWOULDBLOCK) {
			ThrowIfNegative(clientFd, "accept");
		}
		return ;
	}
	// could be use later
	// if (_connections.size() >= maxConnections) {
	// 	close(clientFd);
	// 	return ;
	// }
	if (fcntl(clientFd, F_SETFL, O_NONBLOCK) == -1) {
		close(clientFd);
		return ;
	}
	if (!eventPoller.addFd(clientFd, true, false)) {
		close(clientFd);
		return ;
	}
	// Create connection object
	ClientConnection	conn;
	conn.fd = clientFd;
	conn.serverFd = serverFd;
	conn.state = READING_HEADERS;
	conn.lastActivity = time(NULL);
	conn.keepAlive = false;
	conn.requestCount = 0;
	conn.writeOffset = 0;
	// store connection
	_connections[clientFd] = conn;
}

void	Server::handleConnectionRead(int clientFd) {
	std::map<int, ClientConnection>::iterator it = _connections.find(clientFd);
	if (it == _connections.end()) {
		return ; // Connection not found
	}
	ClientConnection	&conn = it->second;
	char				buffer[BUFFER_SIZE];
	ssize_t				bytes;

	bytes = recv(clientFd, buffer, BUFFER_SIZE - 1, 0);
	if (bytes < 0) {
		if (errno == EAGAIN || errno == EWOULDBLOCK) {
			return ; // No data available
		}
		closeConnection(clientFd);
		return ;
	}
	if (bytes == 0) {
		// client closed connection
		closeConnection(clientFd);
		return ;
	}
	buffer[bytes] = '\0';
	conn.readBuffer += buffer;
	conn.lastActivity = time(NULL);
	// check if we have complete http headers
	if (conn.state == READING_HEADERS) {
		size_t	pos = conn.readBuffer.find("\r\n\r\n");
		if (pos != std::string::npos) {
			conn.state = PROCESSING;
			ProcessRequest(conn);
		}
	}
}

void	Server::handleConnectionWrite(int clientFd) {
	std::map<int, ClientConnection>::iterator it = _connections.find(clientFd);
	if (it == _connections.end()) {
		return ; // Connection not found
	}
	ClientConnection	&conn = it->second;
	if (conn.writeBuffer.empty() || conn.state != WRITING_RESPONSE) {
		return ; // Nothing to write
	}
	const char	*data = conn.writeBuffer.c_str() + conn.writeOffset;
	size_t		remaining = conn.writeBuffer.length() - conn.writeOffset;
	ssize_t		sent;

	sent = send(clientFd, data, remaining, 0);
	if (sent < 0) {
		if (errno == EAGAIN || errno == EWOULDBLOCK) {
			return ; // Socket not ready for writing
		}
		closeConnection(clientFd);
		return ;
	}
	// update write offset
	conn.writeOffset += sent;
	conn.lastActivity = time(NULL);

	// check if all data sent
	if (conn.writeOffset >= conn.writeBuffer.length()) {
		// Response completely sent
		if (conn.keepAlive) {
			// reset for next request
			conn.readBuffer.clear();
			conn.writeBuffer.clear();
			conn.writeOffset = 0;
			conn.state = READING_HEADERS;
			conn.requestCount++;
		}
		else {
			closeConnection(clientFd);
		}
	}
}

void	Server::closeConnection(int clientFd) {
	eventPoller.removeFd(clientFd);
	_connections.erase(clientFd);
	_idleConnections.erase(clientFd);
	close(clientFd);
}

void	Server::ProcessRequest(ClientConnection &conn) {
	try {
		HttpRequest		request(conn.readBuffer);
		ServerConfig	config = findServerConfig(conn.serverFd, request.headers["Host"]);
		std::string		response = generateResponse(request, config);

		conn.writeBuffer = response;
		conn.writeOffset = 0;
		conn.state = WRITING_RESPONSE;
		eventPoller.modifyFd(conn.fd, true, true);
	}
	catch (const std::exception &e) {
		std::pair<int, std::string>		serverInfo = _serverSockets[conn.serverFd];
		std::pair<int, std::string> 	key = std::make_pair(serverInfo.first, serverInfo.second);
		const std::vector<ServerConfig>	&configs = _conf.getConfigList().find(key)->second;
		ServerConfig					config = configs[0];

		std::string	errorContent = getErrorPage(500, config);
		std::string	errorResponse = buildHttpResponse(500, "text/html", errorContent);
		conn.writeBuffer = errorResponse;
		conn.writeOffset = 0;
		conn.state = WRITING_RESPONSE;
		conn.keepAlive = false;

		eventPoller.modifyFd(conn.fd, true, true);
	}
}

std::string	Server::getErrorPage(int statusCode, ServerConfig &config) {
	std::map<int, std::string>::iterator it = config.errorPage.find(statusCode);
	if (it != config.errorPage.end()) {
		std::ifstream file(it->second.c_str());
		if (file.is_open()) {
			std::string	content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
			file.close();
			return (content);
		}
	}
	return ("<html><body><h1>Error " + WebServeUtils::toString(statusCode) + "</h1></body></html>");
}

ServerConfig	Server::findServerConfig(int serverFd, const std::string &hostHeader) {
	std::pair<int, std::string> serverInfo = _serverSockets[serverFd];
	std::pair<int, std::string> key = std::make_pair(serverInfo.first, serverInfo.second);

	std::map<std::pair<int, std::string>, std::vector<ServerConfig> >::const_iterator it = _conf.getConfigList().find(key);
	if (it == _conf.getConfigList().end()) {
		throw std::runtime_error("Server configuration not found");
	}

	const std::vector<ServerConfig>	&configs = it->second;
	if (hostHeader.empty() || configs.size() == 1) {
		return (configs[0]);
	}
	std::string	hostName = hostHeader;
	size_t		colonPos = hostName.find(':');
	if (colonPos != std::string::npos) {
		hostName = hostName.substr(0, colonPos);
	}
	for (size_t i = 0; i < configs.size(); i++) {
		const ServerConfig	&config = configs[i];
		if (config.serverNames.find(hostName) != config.serverNames.end()) {
			return (config);
		}
	}
	return (configs[0]);
}