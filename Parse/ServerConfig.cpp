#include "../includes/ServerConfig.hpp"
#include "../includes/Config.hpp"
#include "../includes/Location.hpp"

// log msg for dup .. directives .

bool ServerConfig::isServerDirective(const std::string &str)
{
    return (Config::serverDirectives.find(str) != Config::serverDirectives.end());
}

ServerConfig::ServerConfig() : listen("8080"), host("127.0.0.1"), root("./www"), ClientMaxBodySize(1024 * 1024), is_default(false) {}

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
        setListenHelper(conf, args[1]);
    }
    else if (args[0] == "server_name")
        setServerNames(conf, args);
    else if (args[0] == "root")
    {
        if (args.size() != 2)
            throw ConfigException("Not Valid Root path"); // throw ..
        if (WebServeUtils::isValidPath(args[1]))
            conf.root = args[1];
        else
            throw ConfigException("Not Valid root");
    }
    else if (args[0] == "client_max_body_size")
    {
        // handle payload size
        if (args.size() != 2)
            throw ConfigException("Args for payload size must be 2 ");
        setClientMaxBody(conf, args[1]);
    }
    else if (args[0] == "error_page")
    {
        if (args.size() == 1)
            setErrorPages(conf, args);
    }
    else if (args[0] == "index")
    {
        if (args.size() == 1)
            throw ConfigException("Not Valid index ");
        setIndex(conf, args);
    }
    else
        throw ConfigException("Not VAlid Directive");
}

void ServerConfig::ifEmptySetDef()
{
    if (index.empty())
        index.insert("index.html");
}

std::ostream &operator<<(std::ostream &os, const ServerConfig &conf)
{
    std::cout << "is_default : " << conf.is_default << std::endl;
    std::cout << "listen : " << conf.listen << std::endl;
    std::cout << "host : " << conf.host << std::endl;
    WebServeUtils::setStringIter it = conf.serverNames.begin();
    std::cout << "ServerNames : ";
    while (it != conf.serverNames.end())
    {
        std::cout << "<" << *it << "> ";
        it++;
    }
    std::cout << std::endl;
    std::cout << "root : " << conf.root << std::endl;
    std::cout << "clientMaxBodySize : " << conf.ClientMaxBodySize << std::endl;

    WebServeUtils::mapIntStrIter it1 = conf.errorPage.begin();
    std::cout << "ErrorPages : " << std::endl;
    while (it1 != conf.errorPage.end())
    {
        std::cout << "\t" << it1->first << " -> " << it1->second << std::endl;
        it1++;
    }
    WebServeUtils::setStringIter it2 = conf.index.begin();
    std::cout << "index : ";
    while (it2 != conf.index.end())
    {
        std::cout << "<" << *it2 << "> ";
        it2++;
    }
    std::cout << std::endl;
    for (size_t i = 0; i < conf.locations.size(); i++)
        std::cout << conf.locations[i] << std::endl;
    return (os);
}
