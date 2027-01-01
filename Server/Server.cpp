#include "Server.hpp"
#include "Location.hpp"
#include "RequestParser.hpp"
#include "ResponseBuilder.hpp"
#include <sys/stat.h>
#include <cstdio>
#include <dirent.h>

volatile sig_atomic_t g_shutdown = 0;

void signalHandler(int sig) {
	if (sig == SIGINT || sig == SIGTERM) {
		g_shutdown = 1;
	}
}

Server::Server(const std::string &ConfigPath) :
	_configPath(ConfigPath), _conf(ConfigPath),
	_eventPoller()
{
	if (ConfigPath.empty()) {
		throw std::runtime_error("Config path cannot be empty");
	}
	if (_conf.getConfRegister().empty()) {
		throw std::runtime_error("No server configuration found");
	}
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
		setsockopt(sockfd, SOL_SOCKET, SO_REUSEPORT, &yes, sizeof(yes));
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
	fcntl(sockfd, F_SETFD, FD_CLOEXEC);
	if (!_eventPoller.addFd(sockfd, true, false)) {
		close(sockfd);
		throw std::runtime_error("Failed to add server socket to event poller");
	}
	_serverSockets[sockfd] = std::make_pair(atoi(param.second.c_str()), param.first);
	std::cout << "Server listening on " << param.first << ":" << param.second << std::endl;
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
		fcntl(clientFd, F_SETFD, FD_CLOEXEC);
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
	}
}

void Server::handleConnectionRead(int clientFd) {
	std::map<int, ClientConnection>::iterator	it = _connections.find(clientFd);

	if (it == _connections.end()) {
		return ;
	}
	ClientConnection	&conn = it->second;
	char				buffer[BUFFER_SIZE];
	ssize_t				bytes = recv(clientFd, buffer, BUFFER_SIZE, 0);
	if (bytes <= 0) {
		closeConnection(clientFd);
		return ;
	}
	if (conn.refused) {
		return ;
	}
	if (conn.state != READING_HEADERS && conn.state != READING_BODY) {
		conn.nextRequest.append(buffer, bytes);
		if (conn.nextRequest.size() > BODY_IN_MEMORY) {
			closeConnection(clientFd);
		}
		return ;
	}
	conn.lastActivity = time(NULL);
	receiveData(conn, buffer, bytes);
}

// conn may be closed after this call
void	Server::receiveData(ClientConnection &conn, const char *data, size_t length) {
	try {
		if (conn.state == READING_BODY) {
			receiveBody(conn, data, length);
			return ;
		}
		const size_t	MAX_HEADER_SIZE = 8192; // 8KB for headers
		conn.readBuffer.append(data, length);
		// some clients send an empty line after a body
		conn.readBuffer.erase(0, conn.readBuffer.find_first_not_of("\r\n"));
		size_t	headerEnd = conn.readBuffer.find("\r\n\r\n");
		if (std::min(headerEnd, conn.readBuffer.length()) > MAX_HEADER_SIZE) {
			sendErrorAndClose(conn.fd, 431); // Request Header Fields Too Large
			return ;
		}
		if (headerEnd == std::string::npos) {
			return ;
		}
		conn.headers = conn.readBuffer.substr(0, headerEnd);
		std::istringstream	iss(conn.headers.substr(0, conn.headers.find("\r\n")));
		iss >> conn.method >> conn.uri >> conn.httpVersion;

		std::string	body = conn.readBuffer.substr(headerEnd + 4);
		conn.readBuffer.erase(headerEnd + 4);
		int	error = prepareBody(conn);
		if (error != 0) {
			refuse(conn, error);
			return ;
		}
		// curl waits for this answer before it sends a big body
		if (body.empty() && (conn.isChunked || conn.contentLength > 0) && conn.httpVersion == "HTTP/1.1"
			&& RequestParser::toLower(getHeaderValue(conn.headers, "Expect")) == "100-continue") {
			conn.writeBuffer = "HTTP/1.1 100 Continue\r\n\r\n";
			_eventPoller.modifyFd(conn.fd, true, true);
		}
		receiveBody(conn, body.data(), body.size());
	}
	catch (const std::exception &e) {
		refuse(conn, 500);
	}
}

