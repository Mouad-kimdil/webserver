#include "CgiHandler.hpp"
#include "ResponseBuilder.hpp"
#include <cstdlib>
#include <csignal>
#include <cctype>
#include <sstream>
#include <unistd.h>
#include <fcntl.h>

CgiProcess::CgiProcess() : pid(-1), inFd(-1), outFd(-1), bodyOffset(0), startTime(0), done(false) {}

static void	closePipe(int fds[2]) {
	close(fds[0]);
	close(fds[1]);
}

// FD_CLOEXEC: the other CGIs must not inherit this pipe
static bool	setServerEnd(int fd) {
	return (fcntl(fd, F_SETFL, O_NONBLOCK) != -1 && fcntl(fd, F_SETFD, FD_CLOEXEC) != -1);
}

bool	CgiHandler::start(CgiProcess &cgi, const std::string &interpreter,
						const std::string &scriptPath, const std::vector<std::string> &env,
						const std::string &bodyFile) {
	int	in[2] = {-1, -1};
	int	out[2];

	// a big body is already in a file: the script reads it directly, without a pipe
	if (bodyFile.empty() ? pipe(in) == -1 : (in[0] = open(bodyFile.c_str(), O_RDONLY)) == -1) {
		return (false);
	}
	if (pipe(out) == -1) {
		closePipe(in);
		return (false);
	}
	if ((in[1] != -1 && !setServerEnd(in[1])) || !setServerEnd(out[0]) || (cgi.pid = fork()) == -1) {
		closePipe(in);
		closePipe(out);
		return (false);
	}
	if (cgi.pid == 0) {
		runChild(in, out, interpreter, scriptPath, env);
	}
	close(in[0]);
	close(out[1]);
	cgi.inFd = in[1];
	cgi.outFd = out[0];
	cgi.startTime = time(NULL);
	return (true);
}

// runs only in the child process and never returns
void	CgiHandler::runChild(int in[2], int out[2], const std::string &interpreter,
						const std::string &scriptPath, const std::vector<std::string> &env) {
	size_t				slash = scriptPath.rfind('/');
	std::string			dir = (slash == std::string::npos) ? "." : scriptPath.substr(0, slash + 1);
	std::string			script = (slash == std::string::npos) ? scriptPath : scriptPath.substr(slash + 1);
	std::vector<char *>	envp;
	char				*argv[3];

	for (size_t i = 0; i < env.size(); i++) {
		envp.push_back(const_cast<char *>(env[i].c_str()));
	}
	envp.push_back(NULL);
	argv[0] = const_cast<char *>(interpreter.c_str());
	argv[1] = const_cast<char *>(script.c_str());
	argv[2] = NULL;

	if (dup2(in[0], STDIN_FILENO) == -1 || dup2(out[1], STDOUT_FILENO) == -1
		|| chdir(dir.c_str()) == -1) {
		std::exit(1);
	}
	closePipe(in);
	closePipe(out);
	signal(SIGPIPE, SIG_DFL);
	execve(argv[0], argv, &envp[0]);
	std::exit(1);
}

// path must come from normalize(): decoded, without the query and without ".."
bool	CgiHandler::findScript(const std::string &path, const Location &loc,
						const std::string &serverRoot, CgiScript &script) {
	size_t	end = 0;

	while (end < path.length()) {
		end = path.find('/', end + 1);
		if (end == std::string::npos) {
			end = path.length();
		}
		std::string	uri = path.substr(0, end);
		size_t		dot = uri.rfind('.');
		if (dot == std::string::npos) {
			continue ;
		}
		std::map<std::string, std::string>::const_iterator	it = loc.cgiExtension.find(uri.substr(dot));
		if (it == loc.cgiExtension.end()) {
			continue ;
		}
		script.interpreter = it->second;
		script.uri = uri;
		script.extraPath = path.substr(end);
		script.file = loc.aliasPath(uri);
		if (!script.file.empty()) {
			return (true);
		}
		// the location has its own root: it replaces the location path
		if (loc.root != serverRoot && uri.compare(0, loc.path.length(), loc.path) == 0) {
			uri.erase(0, loc.path.length());
		}
		script.file = loc.root + "/" + uri.substr(uri[0] == '/' ? 1 : 0);
		return (true);
	}
	return (false);
}

