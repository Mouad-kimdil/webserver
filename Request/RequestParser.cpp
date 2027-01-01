#include "RequestParser.hpp"
#include <sstream>
#include <cctype>

std::string RequestParser::trim(const std::string &str) {
	size_t	start = 0;
	size_t	end = str.length();
		
	while (start < end && std::isspace(str[start])) {
		start++;
	}
	while (end > start && std::isspace(str[end - 1])) {
		end--;
	}	
	return (str.substr(start, end - start));
}

std::string RequestParser::toLower(const std::string &str) {
	std::string result = str;

	for (size_t i = 0; i < result.length(); i++) {
		result[i] = std::tolower(result[i]);
	}
	return (result);
}

bool RequestParser::parseRequestLine(const std::string &line, 
									 std::string &method, 
									 std::string &uri, 
									 std::string &version) {
	std::istringstream iss(line);
	if (!(iss >> method >> uri >> version)) {
		return (false);
	}
	return (true);
}

bool RequestParser::parseHeaders(const std::string &headerBlock, 
								std::map<std::string, std::string> &headers) {
	std::istringstream stream(headerBlock);
	std::string line;
		
	if (!std::getline(stream, line)) {
		return (false);
	}
	while (std::getline(stream, line)) {
		if (!line.empty() && line[line.size() - 1] == '\r') {
			line.erase(line.size() - 1);
		}
		if (line.empty()) {
			break ;
		}
		size_t colon = line.find(':');
		if (colon == std::string::npos) {
			continue ;
		}
		std::string key = line.substr(0, colon);
		std::string value = line.substr(colon + 1);
		headers[key] = trim(value);
	}
	return (true);
}

std::string RequestParser::extractBody(const std::string &fullRequest, 
									   size_t headerEndPos) {
	if (headerEndPos >= fullRequest.length()) {
		return ("");
	}
	return (fullRequest.substr(headerEndPos));
}

// "+" means a space only after the "?", not in the path
std::string RequestParser::urlDecode(const std::string &encoded, bool isQuery) {
	std::string decoded;

	for (size_t i = 0; i < encoded.length(); i++) {
		if (encoded[i] == '%' && i + 2 < encoded.length() && 
			std::isxdigit(encoded[i + 1]) && std::isxdigit(encoded[i + 2])) {
			int hi = std::toupper(encoded[i + 1]);
			int lo = std::toupper(encoded[i + 2]);
			hi = (hi >= 'A') ? (hi - 'A' + 10) : (hi - '0');
			lo = (lo >= 'A') ? (lo - 'A' + 10) : (lo - '0');
			decoded += static_cast<char>((hi << 4) | lo);
			i += 2;
		}
		else if (isQuery && encoded[i] == '+') {
			decoded += ' ';
		}
		else {
			decoded += encoded[i];
		}
	}
	return (decoded);
}
