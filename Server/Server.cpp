#include "Server.hpp"
#include "Location.hpp"
#include <dirent.h>
#include <sys/stat.h>

volatile sig_atomic_t g_shutdown = 0;

void signalHandler(int sig) {
	if (sig == SIGINT || sig == SIGTERM) {
		g_shutdown = 1;
	}
}

Server::Server(const std::string &ConfigPath) :
	_configPath(ConfigPath), _conf(ConfigPath),
	_eventPoller(), numWorkers(4), isMaster(true), file(SERVER_LOG)
{
	if (ConfigPath.empty()) {
		throw std::runtime_error("Config path cannot be empty");
	}
	if (_conf.getConfRegister().empty()) {
		throw std::runtime_error("No server configuration found");
	}
	_conf.printConfig();
}

Server::~Server() {
	// Cleanup will be done in stop()
}

void Server::setupSockets() {
	const std::set<std::pair<std::string, std::string> > &listen = _conf.getListenPairs();
	std::set<std::pair<std::string, std::string> >::const_iterator it = listen.begin();

	while (it != listen.end()) {
		setupSocket(*it);
		it++;
	}
}

void Server::setupSocket(const std::pair<std::string, std::string> &param) {
	struct addrinfo hints, *servinfo;
	int sockfd, yes = 1, rv;
	const char *node;

	memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	hints.ai_flags = AI_PASSIVE;

	if (param.first == "0.0.0.0") {
		node = NULL;
	} else {
		node = param.first.c_str();
	}
		
	if ((rv = getaddrinfo(node, param.second.c_str(), &hints, &servinfo)) != 0) {
		throw std::runtime_error(std::string("getaddrinfo: ") + gai_strerror(rv));
	}
		
	sockfd = socket(servinfo->ai_family, servinfo->ai_socktype, servinfo->ai_protocol);
	if (sockfd < 0) {
		freeaddrinfo(servinfo);
		throw std::runtime_error("socket failed");
	}
		
	// CRITICAL: Use SO_REUSEPORT for better load distribution among workers
	if (setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) == -1) {
		close(sockfd);
		freeaddrinfo(servinfo);
		throw std::runtime_error("setsockopt SO_REUSEADDR failed");
	}
		
	#ifdef SO_REUSEPORT
	// This is the key for proper load balancing among workers
	if (setsockopt(sockfd, SOL_SOCKET, SO_REUSEPORT, &yes, sizeof(yes)) == -1) {
		std::cerr << "Warning: SO_REUSEPORT not supported, using accept mutex instead" << std::endl;
	} else {
		std::cout << "SO_REUSEPORT enabled for better worker load distribution" << std::endl;
	}
	#endif
		
	if (bind(sockfd, servinfo->ai_addr, servinfo->ai_addrlen) == -1) {
		close(sockfd);
		freeaddrinfo(servinfo);
		throw std::runtime_error("bind failed");
	}
		
	freeaddrinfo(servinfo);
		
	if (listen(sockfd, BACKLOG) == -1) {
		close(sockfd);
		throw std::runtime_error("listen failed");
	}
		
	if (fcntl(sockfd, F_SETFL, O_NONBLOCK) == -1) {
		close(sockfd);
		throw std::runtime_error("fcntl failed");
	}
		
	if (!_eventPoller.addFd(sockfd, true, false)) {
		close(sockfd);
		throw std::runtime_error("Failed to add server socket to event poller");
	}
		
	_serverSockets[sockfd] = std::make_pair(atoi(param.second.c_str()), param.first);
	std::cout << "Server listening on " << param.first << ":" << param.second 
			  << " (fd=" << sockfd << ")" << std::endl;
}

bool Server::isServerSocket(int fd) {
	return (_serverSockets.find(fd) != _serverSockets.end());
}

