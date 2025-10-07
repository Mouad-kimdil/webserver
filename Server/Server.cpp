#include "Server.hpp"
#include "Location.hpp"
#include "RequestParser.hpp"
#include "ResponseBuilder.hpp"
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
			break ;
		}
		acceptCount++;
		if (fcntl(clientFd, F_SETFL, O_NONBLOCK) == -1) {
			close(clientFd);
			continue ;
		}
		if (!_eventPoller.addFd(clientFd, true, false)) {
			close(clientFd);
			continue ;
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
	std::map<int, ClientConnection>::iterator	it = _connections.find(clientFd);

	if (it == _connections.end()) {
		return ;
	}
	ClientConnection	&conn = it->second;
	char				buffer[BUFFER_SIZE];
	ssize_t				bytes = recv(clientFd, buffer, BUFFER_SIZE - 1, 0);
	if (bytes <= 0) {
		closeConnection(clientFd);
		return ;
	}
	conn.lastActivity = time(NULL);
	const size_t	MAX_HEADER_SIZE = 8192; // 8KB for headers
	if (conn.state == READING_HEADERS && 
		conn.readBuffer.length() + bytes > MAX_HEADER_SIZE) {
		sendErrorAndClose(clientFd, 431); // Request Header Fields Too Large
		return ;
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
				conn.chunkState = ClientConnection::READING_CHUNK_SIZE;
				conn.currentChunkSize = 0;
				conn.chunkBytesRead = 0;
				processChunkedData(conn);
				if (conn.state == PROCESSING) {
					ProcessRequest(conn);
				}
				return ;
			}
			// Parse Content-Length
			std::string contentLengthStr = getHeaderValue(conn.headers, "Content-Length");
			if (!contentLengthStr.empty()) {
				if (!parseContentLength(contentLengthStr, conn.contentLength)) {
					sendErrorAndClose(clientFd, 400); // Bad Request
					return ;
				}
				if (conn.contentLength > conn.maxBodySize) {
					sendErrorAndClose(clientFd, 413); // Payload Too Large
					return ;
				}
				size_t bodyStart = conn.headerEndPos;
				size_t bodyReceived = conn.readBuffer.length() - bodyStart;
				conn.bodyBytesRead = bodyReceived;
				if (bodyReceived >= static_cast<size_t>(conn.contentLength)) {
					conn.state = PROCESSING;
					ProcessRequest(conn);
				}
				else {
					// Need more body data
					conn.state = READING_BODY;
				}
			}
			else {
				conn.contentLength = 0;
				conn.state = PROCESSING;
				ProcessRequest(conn);
			}
		}
	}
	else if (conn.state == READING_BODY) {
		if (conn.isChunked) {
			processChunkedData(conn);
			if (conn.state == PROCESSING) {
				ProcessRequest(conn);
			}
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

void	Server::handleConnectionWrite(int clientFd) {
	std::map<int, ClientConnection>::iterator	it = _connections.find(clientFd);
	if (it == _connections.end()) {
		return ;
	}
	ClientConnection &conn = it->second;
	if (conn.writeBuffer.empty() || conn.state != WRITING_RESPONSE) {
		return ;
	}
	const char	*data = conn.writeBuffer.c_str() + conn.writeOffset;
	size_t		remaining = conn.writeBuffer.length() - conn.writeOffset;
	ssize_t		sent = send(clientFd, data, remaining, 0);
	if (sent < 0) {
		closeConnection(clientFd);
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
			conn.isChunked = false;
			conn.chunkState = ClientConnection::READING_CHUNK_SIZE;
			conn.currentChunkSize = 0;
			conn.chunkBytesRead = 0;
			conn.bodyData.clear();
			conn.contentLength = -1;
			conn.bodyBytesRead = 0;
			_eventPoller.modifyFd(clientFd, true, false);
		}
		else {
			closeConnection(clientFd);
		}
	}
}

void	Server::processChunkedData(ClientConnection &conn) {
	std::string	data = conn.readBuffer.substr(conn.headerEndPos);
	size_t		pos = 0;
	
	while (pos < data.length()) {
		if (conn.chunkState == ClientConnection::READING_CHUNK_SIZE) {
			size_t crlfPos = data.find("\r\n", pos);
			if (crlfPos == std::string::npos) {
				break ;
			}
			std::string sizeStr = data.substr(pos, crlfPos - pos);
			conn.currentChunkSize = strtol(sizeStr.c_str(), NULL, 16);
			pos = crlfPos + 2;
			if (conn.currentChunkSize == 0) {
				conn.state = PROCESSING;
				return ;
			}
			conn.chunkState = ClientConnection::READING_CHUNK_DATA;
			conn.chunkBytesRead = 0;
		}
		else {
			size_t needed = conn.currentChunkSize - conn.chunkBytesRead + 2;
			size_t available = data.length() - pos;
			if (available < needed) {
				break ;
			}
			std::string chunkData = data.substr(pos, conn.currentChunkSize - conn.chunkBytesRead);
			conn.bodyData.append(chunkData);
			pos += needed;
			conn.chunkState = ClientConnection::READING_CHUNK_SIZE;
		}
	}
	conn.readBuffer = conn.readBuffer.substr(0, conn.headerEndPos) + data.substr(pos);
}

void Server::closeConnection(int clientFd) {
	_eventPoller.removeFd(clientFd);
	_connections.erase(clientFd);
	close(clientFd);
	std::cout << "Worker " << getpid() << " closed connection: fd=" << clientFd 
			  << " (remaining: " << _connections.size() << ")" << std::endl;
}

void	Server::ProcessRequest(ClientConnection &conn) {
	try {
		HttpRequest request(conn.readBuffer);
		
		// Use chunked body data if available
		if (conn.isChunked && !conn.bodyData.empty()) {
			request.body = conn.bodyData;
		}
		
		ServerConfig config = findServerConfig(conn.serverFd, request.headers["Host"]);
		std::cout << "Worker " << getpid() << " processing " 
				  << request.requestLine.method << " " 
				  << request.requestLine.uri << std::endl;
		std::map<std::string, std::string>::iterator connHeader = 
			request.headers.find("Connection");
		if (connHeader != request.headers.end()) {
			conn.keepAlive = (connHeader->second == "keep-alive");
		}
		else {
			conn.keepAlive = true;
		}
		std::string response = generateResponse(request, config);
		conn.writeBuffer = response;
		conn.writeOffset = 0;
		conn.state = WRITING_RESPONSE;
		_eventPoller.modifyFd(conn.fd, false, true);
	}
	catch (const std::exception &e) {
		std::cerr << "Worker " << getpid() << " - Error: " << e.what() << std::endl;
		ResponseBuilder builder;
		std::string errorResponse = builder.setStatusCode(500)
			.setContentType("text/html")
			.setBody("<html><body><h1>500 Internal Server Error</h1></body></html>")
			.build();
		conn.writeBuffer = errorResponse;
		conn.writeOffset = 0;
		conn.state = WRITING_RESPONSE;
		conn.keepAlive = false;
		_eventPoller.modifyFd(conn.fd, false, true);
	}
}

std::string Server::generateResponse(const HttpRequest &request, const ServerConfig &config) {
	Location location = findLocation(config, request.requestLine.uri);
	if (!location.allowedMethods.empty() && 
		location.allowedMethods.find(request.requestLine.method) == location.allowedMethods.end()) {
		ResponseBuilder builder;
		return builder.setStatusCode(405)
			.setContentType("text/html")
			.setBody("<html><body><h1>405 Method Not Allowed</h1></body></html>")
			.build();
	}
	if (request.requestLine.method == "GET") {
		return (handleGetRequest(request.requestLine.uri, config, location));
	}
	else if (request.requestLine.method == "POST") {
		return (handlePostRequest(request.requestLine.uri, request.body, config));
	}

	ResponseBuilder builder;
	return builder.setStatusCode(501)
		.setContentType("text/html")
		.setBody("<html><body><h1>501 Not Implemented</h1></body></html>")
		.build();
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
		parts.push_back(RequestParser::urlDecode(segment));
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

std::string Server::handleGetRequest(const std::string &path, const ServerConfig &config, const Location &location) {
	(void)config;
	
	// Handle /view endpoint for file viewing
	if (path.find("/view") == 0) {
		std::string filename = "";
		size_t queryPos = path.find('?');
		if (queryPos != std::string::npos) {
			std::string query = path.substr(queryPos + 1);
			size_t filePos = query.find("file=");
			if (filePos != std::string::npos) {
				filename = RequestParser::urlDecode(query.substr(filePos + 5));
			}
		}
		
		if (filename.empty()) {
			ResponseBuilder builder;
			return builder.setStatusCode(400)
				.setContentType("text/html")
				.setBody("<html><body><h1>400 Bad Request</h1><p>Missing file parameter</p></body></html>")
				.build();
		}
		
		std::string filePath = "var/www/html/" + filename;
		std::ifstream file(filePath.c_str());
		if (!file.is_open()) {
			ResponseBuilder builder;
			return builder.setStatusCode(404)
				.setContentType("text/html")
				.setBody("<html><body><h1>404 Not Found</h1><p>File not found</p></body></html>")
				.build();
		}
		
		file.close();
		
		// Check if it's a video file
		bool isVideo = (filename.find(".mp4") != std::string::npos || 
						filename.find(".webm") != std::string::npos || 
						filename.find(".ogg") != std::string::npos ||
						filename.find(".avi") != std::string::npos ||
						filename.find(".mov") != std::string::npos);
		
		std::ostringstream responseBody;
		responseBody << "<!DOCTYPE html><html><head><title>File Viewer - " << filename << "</title>"
				 << "<style>*{margin:0;padding:0;box-sizing:border-box;}body{font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',Roboto,sans-serif;background:linear-gradient(135deg,#00bcd4 0%,#0097a7 100%);min-height:100vh;padding:20px;}"
				 << ".container{max-width:1200px;margin:0 auto;background:#1a1a2e;border-radius:16px;box-shadow:0 24px 48px rgba(0,0,0,0.3);overflow:hidden;}"
				 << ".header{background:linear-gradient(135deg,#00e5ff 0%,#00bcd4 100%);color:white;padding:30px;}"
				 << ".header h1{font-size:1.8em;margin-bottom:5px;font-weight:600;}"
				 << ".header p{font-size:1em;opacity:0.9;}"
				 << ".content{padding:30px;}"
				 << ".file-content{background:#16213e;padding:25px;border-radius:12px;border:1px solid #2a3f5f;margin-bottom:20px;text-align:center;}"
				 << ".file-content pre{color:#e0e0e0;font-family:'Courier New',monospace;font-size:14px;line-height:1.6;white-space:pre-wrap;word-wrap:break-word;margin:0;text-align:left;}"
				 << "video{max-width:100%;height:auto;border-radius:8px;}"
				 << ".back-btn{display:inline-block;background:linear-gradient(135deg,#00bcd4 0%,#0097a7 100%);color:white;padding:12px 24px;border-radius:8px;text-decoration:none;font-weight:600;transition:all 0.3s ease;}"
				 << ".back-btn:hover{transform:translateY(-2px);box-shadow:0 6px 20px rgba(0,188,212,0.5);}"
				 << "</style></head><body>"
				 << "<div class='container'><div class='header'><h1>File Viewer</h1><p>" << filename << "</p></div>"
				 << "<div class='content'><div class='file-content'>";
		
		if (isVideo) {
			std::string mimeType = "video/mp4";
			if (filename.find(".webm") != std::string::npos) mimeType = "video/webm";
			else if (filename.find(".ogg") != std::string::npos) mimeType = "video/ogg";
			responseBody << "<video controls preload='metadata' style='width:100%;max-width:800px;'><source src='/" << filename << "' type='" << mimeType << "'>Your browser does not support the video tag.</video>";
		} else {
			std::ifstream textFile(filePath.c_str());
			std::string fileContent((std::istreambuf_iterator<char>(textFile)), std::istreambuf_iterator<char>());
			textFile.close();
			// Escape HTML characters
			std::string escapedContent;
			for (size_t i = 0; i < fileContent.length(); i++) {
				char c = fileContent[i];
				if (c == '<') escapedContent += "&lt;";
				else if (c == '>') escapedContent += "&gt;";
				else if (c == '&') escapedContent += "&amp;";
				else if (c == '"') escapedContent += "&quot;";
				else escapedContent += c;
			}
			responseBody << "<pre>" << escapedContent << "</pre>";
		}
		
		responseBody << "</div><a href='/' class='back-btn'>Back to Dashboard</a></div></div></body></html>";
		
		ResponseBuilder builder;
		return builder.setStatusCode(200)
			.setContentType("text/html")
			.setBody(responseBody.str())
			.build();
	}
	
	// Handle /test endpoint with query parameters
	if (path.find("/test") == 0) {
		std::string queryParams = "";
		size_t queryPos = path.find('?');
		if (queryPos != std::string::npos) {
			queryParams = RequestParser::urlDecode(path.substr(queryPos + 1));
		}
		
		std::ostringstream responseBody;
		responseBody << "<!DOCTYPE html><html><head><title>GET Request - WebServer</title>"
				 << "<style>*{margin:0;padding:0;box-sizing:border-box;}body{font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',Roboto,sans-serif;background:linear-gradient(135deg,#00bcd4 0%,#0097a7 100%);min-height:100vh;padding:40px 20px;}"
				 << ".container{max-width:800px;margin:0 auto;background:#1a1a2e;border-radius:16px;box-shadow:0 24px 48px rgba(0,0,0,0.3);overflow:hidden;}"
				 << ".header{background:linear-gradient(135deg,#00e5ff 0%,#00bcd4 100%);color:white;padding:40px;text-align:center;}"
				 << ".header h1{font-size:2.2em;margin-bottom:8px;font-weight:600;}"
				 << ".header p{font-size:1.1em;opacity:0.9;}"
				 << ".content{padding:40px;}"
				 << ".result-card{background:#16213e;padding:30px;border-radius:12px;border:1px solid #2a3f5f;margin-bottom:20px;}"
				 << ".result-title{color:#00e5ff;font-size:1.3em;font-weight:600;margin-bottom:15px;}"
				 << ".result-item{margin:12px 0;padding:15px;background:#0f1b2e;border-radius:8px;border-left:4px solid #00bcd4;}"
				 << ".result-label{color:#6a7a8f;font-size:0.9em;text-transform:uppercase;letter-spacing:0.5px;margin-bottom:5px;}"
				 << ".result-value{color:#e0e0e0;font-family:'Courier New',monospace;font-size:1em;word-break:break-all;}"
				 << ".back-btn{display:inline-block;background:linear-gradient(135deg,#00bcd4 0%,#0097a7 100%);color:white;padding:12px 24px;border-radius:8px;text-decoration:none;font-weight:600;transition:all 0.3s ease;}"
				 << ".back-btn:hover{transform:translateY(-2px);box-shadow:0 6px 20px rgba(0,188,212,0.5);}"
				 << "</style></head><body>"
				 << "<div class='container'><div class='header'><h1>GET Request Successful</h1><p>Request processed successfully</p></div>"
				 << "<div class='content'><div class='result-card'><div class='result-title'>Request Details</div>"
				 << "<div class='result-item'><div class='result-label'>Request Path</div><div class='result-value'>" << RequestParser::urlDecode(path) << "</div></div>";
		
		if (!queryParams.empty()) {
			responseBody << "<div class='result-item'><div class='result-label'>Query Parameters</div><div class='result-value'>" << queryParams << "</div></div>";
		}
		
		responseBody << "</div><a href='/' class='back-btn'>Back to Dashboard</a></div></div></body></html>";
		
		ResponseBuilder builder;
		return builder.setStatusCode(200)
			.setContentType("text/html")
			.setBody(responseBody.str())
			.build();
	}
	
	std::string root = location.root;
	if (root.empty() || root == "/") {
		root = "var/www/html";
	}
	if (!root.empty() && root[root.size() - 1] == '/') {
		root.erase(root.size() - 1);
	}
	std::string normalizedPath = normalize(path);
	std::string fullPath = root + normalizedPath;
	
	struct stat info;
	if (stat(fullPath.c_str(), &info) != 0) {
		ResponseBuilder builder;
		return builder.setStatusCode(404)
			.setContentType("text/html")
			.setBody("<html><body><h1>404 Not Found</h1></body></html>")
			.build();
	}
	if (S_ISDIR(info.st_mode)) {
		if (!location.index.empty()) {
			std::string indexName = *location.index.begin();
			std::string indexFile = fullPath + "/" + indexName;
			if (stat(indexFile.c_str(), &info) == 0 && S_ISREG(info.st_mode)) {
				fullPath = indexFile;
			} else {
				ResponseBuilder builder;
				return builder.setStatusCode(403)
					.setContentType("text/html")
					.setBody("<html><body><h1>403 Forbidden</h1></body></html>")
					.build();
			}
		} else {
			std::string indexFile = fullPath + "/index.html";
			if (stat(indexFile.c_str(), &info) == 0 && S_ISREG(info.st_mode)) {
				fullPath = indexFile;
			} else {
				ResponseBuilder builder;
				return builder.setStatusCode(403)
					.setContentType("text/html")
					.setBody("<html><body><h1>403 Forbidden</h1></body></html>")
					.build();
			}
		}
	}
	std::ifstream file(fullPath.c_str(), std::ios::binary);
	if (!file.is_open()) {
		ResponseBuilder builder;
		return builder.setStatusCode(403)
			.setContentType("text/html")
			.setBody("<html><body><h1>403 Forbidden</h1></body></html>")
			.build();
	}
	std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	file.close();
	ResponseBuilder builder;
	return builder.setStatusCode(200)
		.setContentType(getContentType(fullPath))
		.setBody(content)
		.build();
}

std::string Server::handlePostRequest(const std::string &path, const std::string &body, const ServerConfig &config) {
	(void) config;

	
	if (path == "/") {
		// Redirect back to home page after POST
		ResponseBuilder builder;
		return builder.setStatusCode(302)
			.setHeader("Location", "/")
			.setContentType("text/html")
			.setBody("<html><body><h1>302 Found</h1><p>Redirecting...</p></body></html>")
			.build();
	}
	else if (path == "/upload" || path.find("/upload/") == 0) {
		// Save uploaded file
		std::string uploadDir = "var/www/html/uploads";
		system(("mkdir -p " + uploadDir).c_str());
		
		time_t now = time(NULL);
		std::ostringstream filename;
		filename << uploadDir << "/upload_" << now << ".dat";
		
		std::ofstream file(filename.str().c_str(), std::ios::binary);
		if (file.is_open()) {
			file.write(body.c_str(), body.length());
			file.close();
		}
		
		// Redirect back like nginx
		ResponseBuilder builder;
		return builder.setStatusCode(302)
			.setHeader("Location", "/")
			.setContentType("text/html")
			.setBody("<html><body><h1>302 Found</h1><p>Redirecting...</p></body></html>")
			.build();
	}
	
	// For other paths, return 405 Method Not Allowed
	ResponseBuilder builder;
	return builder.setStatusCode(405)
		.setContentType("text/html")
		.setBody("<html><body><h1>405 Method Not Allowed</h1></body></html>")
		.build();
}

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
	if (bestMatchLength == 0) {
		loc.root = "var/www/html";
		loc.index = config.index;
		loc.ClientMaxBodySize = config.ClientMaxBodySize;
		loc.allowedMethods.insert("GET");
	}
		
	return loc;
}

void Server::cleanupIdleConnections() {
	time_t now = time(NULL);
	std::vector<int> toClose;
	const int IDLE_TIMEOUT = 30;

	for (std::map<int, ClientConnection>::iterator it = _connections.begin(); 
		 it != _connections.end(); ++it) {
		if (now - it->second.lastActivity > IDLE_TIMEOUT) {
			toClose.push_back(it->first);
		}
	}
	
	for (size_t i = 0; i < toClose.size(); i++) {
		closeConnection(toClose[i]);
	}
}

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
	time_t lastCleanup = time(NULL);
	const int CLEANUP_INTERVAL = 10;
		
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
		
		time_t now = time(NULL);
		if (now - lastCleanup > CLEANUP_INTERVAL) {
			cleanupIdleConnections();
			lastCleanup = now;
		}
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





std::string Server::getContentType(const std::string &fileName) {
	if (fileName.find(".html") != std::string::npos) return "text/html";
	if (fileName.find(".css") != std::string::npos) return "text/css";
	if (fileName.find(".js") != std::string::npos) return "application/javascript";
	if (fileName.find(".png") != std::string::npos) return "image/png";
	if (fileName.find(".jpg") != std::string::npos) return "image/jpeg";
	if (fileName.find(".gif") != std::string::npos) return "image/gif";
	if (fileName.find(".mp4") != std::string::npos) return "video/mp4";
	if (fileName.find(".webm") != std::string::npos) return "video/webm";
	if (fileName.find(".ogg") != std::string::npos) return "video/ogg";
	if (fileName.find(".avi") != std::string::npos) return "video/x-msvideo";
	if (fileName.find(".mov") != std::string::npos) return "video/quicktime";
	return "text/plain";
}
