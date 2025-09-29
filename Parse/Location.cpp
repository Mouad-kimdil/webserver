#include "../includes/Location.hpp"

// TODO default values for both Location && ServerConfig

Location::Location() : autoindex(false) {} // set default values letter .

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
    if (args.size() == 1)
        throw ConfigException("Not Valid Cgi Extensions ");

    for (size_t i = 1; i < args.size(); i++)
    {
        loc.cgiExtension.insert(args[i]);
    }
}

void Location::setLocationMaxBodySize(Location &loc, const std::string &str)
{
    if (WebServeUtils::isNumber(str))
    {
        std::cout << WebServeUtils::toLongInt(str) << std::endl;
        loc.ClientMaxBodySize = WebServeUtils::toLongInt(str);
    }
    else if (WebServeUtils::isNumber(str.substr(0, str.length() - 1)))
    {
        std::string num = str.substr(0, str.length() - 1);
        char c = str[str.length() - 1];
        std::cout << num << " ||| " << c << std::endl;
        loc.ClientMaxBodySize = WebServeUtils::toBytes(c, WebServeUtils::toLongInt(num)); // need to transform from K and M and G to bytes .
    }
    else
        throw ConfigException("Not Valid Paylod max Size");
}

void Location::setLocationReturn(Location &loc, const std::vector<std::string> &args)
{
    int code = std::atoi(args[1].c_str());
    if (args.size() == 2 && WebServeUtils::isValidHttpStatusCode(code))
        loc.redirect = std::make_pair(std::atoi(args[1].c_str()), "");
    else if (args.size() == 3 && WebServeUtils::isValidHttpStatusCode(code))
        loc.redirect = std::make_pair(code, args[2]);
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
    // if (args.empty())
    //     throw ConfigException("N")
    if (args[0] == "root")
    {
        if (args.size() != 2)
            throw ConfigException("root Args Not valid");
        if (WebServeUtils::isValidPath(args[1]))
            loc.root = args[1];
    }
    else if (args[0] == "index")
        setLocationIndex(loc, args);
    else if (args[0] == "allow_methods")
        setAllowedMethods(loc, args);
    else if (args[0] == "autoindex")
        setAutoindex(loc, args);
    else if (args[0] == "cgi_extension")
    {
        setCgiExtension(loc, args);
    }
    else if (args[0] == "client_max_body_size")
    {
        if (args.size() != 2)
            throw ConfigException("Args for payload size must be 2 ");
        setLocationMaxBodySize(loc, args[1]);
    }
    else if (args[0] == "return")
        setLocationReturn(loc, args);
    else if (args[0] == "upload_store")
    {
        if (args.size() != 2)
            throw ConfigException("not valid upload_path");
        if (WebServeUtils::isValidPath(args[1]))
            loc.uploadPath = args[1]; // TODO check for path .
        else
            throw ConfigException("Not Valid Upload Path");
    }
    else if (args[0] == "cgi_path")
    {
        if (args.size() == 1)
            throw ConfigException("Not Valid Cgi Path ...");
        for (size_t i = 1; i < args.size(); i++)
        {
            loc.cgi_path.insert(args[1]);
        }
    }
    else if (args[0] == "alias")
    {
        if (args.size() == 1)
            throw ConfigException("Not Valid alias arg");
        if (WebServeUtils::isValidPath(args[1]))
            loc.alias = args[1];
        else
            throw ConfigException("Not Valid Path For alias");
    }

    else if (args[0] == "error_page")
    {
        if (args.size() != 1)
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
    std::cout << "Location : " << loc.path << std::endl;
    std::cout << "\t root : " << loc.root << std::endl;
    std::cout << "\t allowed_methods: " << std::endl;
    WebServeUtils::setStringIter it = loc.allowedMethods.begin();
    while (it != loc.allowedMethods.end())
    {
        std::cout << "\t\t - " << *it << std::endl;
        it++;
    }
    std::cout << "\t alias : " << loc.alias << std::endl;
    std::cout << "\t upload_path : " << loc.uploadPath << std::endl;
    std::cout << "\t clientMaxBodySize : " << loc.ClientMaxBodySize << std::endl;
    std::cout << "\t index: " << std::endl;
    WebServeUtils::setStringIter it1 = loc.index.begin();
    while (it1 != loc.index.end())
    {
        std::cout << "\t\t - " << *it1 << std::endl;
        it1++;
    }
    std::cout << "\t redirect : " << loc.redirect.first << " -> " << loc.redirect.second << std::endl;
    return (os);
}