void Server::acceptNewConnections(int serverFd) {
	struct sockaddr_in clientAddr;
	socklen_t clientLen = sizeof(clientAddr);
	int clientFd;
	int acceptCount = 0;
	const int MAX_ACCEPT_PER_ITERATION = 10;

	while (acceptCount < MAX_ACCEPT_PER_ITERATION) {
		clientFd = accept(serverFd, reinterpret_cast<sockaddr *>(&clientAddr), &clientLen);
		if (clientFd < 0) {
			if (errno != EAGAIN && errno != EWOULDBLOCK) {
				std::cerr << "Worker " << getpid() << " - Accept error: " << strerror(errno) << std::endl;
			}
			break;
		}
		acceptCount++;
		if (fcntl(clientFd, F_SETFL, O_NONBLOCK) == -1) {
			close(clientFd);
			continue;
		}
		if (!_eventPoller.addFd(clientFd, true, false)) {
			close(clientFd);
			continue;
		}
		ClientConnection conn;
		conn.fd = clientFd;
		conn.serverFd = serverFd;
		conn.state = READING_HEADERS;
		conn.lastActivity = time(NULL);
		conn.keepAlive = false;
		conn.writeOffset = 0;
		_connections[clientFd] = conn;
		std::cout << "Worker " << getpid() << " accepted connection: fd=" << clientFd 
				  << " (total: " << _connections.size() << ")" << std::endl;
	}
}

void Server::handleConnectionRead(int clientFd) {
	std::map<int, ClientConnection>::iterator it = _connections.find(clientFd);
	if (it == _connections.end()) {
		return ;
	}
	ClientConnection &conn = it->second;
	char buffer[BUFFER_SIZE];
	ssize_t bytes = recv(clientFd, buffer, BUFFER_SIZE - 1, 0);
	if (bytes < 0) {
		closeConnection(clientFd);
		return ;
	}
	if (bytes == 0) {
		closeConnection(clientFd);
		return ;
	}
	conn.lastActivity = time(NULL);
	// Check if buffer is getting too large (prevent memory exhaustion)
	const size_t MAX_HEADER_SIZE = 8192; // 8KB for headers
	if (conn.state == READING_HEADERS && 
		conn.readBuffer.length() + bytes > MAX_HEADER_SIZE) {
		sendErrorAndClose(clientFd, 431); // Request Header Fields Too Large
		return;
	}
	conn.readBuffer.append(buffer, bytes);
	if (conn.state == READING_HEADERS) {
		size_t headerEnd = conn.readBuffer.find("\r\n\r\n");
		if (headerEnd != std::string::npos) {
			// Headers are complete, parse them
			conn.headers = conn.readBuffer.substr(0, headerEnd);
			conn.headerEndPos = headerEnd + 4;
			// Parse request line (first line)
			size_t firstLineEnd = conn.headers.find("\r\n");
			if (firstLineEnd != std::string::npos) {
				std::string requestLine = conn.headers.substr(0, firstLineEnd);
				std::istringstream iss(requestLine);
				iss >> conn.method >> conn.uri >> conn.httpVersion;
			}
			// Check for Transfer-Encoding: chunked
			std::string transferEncoding = getHeaderValue(conn.headers, "Transfer-Encoding");
			if (!transferEncoding.empty() && 
				transferEncoding.find("chunked") != std::string::npos) {
				conn.isChunked = true;
				conn.contentLength = -1;
				conn.state = READING_BODY;
				// TODO: Implement chunked reading later
				return ;
			}
			// Parse Content-Length
			std::string contentLengthStr = getHeaderValue(conn.headers, "Content-Length");
			if (!contentLengthStr.empty()) {
				if (!parseContentLength(contentLengthStr, conn.contentLength)) {
					sendErrorAndClose(clientFd, 400); // Bad Request
					return ;
				}
				// Check against max body size IMMEDIATELY
				if (conn.contentLength > conn.maxBodySize) {
					sendErrorAndClose(clientFd, 413); // Payload Too Large
					return ;
				}
				// Check if we already have the full body
				size_t bodyStart = conn.headerEndPos;
				size_t bodyReceived = conn.readBuffer.length() - bodyStart;
				conn.bodyBytesRead = bodyReceived;
				
				if (bodyReceived >= static_cast<size_t>(conn.contentLength)) {
					// Complete request received
					conn.state = PROCESSING;
					ProcessRequest(conn);
				}
				else {
					// Need more body data
					conn.state = READING_BODY;
				}
			}
			else {
				// No Content-Length and no chunked encoding
				// Request is complete (GET, DELETE, etc.)
				conn.contentLength = 0;
				conn.state = PROCESSING;
				ProcessRequest(conn);
			}
		}
	}
	else if (conn.state == READING_BODY) {
		if (conn.isChunked) {
			// TODO: Handle chunked transfer encoding
			return ;
		}
		size_t bodyStart = conn.headerEndPos;
		size_t bodyReceived = conn.readBuffer.length() - bodyStart;
		conn.bodyBytesRead = bodyReceived;
		if (conn.contentLength > conn.maxBodySize) {
			sendErrorAndClose(clientFd, 413);
			return ;
		}
		if (bodyReceived >= static_cast<size_t>(conn.contentLength)) {
			conn.state = PROCESSING;
			ProcessRequest(conn);
		}
	}
}

