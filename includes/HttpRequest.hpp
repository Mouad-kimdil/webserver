#pragma once

#include <string>
#include <map>
#include <iostream>
#include <sstream>

typedef	std::map<std::string, std::string>::iterator headerIterator;

struct Requestline {
	std::string method;
	std::string uri;
	std::string version;
};

class HttpRequest {
	public:
		Requestline							requestLine;
		std::map<std::string, std::string>	headers;
		std::string							body;

		HttpRequest() {}
		HttpRequest( const std::string &rawRequest ) { parse(rawRequest); }
	private:
		void	parse(const std::string &rawRequest);
};
