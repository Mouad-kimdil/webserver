#include "../includes/Server.hpp"
#include <dirent.h>
#include <sys/stat.h>

volatile sig_atomic_t g_shutdown = 0;

void signalHandler(int sig) {
	std::cout << "=== sigHandler ===" << std::endl;
    if (sig == SIGINT || sig == SIGTERM) {
        g_shutdown = 1;
    }
}

Server::Server(const std::string &ConfigPath) :
    _configPath(ConfigPath), _conf(ConfigPath),
    _eventPoller(), numWorkers(4), isMaster(true), _logsInitialized(false)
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
	_conf.printServersConfig();
}

Server::~Server() {
    // Cleanup will be done in stop()
}

void Server::setupSockets() {
    std::map<std::pair<int, std::string>, std::vector<ServerConfig> > configs = _conf.getConfigList();
    WebServeUtils::mapConfIter it;

    for (it = configs.begin(); it != configs.end(); it++) {
        const std::vector<ServerConfig> &serverconfigs = it->second;
        if (!serverconfigs.empty()) {
            setupSocket(serverconfigs[0]);
        }
    }
}

void Server::setupSocket(const ServerConfig &config) {
    struct addrinfo hints, *servinfo;
    int sockfd, yes = 1, rv;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;
    
    if ((rv = getaddrinfo(config.host.c_str(), config.listen.c_str(), &hints, &servinfo)) != 0) {
        throw std::runtime_error(std::string("getaddrinfo: ") + gai_strerror(rv));
    }
    
    sockfd = socket(servinfo->ai_family, servinfo->ai_socktype, servinfo->ai_protocol);
    if (sockfd < 0) {
        freeaddrinfo(servinfo);
        ThrowIfNegative(sockfd, "socket");
    }
    
    if (setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) == -1) {
        close(sockfd);
        freeaddrinfo(servinfo);
        throw std::runtime_error("setsockopt failed");
    }
    
    if (bind(sockfd, servinfo->ai_addr, servinfo->ai_addrlen) == -1) {
        close(sockfd);
        freeaddrinfo(servinfo);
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
    std::cout << "Server listening on " << config.host << ":" << config.listen << std::endl;
}

bool Server::isServerSocket(int fd) {
    return (_serverSockets.find(fd) != _serverSockets.end());
}

void Server::acceptNewConnections(int serverFd) {
    struct sockaddr_in clientAddr;
    socklen_t clientLen = sizeof(clientAddr);
    int clientFd;

    while (true) {
        clientFd = accept(serverFd, reinterpret_cast<sockaddr *>(&clientAddr), &clientLen);
        if (clientFd < 0) {
            if (errno != EAGAIN && errno != EWOULDBLOCK) {
                std::cerr << "Accept error: " << strerror(errno) << std::endl;
            }
            break;
        }
        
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
        conn.requestCount = 0;
        conn.writeOffset = 0;
        
        _connections[clientFd] = conn;
        std::cout << "New connection accepted: fd=" << clientFd << std::endl;
    }
}

void Server::handleConnectionRead(int clientFd) {
    std::map<int, ClientConnection>::iterator it = _connections.find(clientFd);
    if (it == _connections.end()) {
        return ;
    }
    
    ClientConnection &conn = it->second;
    char buffer[BUFFER_SIZE];
    ssize_t bytes;

    bytes = recv(clientFd, buffer, BUFFER_SIZE - 1, 0);
    if (bytes < 0) {
        if (errno != EAGAIN && errno != EWOULDBLOCK) {
            closeConnection(clientFd);
        }
        return;
    }
    
    if (bytes == 0) {
        closeConnection(clientFd);
        return;
    }
    
    buffer[bytes] = '\0';
    conn.readBuffer.append(buffer, bytes);
    conn.lastActivity = time(NULL);
    
    // Check for complete headers
    if (conn.state == READING_HEADERS) {
        size_t headerEnd = conn.readBuffer.find("\r\n\r\n");
        if (headerEnd != std::string::npos) {
            // Parse Content-Length if present
            size_t contentLengthPos = conn.readBuffer.find("Content-Length:");
            if (contentLengthPos != std::string::npos) {
                size_t valueStart = contentLengthPos + 15;
                size_t valueEnd = conn.readBuffer.find("\r\n", valueStart);
                if (valueEnd != std::string::npos) {
                    std::string lengthStr = conn.readBuffer.substr(valueStart, valueEnd - valueStart);
                    int contentLength = atoi(lengthStr.c_str());
                    size_t totalExpected = headerEnd + 4 + contentLength;
                    
                    if (conn.readBuffer.length() >= totalExpected) {
                        conn.state = PROCESSING;
                        ProcessRequest(conn);
                    } else {
                        conn.state = READING_BODY;
                    }
                } else {
                    conn.state = PROCESSING;
                    ProcessRequest(conn);
                }
            } else {
                conn.state = PROCESSING;
                ProcessRequest(conn);
            }
        }
    }
    else if (conn.state == READING_BODY) {
        // Continue reading body
        size_t headerEnd = conn.readBuffer.find("\r\n\r\n");
        size_t contentLengthPos = conn.readBuffer.find("Content-Length:");
        if (contentLengthPos != std::string::npos && headerEnd != std::string::npos) {
            size_t valueStart = contentLengthPos + 15;
            size_t valueEnd = conn.readBuffer.find("\r\n", valueStart);
            if (valueEnd != std::string::npos) {
                std::string lengthStr = conn.readBuffer.substr(valueStart, valueEnd - valueStart);
                int contentLength = atoi(lengthStr.c_str());
                size_t totalExpected = headerEnd + 4 + contentLength;
                
                if (conn.readBuffer.length() >= totalExpected) {
                    conn.state = PROCESSING;
                    ProcessRequest(conn);
                }
            }
        }
    }
}