void Server::handleConnectionWrite(int clientFd) {
	std::map<int, ClientConnection>::iterator it = _connections.find(clientFd);
	if (it == _connections.end()) {
		return ;
	}
	ClientConnection &conn = it->second;
	if (conn.writeBuffer.empty() || conn.state != WRITING_RESPONSE) {
		return ;
	}
	const char *data = conn.writeBuffer.c_str() + conn.writeOffset;
	size_t remaining = conn.writeBuffer.length() - conn.writeOffset;
	ssize_t sent = send(clientFd, data, remaining, 0);
	if (sent < 0) {
		if (errno != EAGAIN && errno != EWOULDBLOCK) {
			closeConnection(clientFd);
		}
		return ;
	}
	conn.writeOffset += sent;
	conn.lastActivity = time(NULL);
	if (conn.writeOffset >= conn.writeBuffer.length()) {
		if (conn.keepAlive) {
			conn.readBuffer.clear();
			conn.writeBuffer.clear();
			conn.writeOffset = 0;
			conn.state = READING_HEADERS;
			_eventPoller.modifyFd(clientFd, true, false);
		}
		else {
			closeConnection(clientFd);
		}
	}
}

void Server::closeConnection(int clientFd) {
	_eventPoller.removeFd(clientFd);
	_connections.erase(clientFd);
	close(clientFd);
	std::cout << "Worker " << getpid() << " closed connection: fd=" << clientFd 
			  << " (remaining: " << _connections.size() << ")" << std::endl;
}

void Server::ProcessRequest(ClientConnection &conn) {
	try {
		HttpRequest request(conn.readBuffer);
		ServerConfig config = findServerConfig(conn.serverFd, request.headers["Host"]);
		std::cout << "Worker " << getpid() << " processing " 
				  << request.requestLine.method << " " << request.requestLine.uri << std::endl;
		std::map<std::string, std::string>::iterator connHeader = request.headers.find("Connection");

		/* debugging */
		std::cout << "+++" << std::endl;
		for (;connHeader != request.headers.end(); connHeader++) {
			std::cout << "[ " << connHeader->first << " ]" << " [ " << connHeader->second << " ]" << std::endl;
		}
		std::cout << "+++" << std::endl;
		/* debugging */

		if (connHeader != request.headers.end()) {
			conn.keepAlive = (connHeader->second == "keep-alive");
		}
		else {
			conn.keepAlive = (request.requestLine.version == "HTTP/1.1");
		}
		std::string response = generateResponse(request, config);
		conn.writeBuffer = response;
		conn.writeOffset = 0;
		conn.state = WRITING_RESPONSE;
		_eventPoller.modifyFd(conn.fd, false, true);
		
	}
	catch (const std::exception &e) {
		std::cerr << "Worker " << getpid() << " - Error processing request: " << e.what() << std::endl;
		std::string errorResponse = buildHttpResponse(500, "text/html", 
			"<html><body><h1>500 Internal Server Error</h1></body></html>");
		conn.writeBuffer = errorResponse;
		conn.writeOffset = 0;
		conn.state = WRITING_RESPONSE;
		conn.keepAlive = false;
		_eventPoller.modifyFd(conn.fd, false, true);
	}
}

