#include "HttpRequest.hpp"
#include "RequestParser.hpp"

void	HttpRequest::parse(const std::string &rawRequest) {
	std::stringstream	stream(rawRequest);
	std::string			line;

	if (std::getline(stream, line)) {
		if (!line.empty() && line[line.size() - 1] == '\r') {
			line.erase(line.size() - 1);
		}
		
		RequestParser::parseRequestLine(line, 
										requestLine.method, 
										requestLine.uri, 
										requestLine.version);
	}
	while (std::getline(stream, line)) {
		if (line == "\r" || line == "") {
			break ;
		}
		if (!line.empty() && line[line.size() - 1] == '\r') {
			line.erase(line.size() - 1);
		}
		std::string::size_type colon = line.find(":");
		if (colon != std::string::npos) {
			std::string key = line.substr(0, colon);
			std::string value = line.substr(colon + 1);
			if (!value.empty() && value[0] == ' ') {
				value.erase(0, 1);
			}
			headers[key] = value;
		}
	}
	std::string	bodyData;
	while (std::getline(stream, line)) {
		if (!line.empty() && line[line.size() - 1] == '\r') {
			line.erase(line.size() - 1);
		}
		bodyData += line + "\n";
	}
	if (!bodyData.empty()) {
		body = bodyData;
	}
}