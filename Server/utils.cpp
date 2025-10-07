#include "Server.hpp"

std::string Server::trim(const std::string &str) {
	size_t	start = 0;
	size_t	end = str.length();

	while (start < end && std::isspace(str[start])) {
		start++;
	}
	while (end > start && isspace(str[end - 1])) {
		end--;
	}
	return (str.substr(start, end - start));
}

bool	Server::parseContentLength(const std::string &value, long long &result) {
	std::string	trimmed = trim(value);

	if (trimmed.empty())
		return (false);
	for (size_t i = 0; i < trimmed.length(); i++) {
		if (!std::isdigit(trimmed[i])) {
			return (false);
		}
	}
	std::istringstream	iss(trimmed);
	iss >> result;
	return (!iss.fail() && result >= 0);
}

std::string	Server::getHeaderValue(const std::string &headers, const std::string &headerName) {
	std::string	lowerHeader = headers;
	std::string	lowerName = headerName;

	for (size_t i = 0; i < lowerHeader.length(); i++) {
		lowerHeader[i] = std::tolower(lowerHeader[i]);
	}
	for (size_t i = 0; i < lowerName.length(); i++) {
		lowerName[i] = std::tolower(lowerName[i]);
	}
	size_t	pos = lowerHeader.find(lowerName + ":");
	if (pos == std::string::npos) {
		return ("");
	}
	size_t	valueStart = pos + headerName.length() + 1;
	size_t	valueEnd = headers.find("\r\n", valueStart);
	if (valueEnd == std::string::npos) {
		valueEnd = headers.length();
	}
	return (trim(headers.substr(valueStart, valueEnd - valueStart)));
}

void	Server::sendErrorAndClose(int clientFd, int errorCode) {
	std::ostringstream	response;

	response << getStatusLine(errorCode);
	response << "Content-Length: 0\r\n";
	response << "Connection: close\r\n\r\n";
	std::string resp = response.str();
	send(clientFd, resp.c_str(), resp.length(), 0);
	closeConnection(clientFd);
}