std::string Server::generateResponse(const HttpRequest &request, const ServerConfig &config) {
	Location location = findLocation(config, request.requestLine.uri);
	std::cout << "=== Location ===" << std::endl;
	location.printLocationConfig();
	if (!location.allowedMethods.empty() && 
		location.allowedMethods.find(request.requestLine.method) == location.allowedMethods.end()) {
		return (buildHttpResponse(405, "text/html", 
			"<html><body><h1>405 Method Not Allowed</h1></body></html>"));
	}
	if (request.requestLine.method == "GET") {
		return (handleGetRequest(request.requestLine.uri, config));
	}
	else if (request.requestLine.method == "POST") {
		return (handlePostRequest(request.requestLine.uri, request.body, config));
	}
	/* 
		Should add handleDeleteRequest 
	*/
	return (buildHttpResponse(501, "text/html", 
		"<html><body><h1>501 Not Implemented</h1></body></html>"));
}

static std::string	percentDecode(const std::string &s) {
	std::string	out;

	for (size_t i = 0; i < s.size(); i++) {
		if (s[i] == '%' && i + 2 < s.size() && std::isxdigit(s[i + 1]) && std::isxdigit(s[i + 2])) {
			int hi = std::toupper(s[i + 1]);
			int lo = std::toupper(s[i + 2]);
			hi = (hi >= 'A') ? (hi - 'A' + 10) : (hi - '0');
			lo = (lo >= 'A') ? (lo - 'A' + 10) : (lo - '0');
			out += static_cast<char>((hi << 4) | lo);
			i += 2;
		}
		else {
			out += s[i];
		}
	}
	return (out);
}

std::string	Server::normalize(const std::string &path) {
	std::vector<std::string>	parts;
	std::string					segment;
	std::istringstream			ss(path);

	while (std::getline(ss, segment, '/')) {
		if (segment.empty() || segment == ".") {
			continue ;
		}
		if (segment == "..") {
			if (!parts.empty()) {
				parts.pop_back();
			}
			continue ;
		}
		parts.push_back(percentDecode(segment));
	}
	std::string	result;
	for (size_t i = 0; i < parts.size(); i++) {
		result += "/" + parts[i];
	}
	if (result.empty()) {
		result = "/";
	}
	return (result);
}

std::string Server::handleGetRequest(const std::string &path, const ServerConfig &config) {
	std::string	root = config.root;
	if (!root.empty() && root[root.size() - 1] == '/') {
		root.erase(root.size() - 1);
	}
	if (root.empty()) {
		root = "var/www/html";
	}
	std::string	normalizedPath = normalize(path);
	if (normalizedPath.empty() || normalizedPath[0] != '/') {
		normalizedPath = std::string("/") + normalizedPath;
	}
	std::string	fullPath = root + normalizedPath;
	struct stat	info;
	if (stat(fullPath.c_str(), &info)) {
		
	}
	return ("/");
}

std::string Server::handlePostRequest(const std::string &path, const std::string &body, const ServerConfig &config) {
	// Simple echo response for testing
	(void) config;
	std::ostringstream response;
	std::ostringstream  responseBody;
	responseBody << "<html><body><h1>POST recieved by worker " << getpid() << "</h1>" << "<p>Path: " << path
	<< "</p>" << "<p>Body length: " << body.length() << "</p>" << "</body></html>";
	std::string length = responseBody.str();
	response << getStatusLine(200);
	response << "Content-Type: text/html\r\n";
	response << "Content-Length: " << length.length() << "\r\n";
	response << "X-Worker-PID: " << getpid() << "\r\n";
	response << "\r\n";
	response << length;
		
	return (response.str());
}

