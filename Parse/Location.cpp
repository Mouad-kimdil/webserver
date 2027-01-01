#include "Location.hpp"
#include "Logger.hpp"

// TODO default values for both Location && ServerConfig

Location::Location() : autoindex(-1), ClientMaxBodySize(-1), redirect(-1, "") {} // set default values letter .

Location::~Location() {}

void Location::setLocationIndex(Location &loc, const std::vector<std::string> &args)
{
    if (args.size() == 1)
        throw ConfigException("index not valid");
    for (size_t i = 1; i < args.size(); i++)
        loc.index.insert(args[i]);
}

void Location::setAllowedMethods(Location &loc, const std::vector<std::string> &args)
{
    if (args.size() == 1)
        throw ConfigException("index not valid");
    for (size_t i = 1; i < args.size(); i++)
    {
        if (WebServeUtils::isAllowedMethod(args[i]))
            loc.allowedMethods.insert(args[i]);
        else
            throw ConfigException("Not Valid method");
    }
}

void Location::setAutoindex(Location &loc, const std::vector<std::string> &args)
{
    if (args.size() != 2)
        throw ConfigException("not valid autoindex");
    if (args[1] != "on" && args[1] != "off")
        throw ConfigException("not valid autoindex");
    loc.autoindex = args[1] == "on" ? true : false;
}

void Location::setCgiExtension(Location &loc, const std::vector<std::string> &args)
{
    if (args.size() != 3)
        throw ConfigException("Not Valid Cgi Extensions ");

    // check if is a extension first .. 
    
    loc.cgiExtension[args[1]] = args[2];

    // for (size_t i = 1; i < args.size(); i++)
    // {
    // }
}

void Location::setLocationMaxBodySize(Location &loc, const std::string &str)
{
    if (WebServeUtils::isNumber(str))
    {
        loc.ClientMaxBodySize = WebServeUtils::toLongInt(str);
    }
    else if (WebServeUtils::isNumber(str.substr(0, str.length() - 1)))
    {
        std::string num = str.substr(0, str.length() - 1);
        char c = WebServeUtils::toLower(str[str.length() - 1]);
        loc.ClientMaxBodySize = WebServeUtils::toBytes(c, WebServeUtils::toLongInt(num)); // need to transform from K and M and G to bytes .
    }
    else
        throw ConfigException("Not Valid Paylod max Size");
}

void Location::setLocationReturn(Location &loc, const std::vector<std::string> &args)
{
    int code = std::atoi(args[1].c_str());
    bool isRedirect = (code == 301 || code == 302 || code == 303 || code == 307 || code == 308);

    if (args.size() == 3 && isRedirect)
        loc.redirect = std::make_pair(code, args[2]);
    else if (args.size() == 2 && code >= 400 && code < 600)
        loc.redirect = std::make_pair(code, "");
    else
        throw ConfigException("Not Valid Return Args");
}

void Location::setLocationErrPage(Location &loc, const std::vector<std::string> &args)
{
    std::string path = args[args.size() - 1];
    if (!WebServeUtils::isValidPath(path))
        throw ConfigException("Not Valid Path For error Pages");

    for (size_t i = 1; i < args.size(); i++)
    {
        if (i < args.size() - 1)
        {
            int code = std::atoi(args[i].c_str());
            if (WebServeUtils::isNumber(args[i]) && args[i].length() == 3 && WebServeUtils::isValidHttpStatusCode(code))
                loc.errorPage[code] = path;
            else
                throw ConfigException("Not Valid Status Code For error page");
        }
    }
}