void Server::handleConnectionWrite(int clientFd) {
    std::map<int, ClientConnection>::iterator it = _connections.find(clientFd);
    if (it == _connections.end()) {
        return;
    }
    
    ClientConnection &conn = it->second;
    if (conn.writeBuffer.empty() || conn.state != WRITING_RESPONSE) {
        return;
    }
    
    const char *data = conn.writeBuffer.c_str() + conn.writeOffset;
    size_t remaining = conn.writeBuffer.length() - conn.writeOffset;
    ssize_t sent = send(clientFd, data, remaining, 0);
    
    if (sent < 0) {
        if (errno != EAGAIN && errno != EWOULDBLOCK) {
            closeConnection(clientFd);
        }
        return;
    }
    
    conn.writeOffset += sent;
    conn.lastActivity = time(NULL);
    
    if (conn.writeOffset >= conn.writeBuffer.length()) {
        if (conn.keepAlive && conn.requestCount < 100) {
            // Reset for next request
            conn.readBuffer.clear();
            conn.writeBuffer.clear();
            conn.writeOffset = 0;
            conn.state = READING_HEADERS;
            conn.requestCount++;
            _eventPoller.modifyFd(clientFd, true, false);
        } else {
            closeConnection(clientFd);
        }
    }
}

void Server::closeConnection(int clientFd) {
    _eventPoller.removeFd(clientFd);
    _connections.erase(clientFd);
    _idleConnections.erase(clientFd);
    close(clientFd);
    std::cout << "Connection closed: fd=" << clientFd << std::endl;
}