// Keep existing utility methods unchanged...
Location Server::findLocation(const ServerConfig &config, const std::string &path) {
	Location loc;
	size_t bestMatchLength = 0;
		
	for (size_t i = 0; i < config.locations.size(); i++) {
		const Location &current = config.locations[i];
		if (path.find(current.path) == 0) {
			if (current.path.length() > bestMatchLength) {
				bestMatchLength = current.path.length();
				loc = current;
			}
		}
	}
		
	// If no location matched, use server defaults
	if (bestMatchLength == 0) {
		loc.root = config.root;
		loc.index = config.index;
		loc.ClientMaxBodySize = config.ClientMaxBodySize;
		loc.allowedMethods.insert("GET");
	}
		
	return loc;
}

// void Server::cleanupIdleConnections() {
//	 time_t now = time(NULL);
//	 std::vector<int> toClose;
//	 const int IDLE_TIMEOUT = 30;  // 30 seconds

//	 for (std::map<int, ClientConnection>::iterator it = _connections.begin(); 
//		  it != _connections.end(); ++it) {
//		 if (now - it->second.lastActivity > IDLE_TIMEOUT) {
//			 toClose.push_back(it->first);
//		 }
//	 }
		
//	 for (size_t i = 0; i < toClose.size(); i++) {
//		 std::cout << "Worker " << getpid() << " closing idle connection: fd=" << toClose[i] << std::endl;
//		 closeConnection(toClose[i]);
//	 }
// }

void Server::init() {
	setupSockets();
	signal(SIGINT, signalHandler);
	signal(SIGTERM, signalHandler);
	signal(SIGPIPE, SIG_IGN);
}

void Server::logMessage(std::ostringstream &oss) {
	if (file.is_open()) {
		file << "[" << time(NULL) << "] " << oss.str() << std::endl;
		file.flush();
	}
	oss.str("");
	oss.clear();
}

void Server::spawnWorkers() {
	std::ostringstream oss;
	pid_t pid;

	oss << "=== Master: Spawning " << numWorkers << " worker processes... ===";
	logMessage(oss);
		
	for (int i = 0; i < numWorkers; i++) {
		pid = fork();
		
		if (pid == -1) {
			throw std::runtime_error("fork failed");
		}
		else if (pid == 0) {
			// Child process
			oss << "Worker " << getpid() << " started (worker #" << i << ")";
			logMessage(oss);
			
			isMaster = false;
			workerPids.clear();
			
			// Reinitialize event poller for child
			try {
				_eventPoller.reinit();
			} catch (const std::exception &e) {
				oss << "Worker " << getpid() << ": Failed to reinit event poller: " << e.what();
				logMessage(oss);
				exit(EXIT_FAILURE);
			}
			
			// Re-add server sockets to event poller
			for (std::map<int, std::pair<int, std::string> >::iterator it = _serverSockets.begin();
				 it != _serverSockets.end(); ++it) {
				if (!_eventPoller.addFd(it->first, true, false)) {
					oss << "Worker " << getpid() << ": Failed to add server socket fd=" << it->first;
					logMessage(oss);
					exit(EXIT_FAILURE);
				}
			}
			
			// Run the worker event loop
			runWorker();
			exit(EXIT_SUCCESS);
		}
		
		// Parent process
		workerPids.push_back(pid);
		oss << "Master: Spawned worker process " << pid << " (worker #" << i << ")";
		logMessage(oss);
	}
		
	oss << "Master: All " << numWorkers << " workers spawned successfully";
	logMessage(oss);
}