void Location::setLocationDirectives(Location &loc, const std::vector<std::string> &args)
{
    if (args[0] == "root")
    {
        if (args.size() != 2)
            throw ConfigException("root Args Not valid");
        if (!loc.root.empty())
        {
            Logger::logError(WARN, "duplicate root directive in location block, ignoring");
            return;
        }
        loc.root = WebServeUtils::toProjectPath(args[1]);
    }
    else if (args[0] == "index")
    {
        if (args.size() == 1)
            throw ConfigException("index not valid");
        if (!loc.index.empty())
        {
            Logger::logError(WARN, "duplicate index directive in location block, ignoring");
            return;
        }
        setLocationIndex(loc, args);
    }
    else if (args[0] == "allowed_methods")
    {
        if (args.size() == 1)
            throw ConfigException("allowed_methods not valid");
        if (!loc.allowedMethods.empty())
        {
            Logger::logError(WARN, "duplicate allowed_methods directive in location block, ignoring");
            return;
        }
        setAllowedMethods(loc, args);
    }
    else if (args[0] == "autoindex")
    {
        if (args.size() != 2)
            throw ConfigException("not valid autoindex");
        if (!loc.autoindex) // int if is equal to -1 instead 
        {
            Logger::logError(WARN, "duplicate autoindex directive in location block, ignoring");
            return;
        }
        setAutoindex(loc, args);
    }
    else if (args[0] == "cgi_extension")
    {
        if (args.size() != 3)
            throw ConfigException("Not Valid Cgi Extensions ");
        if(loc.cgiExtension.find(args[1]) != loc.cgiExtension.end())
        {
            Logger::logError(WARN, "duplicate cgi_extension directive in location block, ignoring");
            return ;
        } 
        setCgiExtension(loc, args);
    }
    else if (args[0] == "client_max_body_size")
    {
        if (args.size() != 2)
            throw ConfigException("Args for payload size must be 2 ");
        if (loc.ClientMaxBodySize != -1)
        {
            Logger::logError(WARN, "duplicate client_max_body_size directive in location block, ignoring");
            return ;
        }
        setLocationMaxBodySize(loc, args[1]);
    }
    else if (args[0] == "return")
    {
        if (args.size() != 2 && args.size() != 3)
            throw ConfigException("Not Valid Return Args");
        if (loc.redirect.first != -1 || !loc.redirect.second.empty())
        {
            Logger::logError(WARN, "duplicate return directive in location block, ignoring");
            return ;
        }
        setLocationReturn(loc, args);
    }
    else if (args[0] == "upload_store")
    {
        if (args.size() != 2)
            throw ConfigException("not valid upload_path");
        if (WebServeUtils::isValidPath(args[1]))
        {
            if (!loc.uploadPath.empty())
            {
                Logger::logError(WARN, "duplicate upload_path directive in location block, ignoring");
                return ;
            }
            loc.uploadPath = WebServeUtils::toProjectPath(args[1]);
        }
        else
            throw ConfigException("Not Valid Upload Path");
    }
    else if (args[0] == "alias")
    {
        if (args.size() == 1)
            throw ConfigException("Not Valid alias arg");
        if (!loc.alias.empty()) 
        {
            Logger::logError(WARN, "duplicate alias directive in location block, ignoring");
            return ;
        }
        loc.alias = WebServeUtils::toProjectPath(args[1]);
    }
    else if (args[0] == "error_page")
    {
        if (args.size() < 3)
            throw ConfigException("Not Valid error_page");
        if (loc.errorPage.find(std::atoi(args[1].c_str())) != loc.errorPage.end())
        {
            Logger::logError(WARN, "duplicate error_page directive in location block, ignoring");
            return ;
        }
        setLocationErrPage(loc, args);
    }
    else
        throw ConfigException("Not Valid Location Directive " + args[0]);
}

void Location::ifLocationEmptySetDef()
{
    if (allowedMethods.empty())
    {
        allowedMethods.insert("GET");
        allowedMethods.insert("POST");
    }
}

