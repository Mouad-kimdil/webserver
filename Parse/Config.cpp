#include "../includes/Config.hpp"

std::set<std::string> Config::methods;
std::set<std::string> Config::configTokens;
std::set<std::string> Config::serverDirectives;
std::set<std::string> Config::locationDirectives;

// TODO add error_log to log warnings on run time maybe dups.
// TODO maybe added http scope to .

void Config::setAllowedAttr(void)
{
    methods.insert("POST");
    methods.insert("DELETE");
    methods.insert("GET");

    configTokens.insert("listen");
    configTokens.insert("host");
    configTokens.insert("server_name");
    configTokens.insert("error_page");
    configTokens.insert("error_log");
    configTokens.insert("cgi_path");
    configTokens.insert("client_max_body_size");
    configTokens.insert("root");
    configTokens.insert("index");
    configTokens.insert("allow_methods");
    configTokens.insert("autoindex");
    configTokens.insert("upload_store");
    configTokens.insert("cgi_extension");
    configTokens.insert("client_max_body_size");
    configTokens.insert("return");
    configTokens.insert("server");
    configTokens.insert("location");
    configTokens.insert("alias");
    configTokens.insert("http");
    configTokens.insert("{");
    configTokens.insert("}");

    serverDirectives.insert("listen");
    serverDirectives.insert("server_name");
    serverDirectives.insert("error_page");
    serverDirectives.insert("client_max_body_size");
    serverDirectives.insert("index");
    serverDirectives.insert("root");

    locationDirectives.insert("root");
    locationDirectives.insert("index");
    locationDirectives.insert("allow_methods");
    locationDirectives.insert("cgi_path");
    locationDirectives.insert("error_page");
    locationDirectives.insert("autoindex");
    locationDirectives.insert("upload_store");
    locationDirectives.insert("alias");
    locationDirectives.insert("cgi_extension");
    locationDirectives.insert("client_max_body_size");
    locationDirectives.insert("return");
}

bool Config::isAttrSet(void)
{
    if (Config::methods.empty() || Config::configTokens.empty() || Config::serverDirectives.empty() || Config::locationDirectives.empty())
        return (false);
    return (true);
}

bool Config::isValidDirectiveLine(std::vector<std::string> &vec)
{
    std::string last = vec.back();
    char c = WebServeUtils::back(last);

    if (last == ";")
        return (true);
    if (c == ';')
    {
        vec.back() = vec.back().substr(0, vec.back().length() - 1);
        vec.push_back(";");
        return (true);
    }
    return (false);
}

bool Config::isNotDirectiveLine(const std::string &str)
{
    return (str != "server" && str != "http" && str != "location" && str != "{" && str != "}");
}

void Config::isValidFirstToken(const std::string &str)
{
    if (configTokens.find(str) == configTokens.end())
    {
        cleanAndThrow("Not Valid Token in Config File " + str);
    }
}

Config::Config(const std::string &configPath)
{
    if (!Config::isAttrSet())
        throw ConfigException("Essential Attribute !!");
    if (configPath.empty() || WebServeUtils::onlySpaces(configPath))
        throw ConfigException("ConfigFile Not Valid");
    std::string ext = WebServeUtils::extractExtension(configPath);
    if (ext.empty() || ext != "conf")
        throw ConfigException("ConfigFile Not Valid");
    configFile.open(configPath.c_str());
    if (!configFile.is_open())
        throw ConfigException("Fail To Open ConfigFile");
    std::string line;

    int count = 0;
    while (std::getline(configFile, line))
    {
        std::string trim = WebServeUtils::strTrim(line);
        if (trim.empty() || trim[0] == '#')
            continue;
        std::vector<std::string> vec = WebServeUtils::split(trim);
        isValidFirstToken(vec.front());
        if (isNotDirectiveLine(vec.front()))
        {
            if (!isValidDirectiveLine(vec))
                throw ConfigException("syntax error Directive line must end with ;");
        }
        for (size_t i = 0; i < vec.size(); i++)
        {
            if (vec[i] == "{")
                count++;
            else if (vec[i] == "}")
                count--;
            Tokens.push_back(vec[i]);
        }
    }

    if (count != 0)
        cleanAndThrow("syntax error unMatched {}");
    closeFile();
    parseConfig();
}

Config::~Config()
{
    closeFile();
}

void Config::cleanAndThrow(const std::string &errMsg)
{
    closeFile();
    throw ConfigException(errMsg);
}

void Config::closeFile(void)
{
    if (configFile.is_open())
        configFile.close();
}

void Config::findAndPushConf(ServerConfig &conf)
{
    std::pair<int, std::string> listen = std::make_pair(std::atoi(conf.listen.c_str()), conf.host);
    WebServeUtils::mapConfIter target = configList.find(listen);

    if (target != configList.end())
    {
        conf.ifEmptySetDef();
        target->second.push_back(conf);
    }
    else
    {
        conf.is_default = true;
        conf.ifEmptySetDef();
        configList[listen].push_back(conf);
    }
}

bool is_global_scope_directive(const std::string &dir)
{
    return (dir == "error_log");
}

