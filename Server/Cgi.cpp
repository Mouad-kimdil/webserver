#include "Server.hpp"
#include "ResponseBuilder.hpp"
#include <sys/wait.h>

std::string	Server::errorResponse(int code, const std::string &text, const ServerConfig &config) {
	ResponseBuilder	builder;

	return (builder.setStatusCode(code)
		.setContentType("text/html")
		.setBody(getErrorPage(code, text, config))
		.build());
}

void	Server::queueResponse(ClientConnection &conn, const std::string &response) {
	conn.writeBuffer = response;
	conn.writeOffset = 0;
	conn.state = WRITING_RESPONSE;
	conn.lastActivity = time(NULL);
	_eventPoller.modifyFd(conn.fd, false, true);
}

// returns false if the request isn't for a CGI script
bool	Server::startCgi(ClientConnection &conn, const HttpRequest &request, const ServerConfig &config) {
	const std::string	&method = request.requestLine.method;
	const std::string	&uri = request.requestLine.uri;
	std::string			path = normalize(RequestParser::urlDecode(uri.substr(0, uri.find('?'))));
	Location			location = findLocation(config, path);
	CgiScript			script;
	struct stat			info;

	if (location.root.empty()) {
		location.root = config.root;
	}
	if ((method != "GET" && method != "POST")
		|| !CgiHandler::findScript(path, location, config.root, script)) {
		return (false);
	}
	if (location.allowedMethods.find(method) == location.allowedMethods.end()) {
		queueResponse(conn, errorResponse(405, "405 Method Not Allowed", config));
		return (true);
	}
	if (stat(script.file.c_str(), &info) != 0 || !S_ISREG(info.st_mode)) {
		queueResponse(conn, errorResponse(404, "404 Not Found", config));
		return (true);
	}
	if (access(script.file.c_str(), R_OK) != 0) {
		queueResponse(conn, errorResponse(403, "403 Forbidden", config));
		return (true);
	}

	CgiProcess			cgi;
	std::ostringstream	port;
	std::string			name = config.serverNames.empty() ? config.host : *config.serverNames.begin();

	port << _serverSockets[conn.serverFd].first;
	if (conn.isChunked) {
		cgi.body = conn.bodyData;
	}
	else if (conn.contentLength > 0) {
		cgi.body = conn.readBuffer.substr(conn.headerEndPos, conn.contentLength);
	}
	if (!CgiHandler::start(cgi, script.interpreter, script.file,
			CgiHandler::buildEnv(request, script, name, port.str(), cgi.body.size()))) {
		queueResponse(conn, errorResponse(500, "500 Internal Server Error", config));
		return (true);
	}
	_eventPoller.addFd(cgi.outFd, true, false);
	_cgiPipes[cgi.outFd] = conn.fd;
	if (cgi.body.empty()) {
		close(cgi.inFd);
		cgi.inFd = -1;
	}
	else {
		_eventPoller.addFd(cgi.inFd, false, true);
		_cgiPipes[cgi.inFd] = conn.fd;
	}
	_cgis[conn.fd] = cgi;
	conn.state = WAITING_CGI;
	return (true);
}

void	Server::handleCgiEvent(const Event &e) {
	CgiProcess	&cgi = _cgis[_cgiPipes[e.fd]];

	if (e.fd == cgi.outFd && e.readable) {
		char	buffer[65536];
		ssize_t	bytes = read(cgi.outFd, buffer, sizeof(buffer));
		if (bytes <= 0) {
			cgi.done = true;
			return ;
		}
		cgi.output.append(buffer, bytes);
		if (cgi.output.size() > CGI_MAX_OUTPUT) {
			cgi.output.clear();
			cgi.done = true;
		}
	}
	else if (e.fd == cgi.inFd && e.writable) {
		ssize_t	bytes = write(cgi.inFd, cgi.body.data() + cgi.bodyOffset, cgi.body.size() - cgi.bodyOffset);
		if (bytes > 0) {
			cgi.bodyOffset += bytes;
		}
		if (bytes <= 0 || cgi.bodyOffset == cgi.body.size()) {
			closeCgiPipe(cgi.inFd);
		}
	}
}

void	Server::checkCgis() {
	std::map<int, CgiProcess>::iterator	it = _cgis.begin();

	while (it != _cgis.end()) {
		std::map<int, CgiProcess>::iterator	current = it++;
		CgiProcess							&cgi = current->second;
		std::string							response;

		if (cgi.done) {
			response = CgiHandler::buildResponse(cgi.output);
			if (response.empty()) {
				response = errorResponse(502, "502 Bad Gateway", _connections[current->first].config);
			}
		}
		else if (time(NULL) - cgi.startTime > CGI_TIMEOUT) {
			response = errorResponse(504, "504 Gateway Timeout", _connections[current->first].config);
		}
		else {
			continue ;
		}
		int	clientFd = current->first;
		endCgi(clientFd);
		queueResponse(_connections[clientFd], response);
	}
	for (size_t i = 0; i < _closeLater.size(); i++) {
		close(_closeLater[i]);
	}
	_closeLater.clear();
}

void	Server::endCgi(int clientFd) {
	std::map<int, CgiProcess>::iterator	it = _cgis.find(clientFd);

	if (it == _cgis.end()) {
		return ;
	}
	closeCgiPipe(it->second.inFd);
	closeCgiPipe(it->second.outFd);
	kill(it->second.pid, SIGKILL);
	waitpid(it->second.pid, NULL, 0);
	_cgis.erase(it);
}

void	Server::closeCgiPipe(int &fd) {
	if (fd == -1) {
		return ;
	}
	_eventPoller.removeFd(fd);
	_cgiPipes.erase(fd);
	_closeLater.push_back(fd);
	fd = -1;
}