void Server::ProcessRequest(ClientConnection &conn) {
    try {
        HttpRequest request(conn.readBuffer);
        ServerConfig config = findServerConfig(conn.serverFd, request.headers["Host"]);
        
        // Check for keep-alive
        std::map<std::string, std::string>::iterator connHeader = request.headers.find("Connection");
        if (connHeader != request.headers.end()) {
            conn.keepAlive = (connHeader->second == "keep-alive");
        } else {
            conn.keepAlive = (request.requestLine.version == "HTTP/1.1");
        }
        
        std::string response = generateResponse(request, config);
        
        conn.writeBuffer = response;
        conn.writeOffset = 0;
        conn.state = WRITING_RESPONSE;
        _eventPoller.modifyFd(conn.fd, false, true);
        
    } catch (const std::exception &e) {
        std::cerr << "Error processing request: " << e.what() << std::endl;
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
    // Find matching location
    Location location = findLocation(config, request.requestLine.uri);
    
    // Check if method is allowed
    if (!location.allowedMethods.empty() && 
        location.allowedMethods.find(request.requestLine.method) == location.allowedMethods.end()) {
        return buildHttpResponse(405, "text/html", 
            "<html><body><h1>405 Method Not Allowed</h1></body></html>");
    }
    
    // Handle different methods
    if (request.requestLine.method == "GET") {
        return handleGetRequest(request.requestLine.uri, config);
    } else if (request.requestLine.method == "POST") {
        return handlePostRequest(request.requestLine.uri, request.body, config);
    }
    // } else if (request.requestLine.method == "DELETE") {
    //     return handleDeleteRequest(request.requestLine.uri, config);
    // }
    
    return buildHttpResponse(501, "text/html", 
        "<html><body><h1>501 Not Implemented</h1></body></html>");
}

std::string Server::handleGetRequest(const std::string &path, const ServerConfig &config) {
    std::string filePath = config.root + path;
    
    // Check if it's a directory
    struct stat st;
    if (stat(filePath.c_str(), &st) == 0) {
        if (S_ISDIR(st.st_mode)) {
            // Try index files
            for (std::set<std::string>::iterator it = config.index.begin(); 
                 it != config.index.end(); ++it) {
                std::string indexPath = filePath + "/" + *it;
                if (access(indexPath.c_str(), R_OK) == 0) {
                    filePath = indexPath;
                    break;
                }
            }
            
            // If still a directory and autoindex is enabled, generate directory listing
            // if (stat(filePath.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
            //     return generateDirectoryListing(filePath, path);
            // }
        }
    }
    
    // Try to open and read the file
    std::ifstream file(filePath.c_str(), std::ios::binary);
    if (!file.is_open()) {
        return buildHttpResponse(404, "text/html", getErrorPage(404, const_cast<ServerConfig&>(config)));
    }
    
    std::string content((std::istreambuf_iterator<char>(file)), 
                        std::istreambuf_iterator<char>());
    file.close();
    
    std::string contentType = getContentType(filePath);
    return buildHttpResponse(200, contentType, content);
}

std::string Server::handlePostRequest(const std::string &path, const std::string &body, 
                                      const ServerConfig &config) {
    (void) config;
    // Basic POST handling - you can expand this based on your needs
    std::cout << "POST request to: " << path << std::endl;
    std::cout << "Body: " << body << std::endl;
    
    // Here you would typically:
    // 1. Check if uploads are allowed
    // 2. Save uploaded files
    // 3. Process form data
    // 4. Execute CGI if needed
    
    std::string response = "<html><body><h1>POST Request Received</h1>";
    response += "<p>Path: " + path + "</p>";
    response += "<p>Body length: " + WebServeUtils::toString(body.length()) + "</p>";
    response += "</body></html>";
    
    return buildHttpResponse(200, "text/html", response);
}

Location Server::findLocation(const ServerConfig &config, const std::string &path) {
    Location bestMatch;
    size_t bestMatchLength = 0;
    
    for (size_t i = 0; i < config.locations.size(); i++) {
        const Location &loc = config.locations[i];
        if (path.find(loc.path) == 0) {
            if (loc.path.length() > bestMatchLength) {
                bestMatch = loc;
                bestMatchLength = loc.path.length();
            }
        }
    }
    
    // If no location matched, create default
    if (bestMatchLength == 0) {
        bestMatch.path = "/";
        bestMatch.root = config.root;
        bestMatch.allowedMethods.insert("GET");
        bestMatch.allowedMethods.insert("POST");
        bestMatch.index = config.index;
    }
    
    return bestMatch;
}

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
    
    // Default error pages
    std::string title = WebServeUtils::toString(statusCode);
    if (statusCode == 404) title += " Not Found";
    else if (statusCode == 403) title += " Forbidden";
    else if (statusCode == 405) title += " Method Not Allowed";
    else if (statusCode == 500) title += " Internal Server Error";
    
    return "<html><body><h1>" + title + "</h1></body></html>";
}