void Config::parse_glob_directive(const std::vector<std::string> &tokens, size_t &i)
{
    std::vector<std::string> ext_tokens;

    while (i < tokens.size() && tokens[i] != ";")
    {
        ext_tokens.push_back(tokens[i]);
        i++;
    }

    if (tokens[i] == ";")
        i++;

    std::cout << ext_tokens.size() << std::endl;
    if (ext_tokens.size() != 2)
        throw ConfigException("Not Valid " + ext_tokens[0]);
    size_t pos = tokens[1].rfind('.');
    if (pos != std::string::npos)
    {
        std::string ext = tokens[1].substr(pos, tokens[1].length() - 1);
        if (ext != ".log")
            throw ConfigException("Not Valid Ext for log file");
    }
    else
    {
        throw ConfigException("Not valid arg for error_log");
    }

    this->error_log = ext_tokens[1];
}

size_t Config::parseServerDir(Scope &s, const std::vector<std::string> &tokens, ServerConfig &conf, size_t index)
{
    (void)s;
    std::vector<std::string> ext_tokens;
    size_t i = index;

    while (i < tokens.size() && tokens[i] != ";")
    {
        ext_tokens.push_back(tokens[i]);
        i++;
    }
    if (tokens[i] == ";")
        i++;
    conf.setServerDirectives(conf, ext_tokens);
    return (i - index);
}

size_t Config::parseLocationDir(Scope &s, const std::vector<std::string> &tokens, Location &loc, size_t index)
{
    (void)s;
    std::vector<std::string> ext_tokens;
    size_t i = index;

    while (i < tokens.size() && tokens[i] != ";")
    {
        ext_tokens.push_back(tokens[i]);
        i++;
    }
    if (tokens[i] == ";")
        i++;
    loc.setLocationDirectives(loc, ext_tokens);
    return (i - index);
}

void Config::parseLocationBlock(Scope &s, const std::vector<std::string> &tokens, ServerConfig &conf, size_t &i)
{
    Location loc;
    if (WebServeUtils::isValidPath(tokens[i]))
    {
        loc.path = tokens[i];
        i++;
    }
    else
    {
        throw ConfigException("Not Valid Path For log");
    }

    if (tokens[i] == "{")
    {
        i++;
        s = LOCATION;
    }
    else
        throw ConfigException("Not Valid Start For Scope !!");

    while (i < tokens.size() && tokens[i] != "}")
    {
        if (Config::locationDirectives.find(tokens[i]) != Config::locationDirectives.end())
            i += parseLocationDir(s, tokens, loc, i);
        else
            throw ConfigException("Not Valid Dir line ");
    }
    if (tokens[i] == "}")
    {
        i++;
        s = SERVER;
        conf.locations.push_back(loc);
    }
    else
    {
        throw ConfigException("Not Valid end of scope");
    }
}

void Config::parseServerBlock(Scope &s, const std::vector<std::string> &tokens, size_t &i)
{
    if (tokens[i] == "{")
        i++;
    else
        throw ConfigException("Not Valid Start For Scope !!");

    ServerConfig conf;
    while (i < tokens.size() && tokens[i] != "}")
    {
        if (Config::serverDirectives.find(tokens[i]) != Config::serverDirectives.end())
            i += parseServerDir(s, tokens, conf, i);
        else if (tokens[i] == "location")
            parseLocationBlock(s, tokens, conf, ++i);
        else
            throw ConfigException("Not Valid Dir line " + tokens[i]);
    }
    if (tokens[i] == "}")
    {
        i++;
        findAndPushConf(conf);
        s = HTTP;
    }
    else
    {
        throw ConfigException("Not Valid scope");
    }
}

void Config::parseHttp(const std::vector<std::string> &tokens, size_t &i, Scope &s)
{
    if (s != GLOBAL || !this->configList.empty())
        throw ConfigException("http block must be in the Global scope && only one time");
    if (tokens[i] == "{")
    {
        s = HTTP;
        i++;
    }
    else
    {
        throw ConfigException("Not Valid start of Scope");
    }

    while (i < tokens.size() && tokens[i] != "}")
    {
        if (tokens[i] == "server")
        {
            i++;
            s = SERVER;
            parseServerBlock(s, tokens, i);
        }
        else
            throw ConfigException("Not Valid Content For HTTP scope " + tokens[i]);
    }
    if (tokens[i] == "}" && s == HTTP)
    {
        s = GLOBAL;
        i++;
    }
}

void Config::parseConfig()
{
    size_t i = 0;
    Scope scope = GLOBAL;
    ServerConfig conf;
    Location loc;
    while (i < Tokens.size())
    {
        if (is_global_scope_directive(Tokens[i]) && scope == GLOBAL)
        {
            parse_glob_directive(Tokens, i);
        }
        else if (Tokens[i] == "http")
        {
            i++;
            parseHttp(Tokens, i, scope);
        }
        else
            throw ConfigException("Not Valid Directive For Global Scope " + Tokens[i]);
    }
}

const std::vector<ServerConfig> &Config::operator[](const std::pair<int, std::string> &listen)
{
    if (configList.find(listen) != configList.end())
        return (configList[listen]);
    throw ConfigException("Key Not Found");
}

// print server config
void Config::printServersConfig() const
{
    WebServeUtils::mapServConf::const_iterator it = configList.begin();

    while (it != configList.end())
    {
        for (size_t i = 0; i < it->second.size(); i++)
        {
            std::cout << std::string(23, '-') << (i + 1) << std::string(23, '-') << std::endl;
            std::cout << it->second[i] << std::endl;
            std::cout << std::string(50, '-') << std::endl;
        }
        it++;
    }
}

const std::map<std::pair<int, std::string>, std::vector<ServerConfig> > &Config::getConfigList() const  {
    return (configList);
}