std::ostream &operator<<(std::ostream &os, const Location &loc)
{
    os << "Location: " << loc.path << std::endl;
    os << "\t root: " << loc.root << std::endl;
    os << "\t alias: " << loc.alias << std::endl;
    os << "\t upload_path: " << loc.uploadPath << std::endl;
    os << "\t clientMaxBodySize: " << loc.ClientMaxBodySize << std::endl;
    os << "\t autoindex: " << (loc.autoindex ? "on" : "off") << std::endl;
    
    // Print index files
    os << "\t index: ";
    if (loc.index.empty()) {
        os << "(none)";
    } else {
        bool first = true;
        for (std::set<std::string>::const_iterator it = loc.index.begin(); 
             it != loc.index.end(); ++it) {
            if (!first) os << ", ";
            os << *it;
            first = false;
        }
    }
    os << std::endl;
    
    // Print allowed methods
    os << "\t allowed_methods: ";
    if (loc.allowedMethods.empty()) {
        os << "(none)";
    } else {
        bool first = true;
        for (std::set<std::string>::const_iterator it = loc.allowedMethods.begin(); 
             it != loc.allowedMethods.end(); ++it) {
            if (!first) os << ", ";
            os << *it;
            first = false;
        }
    }
    os << std::endl;
    
    // Print CGI extensions
    os << "\t cgi_extensions: ";
    if (loc.cgiExtension.empty()) {
        os << "(none)";
    } else {
        os << std::endl;
        for (std::map<std::string, std::string>::const_iterator it = loc.cgiExtension.begin();
             it != loc.cgiExtension.end(); ++it) {
            os << "\t\t " << it->first << " -> " << it->second << std::endl;
        }
    }
    if (!loc.cgiExtension.empty()) {
        os << "\t";
    }
    os << std::endl;
    
    // Print error pages
    os << "\t error_pages: ";
    if (loc.errorPage.empty()) {
        os << "(none)";
    } else {
        os << std::endl;
        for (std::map<int, std::string>::const_iterator it = loc.errorPage.begin();
             it != loc.errorPage.end(); ++it) {
            os << "\t\t " << it->first << " -> " << it->second << std::endl;
        }
    }
    if (!loc.errorPage.empty()) {
        os << "\t";
    }
    os << std::endl;
    
    // Print redirect
    os << "\t redirect: ";
    if (loc.redirect.first == 0) {
        os << "(none)";
    } else {
        os << loc.redirect.first << " -> " << loc.redirect.second;
    }
    os << std::endl;
    
    return os;
}

void    Location::printLocationConfig(void) {
    std::cout << "================================" << std::endl;
    std::cout << "Location Configuration" << std::endl;
    std::cout << "================================" << std::endl;
    
    std::cout << "Path: " << path << std::endl;
    std::cout << "Root: " << root << std::endl;
    
    std::cout << "Allowed Methods: ";
    if (allowedMethods.empty()) {
        std::cout << "(none)";
    } else {
        std::set<std::string>::const_iterator it;
        for (it = allowedMethods.begin(); it != allowedMethods.end(); ++it) {
            if (it != allowedMethods.begin()) std::cout << ", ";
            std::cout << *it;
        }
    }
    std::cout << std::endl;
    
    std::cout << "Index Files: ";
    if (index.empty()) {
        std::cout << "(none)";
    } else {
        std::set<std::string>::const_iterator it;
        for (it = index.begin(); it != index.end(); ++it) {
            if (it != index.begin()) std::cout << ", ";
            std::cout << *it;
        }
    }
    std::cout << std::endl;
    
    std::cout << "Alias: " << alias << std::endl;
    std::cout << "Autoindex: " << (autoindex ? "on" : "off") << std::endl;
    
    std::cout << "CGI Extensions:" << std::endl;
    if (cgiExtension.empty()) {
        std::cout << "  (none)" << std::endl;
    } else {
        std::map<std::string, std::string>::const_iterator it;
        for (it = cgiExtension.begin(); it != cgiExtension.end(); ++it) {
            std::cout << "  " << it->first << " -> " << it->second << std::endl;
        }
    }
    
    std::cout << "Upload Path: " << uploadPath << std::endl;
    
    std::cout << "Error Pages:" << std::endl;
    if (errorPage.empty()) {
        std::cout << "  (none)" << std::endl;
    } else {
        std::map<int, std::string>::const_iterator it;
        for (it = errorPage.begin(); it != errorPage.end(); ++it) {
            std::cout << "  " << it->first << " -> " << it->second << std::endl;
        }
    }
    
    std::cout << "Client Max Body Size: " << ClientMaxBodySize << " bytes" << std::endl;
    std::cout << "Redirect: " << redirect.first << " -> " << redirect.second << std::endl;
    std::cout << "================================" << std::endl;
}

// with "location /docs { alias /files; }", /docs/one.txt is ./files/one.txt; returns "" without alias
std::string Location::aliasPath(const std::string &url) const
{
    std::string rest;

    if (url.length() > path.length())
        rest = url.substr(path.length());
    if (alias.empty() || rest.empty())
        return (alias);
    if (rest[0] == '/')
        return (alias + rest);
    // "/docs../secret" starts with "/docs" too, but it must not leave the folder
    if (path[path.length() - 1] != '/')
        return ("");
    return (alias + "/" + rest);
}
