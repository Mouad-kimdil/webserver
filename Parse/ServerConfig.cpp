#include "ServerConfig.hpp"
#include "Location.hpp"

// // log msg for dup .. directives .


int ServerConfig::i = 0;

bool ServerConfig::isServerDirective(const std::string &str)
{
    return (ConfigParse::serverDirectives.find(str) != ConfigParse::serverDirectives.end());
}

ServerConfig::ServerConfig() : is_default(false), ClientMaxBodySize(-1) {
    i++;
}

ServerConfig::~ServerConfig() {}

void ServerConfig::setListenHelper(ServerConfig &conf, const std::string &str)
{
    size_t index = str.find(':');
    if (index == 0)
    {
        std::string tmp = str.substr(1);
        if (WebServeUtils::isValidPort(tmp))
            conf.listen = tmp;
        else
            throw ConfigException("Not Valid Arg Listen");
    }
    else if (index != std::string::npos)
    {
        std::vector<std::string> vec = WebServeUtils::splitWithChar(str, ':');
        if (vec.size() != 2)
            throw ConfigException("Not valid listen with one arg and :");
        else
        {
            if (WebServeUtils::isNumber(vec[1]) && WebServeUtils::isValidPort(vec[1]) && WebServeUtils::isValidIp(vec[0]))
            {
                conf.listen = vec[1];
                conf.host = vec[0];
            }
            else
                throw ConfigException("NotValid listen value");
        }
    }
    else if (!WebServeUtils::isValidPort(str))
        throw ConfigException("Not Valid Port");
    else
        conf.listen = str;
}

void ServerConfig::setServerNames(ServerConfig &conf, const std::vector<std::string> &args)
{
    if (args.size() == 1)
        throw ConfigException("Not Valid Value For serverNames");
    for (size_t i = 1; i < args.size(); i++)
    {
        if (WebServeUtils::isValidServerName(args[i]))
        {
            if (conf.serverNames.find(args[i]) == conf.serverNames.end())
                conf.serverNames.insert(args[i]);
            else
                std::clog << "duplicate server Name <" << args[i] << "> !!" << std::endl;
        }
        else
            throw ConfigException("Not Valid serverNames value");
    }
}

void ServerConfig::setClientMaxBody(ServerConfig &conf, const std::string &str)
{
    if (WebServeUtils::isNumber(str))
    {
        conf.ClientMaxBodySize = WebServeUtils::toLongInt(str);
    }
    else if (str.length() && WebServeUtils::isNumber(str.substr(0, str.length() - 1)))
    {
        std::string num = str.substr(0, str.length() - 1);
        char c = WebServeUtils::toLower(str[str.length() - 1]);
        conf.ClientMaxBodySize = WebServeUtils::toBytes(c, WebServeUtils::toLongInt(num));
    }
    else
        throw ConfigException("Not Valid Paylod max Size");
}

void ServerConfig::setErrorPages(ServerConfig &conf, const std::vector<std::string> &args)
{
    if (conf.errorPage.find(std::atoi(args[1].c_str())) != conf.errorPage.end())
    {
        Logger::logError(WARN, "duplicate error_page directive in server block, ignoring");
        return;
    }
    std::string path = args[args.size() - 1];
    if (!WebServeUtils::isValidPath(path))
        throw ConfigException("Not Valid Path For error Pages");

    for (size_t i = 1; i < args.size(); i++)
    {
        if (i < args.size() - 1)
        {
            int code = std::atoi(args[i].c_str());
            if (WebServeUtils::isNumber(args[i]) && args[i].length() == 3 && WebServeUtils::isValidHttpStatusCode(code))
                conf.errorPage[code] = path;
            else
                throw ConfigException("Not Valid Status Code For error page");
        }
    }
}

void ServerConfig::setIndex(ServerConfig &conf, const std::vector<std::string> &args)
{
    for (size_t i = 1; i < args.size(); i++)
        conf.index.insert(args[i]);
}

void ServerConfig::setServerDirectives(ServerConfig &conf, const std::vector<std::string> &args)
{
    if (args.empty())
        return;
    if (!isServerDirective(args[0]))
        throw ConfigException("is Not Server directive :) " + args[0]);

    if (args[0] == "listen")
    {
        if (args.size() != 2)
            throw ConfigException("listen Args Not Valid");
        if (!conf.listen.empty())
        {
            Logger::logError(WARN, "duplicate listen directive in server block, ignoring");
            return;
        }
        setListenHelper(conf, args[1]);
    }
    else if (args[0] == "server_name")
        setServerNames(conf, args);
    else if (args[0] == "root")
    {
        if (args.size() != 2)
            throw ConfigException("Not Valid Root path");
        if (!conf.root.empty())
        {
            Logger::logError(WARN, "duplicate root directive in server block, ignoring");
            return;
        }
        conf.root = WebServeUtils::toProjectPath(args[1]);
    }
    else if (args[0] == "client_max_body_size")
    {
        if (args.size() != 2)
            throw ConfigException("Args for payload size must be 2");
        if (conf.ClientMaxBodySize != -1)
        {
            Logger::logError(WARN, "duplicate client_max_body_size directive in server block, ignoring");
            return;
        }
        setClientMaxBody(conf, args[1]);
    }
    else if (args[0] == "error_page")
    {
        if (args.size() > 1)
            setErrorPages(conf, args);
        else
            throw ConfigException("Not Valid error_page");
    }
    else if (args[0] == "index")
    {
        if (args.size() == 1)
            throw ConfigException("Not Valid index");
        if (!conf.index.empty())
        {
            Logger::logError(WARN, "duplicate index directive in server block, ignoring");
            return;
        }
        setIndex(conf, args);
    }
    else
        throw ConfigException("Not Valid Directive");
}

void ServerConfig::ifEmptySetDef()
{
    if (index.empty())
        index.insert("index.html");
}

std::ostream &operator<<(std::ostream &os, const ServerConfig &conf)
{
    os << "ServerConfig:\n";
    os << "  listen: " << conf.listen << "\n";
    os << "  host: " << conf.host << "\n";

    os << "  serverNames: ";
    for (std::set<std::string>::const_iterator it = conf.serverNames.begin(); it != conf.serverNames.end(); ++it)
    {
        os << *it;
        if (it != conf.serverNames.end())
            os << ", ";
    }
    os << "\n";

    os << "  root: " << conf.root << "\n";
    os << "  ClientMaxBodySize: " << conf.ClientMaxBodySize << "\n";

    os << "  errorPage:\n";
    for (std::map<int, std::string>::const_iterator it = conf.errorPage.begin(); it != conf.errorPage.end(); ++it)
    {
        os << "    " << it->first << " => " << it->second << "\n";
    }

    os << "  index: ";
    for (std::set<std::string>::const_iterator it = conf.index.begin(); it != conf.index.end(); ++it)
    {
        os << *it;
        if (it != conf.index.end())
            os << ", ";
    }
    os << "\n";

    os << "  locations:\n";
    for (size_t i = 0; i < conf.locations.size(); ++i)
    {
        // Assuming Location has operator<< implemented
        os << "    [" << i << "] " << conf.locations[i] << "\n";
    }

    os << "  is_default: " << (conf.is_default ? "true" : "false") << "\n";

    return os;
}

