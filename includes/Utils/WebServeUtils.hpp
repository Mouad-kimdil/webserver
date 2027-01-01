#pragma once

#include <iostream>
#include <string>
#include <vector>
#include <sstream>
#include <set>
#include <cstdlib>
#include <cstdio>
#include "exceptions.hpp"
#include <map>

/*
    @brief the WebServeUtils namespace Include All Nesseary Method attribute ... Shared Between All Class Like Request ..

*/

namespace WebServeUtils
{
    // typedef std::set<std::string>::iterator setStringIter;
    // typedef std::map<int, std::string>::const_iterator mapIntStrIter;
    // typedef std::map<std::string, std::vector<ServerConfig> >::const_iterator mapStrStrIter;

    // bool startsWith(const std::string &str, const std::string &prefix);
    std::vector<std::string> split(const std::string &s);
    std::string strTrim(const std::string &str);
    bool onlySpaces(const std::string &str);
    std::string extractExtension(const std::string &str);
    bool isValidPath(const std::string &path);
    bool isAllowedMethod(const std::string &str);
    const char &back(const std::string &str);
    bool isNumber(const std::string &str);
    bool isValidIp(const std::string &str);
    bool isValidPort(const std::string &str);
    bool isValidServerName(const std::string &str);
    bool ischar(char c);
    bool isdigit(char c);
    size_t countChar(const std::string &str, char c);
    std::vector<std::string> splitWithChar(const std::string &str, char c);
    size_t toLongInt(const std::string &str);
    bool isValidHttpStatusCode(int code);
    size_t toBytes(char c, size_t num);
    char toLower(char c);
    std::string toProjectPath(const std::string &path);
    std::string escapeHtml(const std::string &str);
    std::string encodeUrl(const std::string &path);
};