ServerConfig Server::findServerConfig(int serverFd, const std::string &hostHeader) {
    std::pair<int, std::string> serverInfo = _serverSockets[serverFd];
    std::pair<int, std::string> key = std::make_pair(serverInfo.first, serverInfo.second);

    std::map<std::pair<int, std::string>, std::vector<ServerConfig> >::const_iterator it = 
        _conf.getConfigList().find(key);
    
    if (it == _conf.getConfigList().end()) {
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

std::string Server::buildHttpResponse(int statusCode, const std::string &contentType, 
                                      const std::string &body) {
    std::string response = getStatusLine(statusCode);
    response += "Content-Type: " + contentType + "\r\n";
    response += "Content-Length: " + WebServeUtils::toString(body.length()) + "\r\n";
    response += "Connection: close\r\n";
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

// void Server::cleanupIdleConnections() {
//     time_t now = time(NULL);
//     std::vector<int> toClose;

//     for (std::map<int, ClientConnection>::iterator it = _connections.begin(); 
//          it != _connections.end(); ++it) {
//         if (now - it->second.lastActivity > 30) {
//             toClose.push_back(it->first);
//         }
//     }
    
//     for (size_t i = 0; i < toClose.size(); i++) {
//         std::cout << "Closing idle connection: fd=" << toClose[i] << std::endl;
//         closeConnection(toClose[i]);
//     }
// }

void Server::init() {
    setupSockets();
    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);
    signal(SIGPIPE, SIG_IGN);
}

void Server::spawnWorkers() {
	std::string fileName = "server.log";
    std::string errFileName = "server_error.log";

    if (isMaster && !_logsInitialized) {
        {
            std::ofstream t(fileName, std::ios::trunc);
            std::ofstream te(errFileName, std::ios::trunc);
            // closed on scope exit
        }
        _logsInitialized = true;
    }
	std::ofstream file(fileName, std::ios::app);
    std::ofstream errFile(errFileName, std::ios::app);

    if (!file.is_open()) {
        std::cerr << "failed to open file " << fileName << std::endl;
    }
    if (!errFile.is_open()) {
        std::cerr << "failed to open error file " << errFileName << std::endl;
    }
    file << "=== Master: Spawning " << numWorkers << " worker processes... ===" << std::endl;
    for (int i = 0; i < numWorkers; i++) {
        pid_t pid = fork();
        
        if (pid == -1) {
            std::string err = strerror(errno);
            std::cerr << "Master: fork() failed: " << err << std::endl;
            if (errFile.is_open()) {
				errFile << "Master: fork() failed: " << err << std::endl;
			}
            throw std::runtime_error("fork failed");
        }
        else if (pid == 0) {
			if (file.is_open()) {
				file << "Child process " << getpid() << " created" << std::endl;
			}
            isMaster = false;
            workerPids.clear();
			if (file.is_open()) {
				file << "Child " << getpid() << ": Reinitializing event poller..." << std::endl;
			}
            try {
                _eventPoller.reinit();
				if (file.is_open()) {
					file << "Child " << getpid() << ": Event poller reinitialized successfully" << std::endl;
				}
            }
			catch (const std::exception &e) {
                std::string what = e.what();
                std::cerr << "Child " << getpid() << ": Failed to reinit event poller: " << what << std::endl;
                if (errFile.is_open()) {
					errFile << "Child " << getpid() << ": Failed to reinit event poller: " << what << std::endl;
				}
                exit(EXIT_FAILURE);
            }
            
            if (!_eventPoller.isValid()) {
                std::string msg = "Child " + std::to_string(getpid()) + ": Event poller is invalid after reinit!";
                std::cerr << msg << std::endl;
                if (errFile.is_open()) {
					errFile << msg << std::endl;
				}
                exit(EXIT_FAILURE);
            }
			if (file.is_open()) {
				file << "Child " << getpid() << ": Re adding " << _serverSockets.size() << " server socket..." << std::endl;
			}
            for (std::map<int, std::pair<int, std::string> >::iterator it = _serverSockets.begin();
                 it != _serverSockets.end(); ++it)
			{
                if (file.is_open()) {
					file << "Child " << getpid() << " Adding server socket fd=" << it->first << std::endl;
				}
                if (!_eventPoller.addFd(it->first, true, false)) {
                    std::string msg = "Child " + std::to_string(getpid()) + ": FAILED to add server socket fd=" + std::to_string(it->first);
                    std::cerr << msg << std::endl;
                    if (errFile.is_open()) {
						errFile << msg << std::endl;
					}
                    exit(EXIT_FAILURE);
                }
				else {
					if (file.is_open()) {
						file << "Child " << getpid() << ": Successfully added server socket fd=" << it->first << std::endl;
					}
                }
            }
            if (file.is_open()) {
				file << "Child " << getpid() << ": Event poller initialized, starting worker..." << std::endl;
			}
            runWorker();
            if (file.is_open()) {
				file << "Child " << getpid() << ": Worker finished, exiting..." << std::endl;
			}
            exit(EXIT_SUCCESS);
        }
        
        workerPids.push_back(pid);
		if (file.is_open()) {
			file << "Master: Spawned worker process " << pid << " (worker #" << (i + 1) << ")" << std::endl;
		}
    }
    if (file.is_open()) {
		file << "Master: All " << numWorkers << " workers spawned successfully" << std::endl;
	}
}

void	Server::monitorWorkers() {
    std::string fileName = "server.log";
    std::string errFileName = "server_error.log";
    if (isMaster && !_logsInitialized) {
        {
            std::ofstream t(fileName, std::ios::trunc);
            std::ofstream te(errFileName, std::ios::trunc);
        }
        _logsInitialized = true;
    }
    std::ofstream file(fileName, std::ios::app);
    std::ofstream errFile(errFileName, std::ios::app);
    if (!file.is_open()) {
        std::cerr << "failed to open file " << fileName << std::endl;
    }
    if (!errFile.is_open()) {
        std::cerr << "failed to open error file " << errFileName << std::endl;
    }
    file << "=== Master: Monitoring workers... ===" << std::endl;
    while (!g_shutdown) {
        sleep(1);
        for (size_t i = 0; i < workerPids.size(); i++) {
            int status;
            pid_t result = waitpid(workerPids[i], &status, WNOHANG);
            if (result > 0) {
                if (WIFEXITED(status)) {
                    if (file.is_open()) {
						file << "Master: Worker " << workerPids[i] << " exited with status " << WEXITSTATUS(status) << std::endl;
					}
                }
                else if (WIFSIGNALED(status)) {
                    if (file.is_open()) {
						file << "Master: Worker " << workerPids[i] << " killed by signal " << WTERMSIG(status) << std::endl;
					}
                    if (errFile.is_open()) {
						errFile << "Master: Worker " << workerPids[i] << " killed by signal " << WTERMSIG(status) << std::endl;
					}
                }
                if (g_shutdown) {
                    if (file.is_open()) {
						file << "Master: Shutdown in progress..." << std::endl;
					}
                    continue ;
                }
                if (file.is_open()) {
					file << "==== Respawning Workers ====\n";
				}
                if (file.is_open()) {
					file << "Master: worker " << workerPids[i] << " died, respawning..." << std::endl;
				}
                pid_t newPid = fork();
                if (newPid == -1) {
                    std::string err = strerror(errno);
                    if (errFile.is_open()) {
						errFile << "Master: Failed to respawn worker: " << err << std::endl;
					}
                    std::cerr << "Master: Failed to respawn worker: " << err << std::endl;
                    continue;
                }
                else if (newPid == 0) {
                    if (file.is_open()) {
						file << "Respawned child process " << getpid() << " created" << std::endl;
					}
                    isMaster = false;
                    workerPids.clear();
                    try {
                        _eventPoller.reinit();
                        if (file.is_open()) {
							file << "Respawned child " << getpid() << ": Event poller reinitialized" << std::endl;
						}
                    }
                    catch (const std::exception& e) {
                        std::string what = e.what();
                        if (errFile.is_open()) {
							errFile << "Respawned child " << getpid() << ": Failed to reinit: " << what << std::endl;
						}
                        exit(EXIT_FAILURE);
                    }
                    if (file.is_open()) {
						file << "Respawned child " << getpid() << ": Re-adding server sockets..." << std::endl;
					}
                    for (std::map<int, std::pair<int, std::string> >::iterator it = _serverSockets.begin();
                         it != _serverSockets.end(); ++it)
                    {
                        if (!_eventPoller.addFd(it->first, true, false)) {
                            if (errFile.is_open()) {
								errFile << "Respawned worker failed to add server socket fd=" << it->first << std::endl;
							}
                            exit(EXIT_FAILURE);
                        }
                        else {
                            if (file.is_open()) {
								file << "Respawned child " << getpid() << ": Successfully added server socket fd=" << it->first << std::endl;
							}
                        }
                    }
                    if (file.is_open()) {
						file << "Respawned child " << getpid() << ": Starting worker...." << std::endl;
					}
                    runWorker();
                    exit(EXIT_SUCCESS);
                }
                workerPids[i] = newPid;
                if (file.is_open()) {
					file << "Master: Respawned worker process: " << newPid << std::endl;
				}
            }
        }
    }
    if (file.is_open()) {
		file << "Master: Monitor loop exiting, g_shutdown=" << g_shutdown << std::endl;
	}
    if (errFile.is_open()) {
		errFile << "Master: Monitor loop exiting, g_shutdown=" << g_shutdown << std::endl;
	}
}

void Server::runMaster() {
    std::cout << "Master process started" << std::endl;
    spawnWorkers();
    monitorWorkers();
    
    // Shutdown workers
    for (size_t i = 0; i < workerPids.size(); i++) {
        kill(workerPids[i], SIGTERM);
        waitpid(workerPids[i], NULL, 0);
    }
    std::cout << "Master process shutting down" << std::endl;
}

void Server::runWorker() {
    std::cout << "Worker process " << getpid() << " started" << std::endl;
    std::vector<Event> events;

	std::cout << "g_shutdown value: " << g_shutdown << std::endl;
    while (!g_shutdown) {
        int n = _eventPoller.waitEvent(events, 100);
        
        if (n < 0) {
            if (errno == EINTR) {
                continue ;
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
        
        // cleanupIdleConnections();
    }
    
    // Clean shutdown
    std::map<int, ClientConnection>::iterator it = _connections.begin();
    while (it != _connections.end()) {
        closeConnection(it->first);
        it = _connections.begin();
    }
    std::cout << "Worker process " << getpid() << " shutting down" << std::endl;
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