#include "../includes/Server.hpp"

volatile sig_atomic_t	g_shutdown = 0;

void	signalHandler(int sig) {
	if (sig == SIGINT || sig == SIGTERM) {
		g_shutdown = 1;
	}
}

Server::Server(const std::string &ConfigPath) :
	_configPath(ConfigPath), _conf(ConfigPath),
	_eventPoller(), // maxConnections(1000)
	numWorkers(4), isMaster(true)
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

Server::~Server() {
}

void	Server::setupSockets() {
	std::map<std::pair<int, std::string>, std::vector<ServerConfig> > configs = _conf.getConfigList();
	WebServeUtils::mapConfIter	it;
	for (it = configs.begin(); it != configs.end(); it++) {
		// const std::pair<int, std::string> &listen = it->first; // (port, host)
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
	if (!_eventPoller.addFd(sockfd, true, false)) {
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
	if (!_eventPoller.addFd(clientFd, true, false)) {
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
	_eventPoller.removeFd(clientFd);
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
		_eventPoller.modifyFd(conn.fd, true, true);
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

		_eventPoller.modifyFd(conn.fd, true, true);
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

void	Server::stop() {
	g_shutdown = 1;
}

size_t	Server::getActivateConnections() const {
	return (_connections.size());
}

void	Server::monitorWorkers() {
	while (!g_shutdown) {
		sleep(1);
		for (size_t i = 0; i < workerPids.size(); i++) {
			int status;
			pid_t result = waitpid(workerPids[i], &status, WNOHANG);
			if (result > 0) {
				pid_t	newPid = fork();
				if (newPid == -1) {
					throw std::runtime_error("fork failed");
				}
				else if (newPid == 0) {
					isMaster = false;
					workerPids.clear();
					runWorker();
					exit(EXIT_SUCCESS);
				}
				workerPids.push_back(newPid);
			}
		}
	}
}

void	Server::init() {
	setupSockets();
	signal(SIGINT, signalHandler);
	signal(SIGTERM, signalHandler);
	signal(SIGCHLD, SIG_IGN);
	signal(SIGPIPE, SIG_IGN);
}

void	Server::spawnWorkers() {
	for (int i = 0; i < numWorkers; i++) {
		pid_t	pid = fork();
		if (pid == -1) {
			throw std::runtime_error("fork failed");
		}
		else if (pid == 0) {
			isMaster =  false;
			workerPids.clear();
			runWorker();
			exit(EXIT_SUCCESS);
		}
		workerPids.push_back(pid);
	}
}

void	Server::runMaster() {
	spawnWorkers();
	monitorWorkers();
	for (size_t i = 0; i < workerPids.size(); i++) {
		kill(workerPids[i], SIGTERM);
		waitpid(workerPids[i], NULL, 0);
	}
}

void	Server::runWorker() {
	std::vector<Event>	events;

	while (!g_shutdown) {
		int n = _eventPoller.waitEvent(events, 100);
		if (n < 0) {
			if (errno == EINTR)
				continue ;
			break ;
		}
		for (size_t i = 0; i < events.size(); i++) {
			Event	&e = events[i];
			if (isServerSocket(e.fd)) {
				if (e.readable) {
					acceptNewConnections(e.fd);
				}
			}
			else {
				if (e.readable) {
					handleConnectionRead(e.fd);
				}
				if (e.writable) {
					handleConnectionWrite(e.fd);
				}
			}
		}
		cleanupIdleConnections();
	}
	std::map<int, ClientConnection>::iterator it = _connections.begin();
	while (it != _connections.end()) {
		closeConnection(it->first);
		it = _connections.begin();
	}
}

void	Server::run() {
	if (isMaster) {
		runMaster();
	}
	else {
		runWorker();
	}
}

void	Server::cleanupIdleConnections() {
	time_t	now = time(NULL);
	std::vector<int>	toClose;

	for (std::map<int, ClientConnection>::iterator it = _connections.begin(); it != _connections.end(); it++) {
		if (now - it->second.lastActivity > 30) {
			toClose.push_back(it->first);
		}
	}
	for (size_t i = 0; i < toClose.size(); i++) {
		closeConnection(toClose[i]);
	}
}

std::string Server::generateResponse(const HttpRequest &request, const ServerConfig &config) {
    // Minimal implementation - return 200 OK
	(void) request;
	(void) config;
    return "HTTP/1.1 200 OK\r\nContent-Length: 13\r\n\r\nHello, World!";
}

std::string Server::handleGetRequest(const std::string &path, const ServerConfig &config) {
	(void) path;
	(void) config;
    // Minimal implementation
    return "GET response";
}

std::string Server::handlePostRequest(const std::string &path, const std::string &request, const ServerConfig &config) {
	(void) path;
	(void) request;
	(void) config;
    // Minimal implementation  
    return "POST response";
}

Location Server::findLocation(const ServerConfig &config, const std::string &path) {
	(void) config;
	(void) path;
    // Return default location - you'll need to check your Location class
    return Location();
}

std::string Server::serverRequest(const ServerConfig &config, const Location *loc, const HttpRequest& req) {
	(void) config;
	(void) loc;
	(void) req;
    // Minimal implementation
    return "Server response";
}

std::string Server::getStatusLine(int statusCode) {
    if (statusCode == 200) return "HTTP/1.1 200 OK\r\n";
    if (statusCode == 404) return "HTTP/1.1 404 Not Found\r\n";
    if (statusCode == 500) return "HTTP/1.1 500 Internal Server Error\r\n";
    return "HTTP/1.1 500 Internal Server Error\r\n";
}

std::string Server::buildHttpResponse(int statusCode, const std::string &contentType, const std::string &body) {
    std::string response = getStatusLine(statusCode);
    response += "Content-Type: " + contentType + "\r\n";
    response += "Content-Length: " + WebServeUtils::toString(body.length()) + "\r\n";
    response += "\r\n";
    response += body;
    return response;
}

std::string Server::getContentType(const std::string &fileName) {
    if (fileName.find(".html") != std::string::npos) return "text/html";
    if (fileName.find(".css") != std::string::npos) return "text/css";
    if (fileName.find(".js") != std::string::npos) return "application/javascript";
    return "text/plain";
}