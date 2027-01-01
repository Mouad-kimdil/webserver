#pragma once

#include <string>
#include <map>
#include "HttpRequest.hpp"

class RequestParser {
	public:
		static bool	parseRequestLine(const std::string &line,
									std::string &method,
									std::string &uri,
									std::string &version);
		static bool	parseHeaders(const std::string &headerBlock,
								std::map<std::string, std::string> &headers);
		static std::string	extractBody(const std::string &fullRequest, size_t headerEndPos);
		static std::string			urlDecode(const std::string &encoded, bool isQuery = false);
		static std::string	toLower(const std::string &str);
	private:
		static std::string	trim(const std::string &str);
};