void Server::monitorWorkers() {
	std::ostringstream oss;
	int status;
	pid_t result;
	pid_t newPid;

	oss << "Master: Monitoring " << workerPids.size() << " workers...";
	logMessage(oss);
		
	while (!g_shutdown) {
		sleep(1);
		
		for (size_t i = 0; i < workerPids.size(); i++) {
			result = waitpid(workerPids[i], &status, WNOHANG);
			
			if (result > 0) {
				// Worker died
				if (WIFEXITED(status)) {
					oss << "Master: Worker " << workerPids[i] << " exited with status " << WEXITSTATUS(status);
				} else if (WIFSIGNALED(status)) {
					oss << "Master: Worker " << workerPids[i] << " killed by signal " << WTERMSIG(status);
				}
				logMessage(oss);
				
				if (g_shutdown) {
					continue;
				}
				
				// Respawn worker
				oss << "Master: Respawning worker to replace " << workerPids[i];
				logMessage(oss);
				
				newPid = fork();
				if (newPid == -1) {
					oss << "Master: Failed to respawn worker: " << strerror(errno);
					logMessage(oss);
					continue;
				}
				else if (newPid == 0) {
					// New worker child
					isMaster = false;
					workerPids.clear();
					
					try {
						_eventPoller.reinit();
					} catch (const std::exception& e) {
						exit(EXIT_FAILURE);
					}
					
					for (std::map<int, std::pair<int, std::string> >::iterator it = _serverSockets.begin();
						 it != _serverSockets.end(); ++it) {
						if (!_eventPoller.addFd(it->first, true, false)) {
							exit(EXIT_FAILURE);
						}
					}
					
					runWorker();
					exit(EXIT_SUCCESS);
				}
				
				workerPids[i] = newPid;
				oss << "Master: Respawned worker process " << newPid;
				logMessage(oss);
			}
		}
	}
}

void Server::runMaster() {
	std::ostringstream oss;
		
	oss << "Master process " << getpid() << " starting...";
	logMessage(oss);
		
	spawnWorkers();
	monitorWorkers();
		
	// Graceful shutdown
	oss << "Master: Initiating graceful shutdown...";
	logMessage(oss);
		
	for (size_t i = 0; i < workerPids.size(); i++) {
		kill(workerPids[i], SIGTERM);
	}
		
	// Wait for all workers to exit
	for (size_t i = 0; i < workerPids.size(); i++) {
		waitpid(workerPids[i], NULL, 0);
		oss << "Master: Worker " << workerPids[i] << " terminated";
		logMessage(oss);
	}

	oss << "Master process shutting down";
	logMessage(oss);
}