std::vector<std::string>	CgiHandler::buildEnv(const HttpRequest &request, const CgiScript &script,
						const std::string &serverName, const std::string &port, size_t bodySize) {
	std::vector<std::string>	env;
	const std::string			&uri = request.requestLine.uri;
	size_t						query = uri.find('?');
	std::ostringstream			length;

	length << bodySize;
	env.push_back("GATEWAY_INTERFACE=CGI/1.1");
	env.push_back("SERVER_SOFTWARE=webserv");
	env.push_back("SERVER_PROTOCOL=" + request.requestLine.version);
	env.push_back("SERVER_NAME=" + serverName);
	env.push_back("SERVER_PORT=" + port);
	env.push_back("REQUEST_METHOD=" + request.requestLine.method);
	env.push_back("REQUEST_URI=" + uri);
	env.push_back("QUERY_STRING=" + (query == std::string::npos ? "" : uri.substr(query + 1)));
	env.push_back("SCRIPT_NAME=" + script.uri);
	env.push_back("SCRIPT_FILENAME=" + script.file.substr(script.file.rfind('/') + 1));
	env.push_back("PATH_INFO=" + (script.extraPath.empty() ? script.uri : script.extraPath));
	env.push_back("CONTENT_LENGTH=" + length.str());
	env.push_back("REDIRECT_STATUS=200");

	std::map<std::string, std::string>::const_iterator	it;
	for (it = request.headers.begin(); it != request.headers.end(); ++it) {
		std::string	name;
		for (size_t i = 0; i < it->first.length(); i++) {
			char	c = it->first[i];
			name += (c == '-') ? '_' : static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
		}
		if (name == "CONTENT_TYPE") {
			env.push_back("CONTENT_TYPE=" + it->second);
		}
		else if (name != "CONTENT_LENGTH" && name != "PROXY") {
			env.push_back("HTTP_" + name + "=" + it->second);
		}
	}
	return (env);
}

// returns "" if the script's answer isn't valid
std::string	CgiHandler::buildResponse(const std::string &output) {
	ResponseBuilder	builder;
	std::string		cookies;
	size_t			pos = 0;
	size_t			bodySize = std::string::npos;
	bool			hasHeader = false;
	bool			hasStatus = false;

	while (true) {
		size_t	eol = output.find('\n', pos);
		if (eol == std::string::npos) {
			return ("");
		}
		std::string	line = WebServeUtils::strTrim(output.substr(pos, eol - pos));
		pos = eol + 1;
		if (line.empty()) {
			break ;
		}
		size_t	colon = line.find(':');
		if (colon == std::string::npos) {
			return ("");
		}
		std::string	name = line.substr(0, colon);
		std::string	value = WebServeUtils::strTrim(line.substr(colon + 1));
		std::string	key;
		for (size_t i = 0; i < name.length(); i++) {
			key += WebServeUtils::toLower(name[i]);
		}
		hasHeader = true;
		if (key == "status") {
			int	code = std::atoi(value.c_str());
			if (code < 200 || code > 599) {
				return ("");
			}
			builder.setStatusCode(code);
			hasStatus = true;
		}
		else if (key == "content-length") {
			if (WebServeUtils::isNumber(value)) {
				bodySize = std::strtoul(value.c_str(), NULL, 10);
			}
		}
		else if (key == "set-cookie") {
			cookies += (cookies.empty() ? "" : "\r\nSet-Cookie: ") + value;
		}
		else if (key != "connection" && key != "transfer-encoding") {
			builder.setHeader(name, value);
			if (key == "location" && !hasStatus) {
				builder.setStatusCode(302);
			}
		}
	}
	if (!hasHeader) {
		return ("");
	}
	if (!cookies.empty()) {
		builder.setHeader("Set-Cookie", cookies);
	}
	builder.setHeader("Content-Length", "0");
	return (builder.setBody(output.substr(pos, bodySize)).build());
}