// chooses the site, its limit and where the body goes; returns 0 or the HTTP error code
int	Server::prepareBody(ClientConnection &conn) {
	std::string	path = normalize(RequestParser::urlDecode(conn.uri.substr(0, conn.uri.find('?'))));
	std::string	length = getHeaderValue(conn.headers, "Content-Length");
	CgiScript	script;

	conn.state = READING_BODY;
	conn.config = findServerConfig(conn.serverFd, getHeaderValue(conn.headers, "Host"));
	// the final "/" makes "/old" match "location /old/" too
	conn.location = findLocation(conn.config, path + "/");
	// insert() keeps existing keys: the location's pages win over the server's
	conn.location.errorPage.insert(conn.config.errorPage.begin(), conn.config.errorPage.end());
	conn.config.errorPage = conn.location.errorPage;

	conn.isChunked = RequestParser::toLower(getHeaderValue(conn.headers, "Transfer-Encoding")).find("chunked") != std::string::npos;
	conn.contentLength = 0;
	if (!conn.isChunked && !length.empty() && !parseContentLength(length, conn.contentLength)) {
		return (400);
	}
	if (conn.contentLength > conn.location.ClientMaxBodySize) {
		return (413);
	}
	conn.isUpload = conn.method == "POST" && !conn.location.uploadPath.empty()
		&& conn.location.redirect.first == -1 && conn.location.allowedMethods.count("POST")
		&& !CgiHandler::findScript(path, conn.location, conn.config.root, script);
	if (conn.isUpload) {
		return (conn.upload.start(getHeaderValue(conn.headers, "Content-Type"), conn.contentLength, conn.location.uploadPath));
	}
	return (conn.body.start(conn.contentLength, TMP_DIR) ? 0 : 500);
}

void	Server::receiveBody(ClientConnection &conn, const char *data, size_t length) {
	int	error = 0;

	if (conn.isChunked) {
		error = processChunkedData(conn, data, length);
	}
	else {
		size_t	useful = std::min(static_cast<long long>(length), conn.contentLength - conn.bodyBytesRead);
		error = storeBody(conn, data, useful);
		conn.nextRequest.append(data + useful, length - useful);
		if (conn.bodyBytesRead == conn.contentLength) {
			conn.state = PROCESSING;
		}
	}
	if (error != 0) {
		refuse(conn, error);
	}
	else if (conn.state == PROCESSING) {
		conn.body.closeTmp();
		ProcessRequest(conn);
	}
}

int	Server::storeBody(ClientConnection &conn, const char *data, size_t length) {
	conn.bodyBytesRead += length;
	if (conn.isUpload) {
		return (conn.upload.append(data, length));
	}
	return (conn.body.append(data, length) ? 0 : 500);
}

// the client may still be sending: what arrives is ignored, so it can finish and read the answer
void	Server::refuse(ClientConnection &conn, int code) {
	std::string	line = getStatusLine(code);
	std::string	response = errorResponse(code, line.substr(9, line.size() - 11), conn.config);

	conn.body.clear();
	conn.upload.clear();
	conn.keepAlive = false;
	conn.refused = true;
	response.insert(response.find("\r\n") + 2, "Connection: close\r\n");
	queueResponse(conn, response);
	_eventPoller.modifyFd(conn.fd, true, true);
}

void	Server::handleConnectionWrite(int clientFd) {
	std::map<int, ClientConnection>::iterator	it = _connections.find(clientFd);
	if (it == _connections.end()) {
		return ;
	}
	ClientConnection &conn = it->second;
	if (conn.writeBuffer.empty()) {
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
		// only "100 Continue" was sent, the real answer comes later
		if (conn.state != WRITING_RESPONSE) {
			conn.writeBuffer.clear();
			conn.writeOffset = 0;
			_eventPoller.modifyFd(clientFd, true, false);
		}
		else if (conn.keepAlive) {
			conn.readBuffer.clear();
			conn.writeBuffer.clear();
			conn.writeOffset = 0;
			conn.state = READING_HEADERS;
			conn.isChunked = false;
			conn.chunkState = ClientConnection::READING_CHUNK_SIZE;
			conn.currentChunkSize = 0;
			conn.chunkBytesRead = 0;
			conn.chunkedData.clear();
			conn.body.clear();
			conn.upload.clear();
			conn.contentLength = -1;
			conn.bodyBytesRead = 0;
			_eventPoller.modifyFd(clientFd, true, false);
			if (!conn.nextRequest.empty()) {
				std::string	next;
				next.swap(conn.nextRequest);
				receiveData(conn, next.data(), next.size());
			}
		}
		else if (conn.refused) {
			conn.writeBuffer.clear();
			_eventPoller.modifyFd(clientFd, true, false);
		}
		else {
			closeConnection(clientFd);
		}
	}
}

