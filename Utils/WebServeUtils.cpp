#include "WebServeUtils.hpp"

// bool WebServeUtils::startsWith(const std::string &str, const std::string &prefix)
// {
//     return (str.length() >= prefix.length() && str.compare(0, prefix.length(), prefix) == 0);
// }

// inline std::string Config::strTrim(const std::string &str)
// {
//     if (str.empty())
//         return (str);
//     size_t i = 0;
//     size_t j = str.length() - 1;

//     while (i < str.length() && std::isspace(str[i]))
//         i++;
//     while (j > i && std::isspace(str[j]))
//         j--;
//     if (j >= i && str[j] == ';')
//         j--;
//     return (str.substr(i, j - i + 1));
// }

std::string WebServeUtils::strTrim(const std::string &str)
{
    if (str.empty())
        return (str);

    size_t start = str.find_first_not_of(" \t\r\n");
    if (start == std::string::npos)
        return ("");
    size_t end = str.find_last_not_of(" \t\n\r");
    return (str.substr(start, end - start + 1));
}

std::vector<std::string> WebServeUtils::split(const std::string &str)
{
    std::vector<std::string> result;
    std::string token;
    std::istringstream iss(str);
    while (iss >> token)
    {
        result.push_back(token);
    }
    return (result);
}

bool WebServeUtils::onlySpaces(const std::string &str)
{
    for (size_t i = 0; i < str.length(); i++)
    {
        if (!std::isspace(str[i]))
            return (false);
    }
    return (true);
}

std::string WebServeUtils::extractExtension(const std::string &str)
{
    size_t dot = str.rfind('.');
    if (dot == std::string::npos)
        return ("");
    if (str[dot] == '.')
        dot++;
    return (str.substr(dot, str.length() - dot));
}

bool WebServeUtils::isValidPath(const std::string &path)
{
    if (path.empty() || WebServeUtils::onlySpaces(path))
        return (false);
    for (size_t i = 0; path[i]; i++)
    {
        if (path[i] != '/' && path[i] != '-' && path[i] != '_' && path[i] != '.' && !WebServeUtils::ischar(path[i]) && !WebServeUtils::isdigit(path[i]))
            return (false);
    }
    if (path.find("..") != std::string::npos)
        return (false);
    return (path[0] == '/');
}

// bool WebServeUtils::notDirective(const std::string &line)
// {
//     return (!WebServeUtils::startsWith(line, "server ") && !WebServeUtils::startsWith(line, "location") && line != "{" && line != "}");
// }

bool WebServeUtils::isAllowedMethod(const std::string &str)
{
    std::set<std::string> methods;
    methods.insert("GET");
    methods.insert("POST");
    methods.insert("DELETE");

    return (methods.find(str) != methods.end());
}

const char &WebServeUtils::back(const std::string &str)
{
    return (str[str.length() - 1]);
}

bool WebServeUtils::isNumber(const std::string &str)
{
    if (str.empty())
        return false;

    for (size_t i = 0; i < str.length(); i++)
    {
        if (!std::isdigit(str[i]))
            return false;
    }
    return true;
}

bool WebServeUtils::isValidIp(const std::string &str)
{
    if (str.empty() || WebServeUtils::onlySpaces(str))
        return (false);
    if (WebServeUtils::countChar(str, '.') != 3)
        return (false);
    std::vector<std::string> ip = WebServeUtils::splitWithChar(str, '.');
    if (ip.size() != 4)
        return (false);

    for (size_t i = 0; i < ip.size(); i++)
    {
        if (!WebServeUtils::isNumber(ip[i]))
            return (false);
    }

    return (true);
}

bool WebServeUtils::isValidPort(const std::string &str)
{
    if (str.empty() || WebServeUtils::onlySpaces(str))
        return (false);
    if (str.length() > 5)
        return (false);
    if (!WebServeUtils::isNumber(str))
        return (false);
    int port = std::atoi(str.c_str());
    if (port > 65536 || port < 0)
        return (false);
    return (true);
}

bool WebServeUtils::ischar(char c)
{
    return ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'));
}

bool WebServeUtils::isdigit(char c)
{
    return ((c >= '0' && c <= '9'));
}

std::vector<std::string> WebServeUtils::splitWithChar(const std::string &str, char c)
{
    std::istringstream iss(str);

    std::vector<std::string> res;
    std::string token;

    while (std::getline(iss, token, c))
        res.push_back(token);
    return (res);
}

size_t WebServeUtils::countChar(const std::string &str, char c)
{
    size_t count = 0;
    for (size_t i = 0; str[i]; i++)
    {
        if (str[i] == c)
            count++;
    }
    return (count);
}

bool WebServeUtils::isValidServerName(const std::string &str)
{
    if (str.empty() || WebServeUtils::onlySpaces(str))
        return (false);
    if (WebServeUtils::isValidIp(str))
        return (true);
    for (size_t i = 0; str[i]; i++)
    {
        if (str[i] != '.' && str[i] != '-' && !WebServeUtils::ischar(str[i]))
            return (false);
    }
    std::vector<std::string> s = WebServeUtils::splitWithChar(str, '.');
    for (size_t i = 0; i < s.size(); i++)
    {
        const std::string &extracted = s[i];
        if (extracted[0] == '-' || extracted[extracted.length() - 1] == '-')
            return (false);
    }
    return (true);
}

size_t WebServeUtils::toLongInt(const std::string &str)
{
    size_t result = 0;

    size_t i = 0;
    while (str[i])
    {
        result *= 10;
        result += str[i] - 48;
        i++;
    }
    return (result);
}

bool WebServeUtils::isValidHttpStatusCode(int code)
{
    if (code < 0)
        return (false);
    return (code >= 100 && code < 600);
}

size_t WebServeUtils::toBytes(char c, size_t num)
{
    if (c == 'k')
        return (num * 1024);
    else if (c == 'm')
        return (num * 1024 * 1024);
    else if (c == 'g')
        return (num * 1024 * 1024 * 1024);
    else
        throw ConfigException("Not Valild client Max body");
    return (0);
}

char WebServeUtils::toLower(char c)
{
    return (c >= 'A' && c <= 'Z' ? (c + 32) : c);
}

// a path from the config always starts from the project folder: "/var/www" -> "./var/www"
std::string WebServeUtils::toProjectPath(const std::string &path)
{
    std::vector<std::string> parts = splitWithChar(path, '/');
    for (size_t i = 0; i < parts.size(); i++)
    {
        if (parts[i] == "..")
            throw ConfigException("'..' is not allowed in path " + path);
    }
    if (path[0] == '/')
        return ("." + path);
    return (path);
}

std::string WebServeUtils::escapeHtml(const std::string &str)
{
    std::string result;

    for (size_t i = 0; i < str.length(); i++)
    {
        if (str[i] == '<')
            result += "&lt;";
        else if (str[i] == '>')
            result += "&gt;";
        else if (str[i] == '&')
            result += "&amp;";
        else if (str[i] == '"')
            result += "&quot;";
        else
            result += str[i];
    }
    return (result);
}

// "my file.txt" -> "my%20file.txt"
std::string WebServeUtils::encodeUrl(const std::string &path)
{
    const std::string safe = "/-_.~";
    const char *hex = "0123456789ABCDEF";
    std::string result;

    for (size_t i = 0; i < path.length(); i++)
    {
        unsigned char c = path[i];
        if (ischar(c) || isdigit(c) || safe.find(c) != std::string::npos)
            result += c;
        else
        {
            result += '%';
            result += hex[c >> 4];
            result += hex[c & 15];
        }
    }
    return (result);
}
