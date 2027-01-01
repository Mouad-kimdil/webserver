#pragma once

#include <string>
#include <vector>
#include <ctime>
#include <sys/types.h>
#include "HttpRequest.hpp"
#include "Location.hpp"

struct CgiProcess {
	pid_t		pid;
	int			inFd;		// request body -> CGI stdin
	int			outFd;		// CGI stdout -> server
	std::string	body;
	size_t		bodyOffset;	// bytes of the body already sent
	std::string	output;
	time_t		startTime;
	bool		done;

	CgiProcess();
};

struct CgiScript {
	std::string	interpreter;
	std::string	uri;			// /cgi-bin/hello.py
	std::string	file;			// ./var/www/cgi-bin/hello.py
	std::string	extraPath;		// what follows the script in the URL
};

class CgiHandler {
	public:
		static bool	findScript(const std::string &path, const Location &loc,
						const std::string &serverRoot, CgiScript &script);
		static std::vector<std::string>	buildEnv(const HttpRequest &request, const CgiScript &script,
						const std::string &serverName, const std::string &port, size_t bodySize);
		static bool	start(CgiProcess &cgi, const std::string &interpreter,
						const std::string &scriptPath, const std::vector<std::string> &env,
						const std::string &bodyFile);
		static std::string	buildResponse(const std::string &output);
	private:
		static void	runChild(int in[2], int out[2], const std::string &interpreter,
						const std::string &scriptPath, const std::vector<std::string> &env);
};