int	Server::processChunkedData(ClientConnection &conn, const char *received, size_t length) {
	std::string	&data = conn.chunkedData;
	size_t		pos = 0;

	data.append(received, length);
	while (pos < data.length()) {
		if (conn.chunkState == ClientConnection::READING_CHUNK_SIZE) {
			size_t	crlfPos = data.find("\r\n", pos);
			if (crlfPos == std::string::npos) {
				if (data.length() - pos > 1024) {
					return (400);
				}
				break ;
			}
			std::string	sizeStr = data.substr(pos, crlfPos - pos);
			long long	size = strtol(sizeStr.c_str(), NULL, 16);
			if (!std::isxdigit(static_cast<unsigned char>(sizeStr[0]))) {
				return (400);
			}
			if (size > conn.location.ClientMaxBodySize - conn.bodyBytesRead) {
				return (413);
			}
			pos = crlfPos + 2;
			if (size == 0) {
				conn.chunkState = ClientConnection::READING_TRAILERS;
				continue ;
			}
			conn.currentChunkSize = size;
			conn.chunkBytesRead = 0;
			conn.chunkState = ClientConnection::READING_CHUNK_DATA;
		}
		else if (conn.chunkState == ClientConnection::READING_TRAILERS) {
			// the body ends with an empty line, sometimes after a few extra headers
			size_t	crlfPos = data.find("\r\n", pos);
			if (crlfPos == std::string::npos) {
				if (data.length() - pos > 1024) {
					return (400);
				}
				break ;
			}
			bool	lastLine = (crlfPos == pos);
			pos = crlfPos + 2;
			if (lastLine) {
				conn.state = PROCESSING;
				conn.nextRequest = data.substr(pos);
				pos = data.length();
			}
		}
		else {
			// + 2: the "\r\n" after the data
			size_t	piece = std::min(data.length() - pos, conn.currentChunkSize + 2 - conn.chunkBytesRead);
			size_t	useful = 0;
			if (conn.chunkBytesRead < conn.currentChunkSize) {
				useful = std::min(piece, conn.currentChunkSize - conn.chunkBytesRead);
			}
			int	error = storeBody(conn, data.data() + pos, useful);
			if (error != 0) {
				return (error);
			}
			pos += piece;
			conn.chunkBytesRead += piece;
			if (conn.chunkBytesRead == conn.currentChunkSize + 2) {
				conn.chunkState = ClientConnection::READING_CHUNK_SIZE;
			}
		}
	}
	data.erase(0, pos);
	return (0);
}

void Server::closeConnection(int clientFd) {
	endCgi(clientFd);
	_connections[clientFd].body.clear();
	_connections[clientFd].upload.clear();
	_eventPoller.removeFd(clientFd);
	_connections.erase(clientFd);
	close(clientFd);
}

void	Server::ProcessRequest(ClientConnection &conn) {
	try {
		HttpRequest request(conn.readBuffer);
		
		const ServerConfig &config = conn.config;
		const Location &location = conn.location;
		
		// Log client connection details
		std::cout << "Client connected - Method: " << request.requestLine.method 
				  << " URI: " << request.requestLine.uri << std::endl;
		std::cout << "Server block: listen " << _serverSockets[conn.serverFd].second 
				  << ":" << _serverSockets[conn.serverFd].first;
		if (!config.serverNames.empty()) {
			std::cout << " server_name " << *config.serverNames.begin();
		}
		std::cout << std::endl;
		std::cout << "Location block: path=" << location.path 
				  << " root=" << location.root << std::endl;
		
		std::map<std::string, std::string>::iterator connHeader = 
			request.headers.find("Connection");
		if (connHeader != request.headers.end()) {
			conn.keepAlive = (connHeader->second == "keep-alive");
		}
		else {
			conn.keepAlive = true;
		}
		if (location.redirect.first != -1) {
			queueResponse(conn, redirectResponse(location.redirect, config));
			return ;
		}
		if (startCgi(conn, request, config)) {
			return ;
		}
		if (conn.isUpload) {
			queueResponse(conn, saveUpload(conn));
			return ;
		}
		queueResponse(conn, generateResponse(request, config, location));
	}
	catch (const std::exception &e) {
		conn.keepAlive = false;
		queueResponse(conn, errorResponse(500, "500 Internal Server Error", conn.config));
	}
}