void Server::runWorker() {
	std::ostringstream oss;
	std::vector<Event> events;
	// time_t lastCleanup = time(NULL);
	// const int CLEANUP_INTERVAL = 10;  // Cleanup every 10 seconds
		
	oss << "Worker " << getpid() << " entering event loop...";
	logMessage(oss);
		
	while (!g_shutdown) {
		int n = _eventPoller.waitEvent(events, 100);
		
		if (n < 0) {
			if (errno == EINTR) {
				continue;
			}
			break;
		}
		for (size_t i = 0; i < events.size(); i++) {
			Event &e = events[i];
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
		
		// Periodic cleanup
		// time_t now = time(NULL);
		// if (now - lastCleanup > CLEANUP_INTERVAL) {
		//	 cleanupIdleConnections();
		//	 lastCleanup = now;
		// }
	}
	oss << "Worker " << getpid() << " cleaning up connections...";
	logMessage(oss);
	std::map<int, ClientConnection>::iterator it = _connections.begin();
	while (it != _connections.end()) {
		closeConnection(it->first);
		it = _connections.begin();
	}
	oss << "Worker " << getpid() << " shutting down";
	logMessage(oss);
}

void Server::run() {
	if (isMaster) {
		runMaster();
	} else {
		runWorker();
	}
}

void Server::stop() {
	g_shutdown = 1;
}

size_t Server::getActivateConnections() const {
	return _connections.size();
}

// Keep all other utility methods unchanged...
std::string Server::getErrorPage(int statusCode, ServerConfig &config) {
	std::map<int, std::string>::iterator it = config.errorPage.find(statusCode);
	if (it != config.errorPage.end()) {
		std::ifstream file(it->second.c_str());
		if (file.is_open()) {
			std::string content((std::istreambuf_iterator<char>(file)), 
							   std::istreambuf_iterator<char>());
			file.close();
			return content;
		}
	}
	std::ostringstream oss;
	oss << statusCode;
	return "<html><body><h1>Error " + oss.str() + "</h1></body></html>";
}

ServerConfig Server::findServerConfig(int serverFd, const std::string &hostHeader) {
	std::pair<int, std::string> serverInfo = _serverSockets[serverFd];
	std::ostringstream portStr;
	portStr << serverInfo.first;
	std::pair<std::string, std::string> key = std::make_pair(serverInfo.second, portStr.str());
		
	std::map<std::pair<std::string, std::string>, std::vector<ServerConfig> >::const_iterator it = 
		_conf.getConfRegister().find(key);

	if (it == _conf.getConfRegister().end()) {
		throw std::runtime_error("Server configuration not found");
	}
		
	const std::vector<ServerConfig> &configs = it->second;
	if (hostHeader.empty() || configs.size() == 1) {
		return configs[0];
	}
		
	std::string hostName = hostHeader;
	size_t colonPos = hostName.find(':');
	if (colonPos != std::string::npos) {
		hostName = hostName.substr(0, colonPos);
	}
		
	for (size_t i = 0; i < configs.size(); i++) {
		const ServerConfig &config = configs[i];
		if (config.serverNames.find(hostName) != config.serverNames.end()) {
			return config;
		}
	}
		
	return configs[0];
}

std::string Server::getStatusLine(int statusCode) {
	switch (statusCode) {
		case 200: return "HTTP/1.1 200 OK\r\n";
		case 201: return "HTTP/1.1 201 Created\r\n";
		case 204: return "HTTP/1.1 204 No Content\r\n";
		case 301: return "HTTP/1.1 301 Moved Permanently\r\n";
		case 302: return "HTTP/1.1 302 Found\r\n";
		case 304: return "HTTP/1.1 304 Not Modified\r\n";
		case 400: return "HTTP/1.1 400 Bad Request\r\n";
		case 403: return "HTTP/1.1 403 Forbidden\r\n";
		case 404: return "HTTP/1.1 404 Not Found\r\n";
		case 405: return "HTTP/1.1 405 Method Not Allowed\r\n";
		case 413: return "HTTP/1.1 413 Payload Too Large\r\n";
		case 500: return "HTTP/1.1 500 Internal Server Error\r\n";
		case 501: return "HTTP/1.1 501 Not Implemented\r\n";
		case 502: return "HTTP/1.1 502 Bad Gateway\r\n";
		case 503: return "HTTP/1.1 503 Service Unavailable\r\n";
		default: return "HTTP/1.1 500 Internal Server Error\r\n";
	}
}

std::string Server::serverRequest(const ServerConfig &config, const Location *loc, const HttpRequest& req) {
	(void)config;
	(void)loc;
	(void)req;
	return "Server response";
}

std::string Server::buildHttpResponse(int statusCode, const std::string &contentType, const std::string &body) {
	std::string response = getStatusLine(statusCode);
	response += "Content-Type: " + contentType + "\r\n";
	std::ostringstream oss;
	oss << body.length();
	response += "Content-Length: " + oss.str() + "\r\n";
	response += "\r\n";
	response += body;
	return response;
}

std::string Server::getContentType(const std::string &fileName) {
	if (fileName.find(".html") != std::string::npos) return "text/html";
	if (fileName.find(".css") != std::string::npos) return "text/css";
	if (fileName.find(".js") != std::string::npos) return "application/javascript";
	if (fileName.find(".png") != std::string::npos) return "image/png";
	if (fileName.find(".jpg") != std::string::npos) return "image/jpeg";
	if (fileName.find(".gif") != std::string::npos) return "image/gif";
	return "text/plain";
}
