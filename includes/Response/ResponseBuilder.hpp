#pragma once

#include <string>
#include <map>
#include <sstream>

class ResponseBuilder {
	public:
		ResponseBuilder();

		ResponseBuilder&	setStatusCode(int code);
		ResponseBuilder&	setHeader(const std::string &key, const std::string &value);
		ResponseBuilder&	setBody(const std::string &body);
		ResponseBuilder&	setContentType(const std::string &contentType);

		std::string build();
	private:
		int _statusCode;
		std::map<std::string, std::string>	_headers;
		std::string							_body;
		std::string							getStatusLine(int code);
};