std::string Server::generateResponse(const HttpRequest &request, const ServerConfig &config, const Location &location) {
	if (request.requestLine.method == "DELETE") {
		return (handleDeleteRequest(request.requestLine.uri, config));
	}
	if (!location.allowedMethods.empty() && 
		location.allowedMethods.find(request.requestLine.method) == location.allowedMethods.end()) {
		return (errorResponse(405, "405 Method Not Allowed", config));
	}
	if (request.requestLine.method == "GET") {
		return (handleGetRequest(request.requestLine.uri, config, location));
	}
	else if (request.requestLine.method == "POST") {
		return (handlePostRequest(request.requestLine.uri, config));
	}
	return (errorResponse(501, "501 Not Implemented", config));
}

// path must already be URL-decoded; the result can never go above the root
std::string	Server::normalize(const std::string &path) {
	std::vector<std::string>	parts;
	std::string					segment;
	std::istringstream			ss(path.c_str());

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
		parts.push_back(segment);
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
	// Handle /view endpoint for file viewing
	if (path.find("/view") == 0) {
		std::string filename = "";
		size_t queryPos = path.find('?');
		if (queryPos != std::string::npos) {
			std::string query = path.substr(queryPos + 1);
			size_t filePos = query.find("file=");
			if (filePos != std::string::npos) {
				filename = RequestParser::urlDecode(query.substr(filePos + 5), true);
			}
		}
		
		if (filename.empty()) {
			return (errorResponse(400, "400 Bad Request", config));
		}
		
		std::string filePath = "var/www/html" + normalize(filename);
		std::ifstream file(filePath.c_str());
		if (!file.is_open()) {
			return (errorResponse(404, "404 Not Found", config));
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
			queryParams = RequestParser::urlDecode(path.substr(queryPos + 1), true);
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
	if (root.empty()) {
		root = "var/www/html";
	}
	if (!root.empty() && root[root.size() - 1] == '/') {
		root.erase(root.size() - 1);
	}
	std::string normalizedPath = normalize(RequestParser::urlDecode(path.substr(0, path.find('?'))));
	std::string fullPath = location.aliasPath(normalizedPath);
	if (fullPath.empty()) {
		fullPath = root + normalizedPath;
	}
	
	struct stat info;
	if (stat(fullPath.c_str(), &info) != 0) {
		return (errorResponse(404, "404 Not Found", config));
	}
	if (S_ISDIR(info.st_mode)) {
		std::string indexFile = fullPath + "/" + (location.index.empty() ? "index.html" : *location.index.begin());
		if (stat(indexFile.c_str(), &info) != 0 || !S_ISREG(info.st_mode)) {
			return (generateDirectoryListing(fullPath, normalizedPath, config));
		}
		fullPath = indexFile;
	}
	std::ifstream file(fullPath.c_str(), std::ios::binary);
	if (!file.is_open()) {
		return (errorResponse(403, "403 Forbidden", config));
	}
	std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	file.close();
	ResponseBuilder builder;
	return builder.setStatusCode(200)
		.setContentType(getContentType(fullPath))
		.setBody(content)
		.build();
}

std::string Server::redirectResponse(const std::pair<int, std::string> &redirect, const ServerConfig &config) {
	if (redirect.second.empty()) {
		std::ostringstream	text;
		text << "Error " << redirect.first;
		return (errorResponse(redirect.first, text.str(), config));
	}
	ResponseBuilder builder;
	return (builder.setStatusCode(redirect.first)
		.setHeader("Location", redirect.second)
		.setContentType("text/html")
		.setBody("<html><body><h1>Redirecting...</h1></body></html>")
		.build());
}

std::string Server::generateDirectoryListing(const std::string &folder, const std::string &path, const ServerConfig &config) {
	std::string				base = (path == "/") ? path : path + "/";
	std::set<std::string>	names;
	struct dirent			*entry;
	struct stat				info;
	DIR						*dir;

	if (findLocation(config, base).autoindex != 1 || (dir = opendir(folder.c_str())) == NULL) {
		return (errorResponse(403, "403 Forbidden", config));
	}
	while ((entry = readdir(dir)) != NULL) {
		std::string	name = entry->d_name;
		if (name[0] == '.') {
			continue ;
		}
		if (stat((folder + "/" + name).c_str(), &info) == 0 && S_ISDIR(info.st_mode)) {
			name += "/";
		}
		names.insert(name);
	}
	closedir(dir);

	std::string	title = "Index of " + WebServeUtils::escapeHtml(base);
	std::string	body = "<!DOCTYPE html>\n<html>\n<head><meta charset=\"utf-8\"><title>" + title
		+ "</title></head>\n<body>\n<h1>" + title + "</h1>\n<ul>\n";
	if (path != "/") {
		body += "<li><a href=\"" + WebServeUtils::encodeUrl(path.substr(0, path.rfind('/') + 1)) + "\">../</a></li>\n";
	}
	for (std::set<std::string>::iterator it = names.begin(); it != names.end(); ++it) {
		body += "<li><a href=\"" + WebServeUtils::encodeUrl(base + *it) + "\">"
			+ WebServeUtils::escapeHtml(*it) + "</a></li>\n";
	}
	body += "</ul>\n</body>\n</html>\n";
	ResponseBuilder builder;
	return (builder.setStatusCode(200).setContentType("text/html").setBody(body).build());
}

std::string Server::saveUpload(ClientConnection &conn) {
	if (!conn.upload.isComplete()) {
		return (errorResponse(400, "400 Bad Request", conn.config));
	}
	if (!conn.upload.save()) {
		return (errorResponse(500, "500 Internal Server Error", conn.config));
	}
	ResponseBuilder builder;
	return builder.setStatusCode(302)
		.setHeader("Location", "/")
		.setContentType("text/html")
		.setBody("<html><body><h1>302 Found</h1><p>Redirecting...</p></body></html>")
		.build();
}

std::string Server::handlePostRequest(const std::string &path, const ServerConfig &config) {
	if (path == "/") {
		// Redirect back to home page after POST
		ResponseBuilder builder;
		return builder.setStatusCode(302)
			.setHeader("Location", "/")
			.setContentType("text/html")
			.setBody("<html><body><h1>302 Found</h1><p>Redirecting...</p></body></html>")
			.build();
	}
	
	// For other paths, return 405 Method Not Allowed
	return (errorResponse(405, "405 Method Not Allowed", config));
}

std::string Server::handleDeleteRequest(const std::string &uri, const ServerConfig &config) {
	std::string	path = normalize(RequestParser::urlDecode(uri.substr(0, uri.find('?'))));
	Location	location = findLocation(config, path);
	struct stat	info;

	if (location.allowedMethods.find("DELETE") == location.allowedMethods.end()) {
		return (errorResponse(405, "405 Method Not Allowed", config));
	}
	std::string	file = location.aliasPath(path);
	if (file.empty()) {
		file = (location.root.empty() ? config.root : location.root) + path;
	}
	if (stat(file.c_str(), &info) != 0) {
		return (errorResponse(404, "404 Not Found", config));
	}
	// std::remove also deletes empty folders, so only files get there
	if (!S_ISREG(info.st_mode) || std::remove(file.c_str()) != 0) {
		return (errorResponse(403, "403 Forbidden", config));
	}
	ResponseBuilder builder;
	return (builder.setStatusCode(204).build());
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









void Server::run() {
	std::vector<Event> events;
	time_t lastCleanup = time(NULL);
	const int CLEANUP_INTERVAL = 10;
		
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
			if (_cgiPipes.find(e.fd) != _cgiPipes.end()) {
				handleCgiEvent(e);
			}
			else if (isServerSocket(e.fd)) {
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
		
		checkCgis();

		time_t now = time(NULL);
		if (now - lastCleanup > CLEANUP_INTERVAL) {
			cleanupIdleConnections();
			lastCleanup = now;
		}
	}
	std::map<int, ClientConnection>::iterator it = _connections.begin();
	while (it != _connections.end()) {
		closeConnection(it->first);
		it = _connections.begin();
	}
}

void Server::stop() {
	g_shutdown = 1;
}

size_t Server::getActivateConnections() const {
	return _connections.size();
}


std::string Server::getErrorPage(int statusCode, const std::string &text, const ServerConfig &config) {
	std::map<int, std::string>::const_iterator	it = config.errorPage.find(statusCode);
	struct stat									info;

	if (it != config.errorPage.end()) {
		std::string	page = config.root + it->second;
		if (stat(page.c_str(), &info) == 0 && S_ISREG(info.st_mode) && info.st_size > 0) {
			std::ifstream file(page.c_str(), std::ios::binary);
			if (file.is_open()) {
				return (std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>()));
			}
		}
	}
	return ("<html><body><h1>" + text + "</h1></body></html>");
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
