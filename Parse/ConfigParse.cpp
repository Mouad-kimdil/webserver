#include "ConfigParse.hpp"
#include "ServerConfig.hpp"
#include "Location.hpp"  

std::set<std::string> ConfigParse::initGlobalDirectives()
{
    std::set<std::string> dirs;
    dirs.insert("error_log");
    return (dirs);
}

std::set<std::string> ConfigParse::initServerDirectives()
{
    std::set<std::string> dirs;
    dirs.insert("listen");
    dirs.insert("server_name");
    dirs.insert("root");
    dirs.insert("index");
    dirs.insert("error_page");
    dirs.insert("client_max_body_size");
    // dirs.insert("keepalive_timeout");
    // dirs.insert("send_timeout");
    return dirs;
}

std::set<std::string> ConfigParse::initLocationDirectives()
{
    std::set<std::string> dirs;
    dirs.insert("root");
    dirs.insert("index");
    dirs.insert("allowed_methods");
    dirs.insert("autoindex");
    dirs.insert("cgi_extension");
    dirs.insert("client_max_body_size");
    dirs.insert("return");
    dirs.insert("upload_store");
    dirs.insert("alias");
    dirs.insert("error_page");
    return dirs;
}

std::set<std::string> ConfigParse::initHttpMethods()
{
    std::set<std::string> methods;
    methods.insert("GET");
    methods.insert("POST");
    methods.insert("DELETE");
    // methods.insert("PUT");
    // methods.insert("HEAD");
    // methods.insert("OPTIONS");
    return methods;
}

const std::set<std::string> ConfigParse::globalDirectives = ConfigParse::initGlobalDirectives();
const std::set<std::string> ConfigParse::serverDirectives = ConfigParse::initServerDirectives();
const std::set<std::string> ConfigParse::locationDirectives = ConfigParse::initLocationDirectives();
const std::set<std::string> ConfigParse::methods = ConfigParse::initHttpMethods();


ConfigParse::~ConfigParse()
{}

ConfigParse::ConfigParse(const std::string &path) : _i(0), _errorLog("error.log")
{
    if (path.empty() || WebServeUtils::extractExtension(path) != "conf")
        throw ConfigException("Invalid Config File Path");
    tokenize(path);
    checkBraces();
    parse();
}

void ConfigParse::checkBraces()
{
    for (size_t j = 0; j < _tokens.size(); j++)
    {
        if (_tokens[j] == "{")
            braces.push('}');
        else if (_tokens[j] == "}" && !braces.empty())
            braces.pop();
    }

    if (!braces.empty())
        throw ConfigException("Missing closing brace");
}



static void skipComment(std::string &line)
{
    size_t pos = line.find('#');

    if (pos != std::string::npos)
        line = line.substr(0, pos);
}


// static bool isBlockDir(const std::string &token)
// {
//     return (token == "location" || token == "http" || token == "server"); // later i need to add types
// }

void ConfigParse::tokenize(const std::string &path)
{
    std::string line;
    std::ifstream file(path.c_str());
    if (!file.is_open())
        throw ConfigException("Cannot open config file " + path);
    
    while (std::getline(file, line))
    {
        skipComment(line);
        std::string trim = WebServeUtils::strTrim(line);
        if (trim.empty())
            continue ;
        std::istringstream iss(trim);
        std::string token;
        while (iss >> token)
        {
            if (WebServeUtils::back(token) == ';' && token.length() > 1)
            {
                _tokens.push_back(token.substr(0, token.length() - 1));
                _tokens.push_back(";");
            }
            else
                _tokens.push_back(token);
        }
    }

    file.close();
}


void ConfigParse::parseGlobalDirs()
{

    std::vector<std::string> args;

    while (_i < _tokens.size() && _tokens[_i] != ";")
    {
        args.push_back(_tokens[_i]);
        _i++;
    }

    if (args.size() != 1)
        throw ConfigException("error_log requires exactly one argument");
    if (_i < _tokens.size() && _tokens[_i] != ";")
        throw ConfigException("simple directives must end with ';'");
    else
        _i++;
    _errorLog = args[0];
}

// start

const std::map<std::string, Upstream>   &ConfigParse::getUpstreams() const {
    return (_upstreams);
}

const Upstream  &ConfigParse::getUpstream(const std::string &name) const {
    std::map<std::string, Upstream>::const_iterator it = _upstreams.begin();
    if (it == _upstreams.end()) {
        throw ConfigException("Upstream '" + name + "' not found");
    }
    return (it->second);
}

std::set<std::string>   ConfigParse::initUpstreamDirectives() {
    std::set<std::string> dirs;
    dirs.insert("server");
    return (dirs);
}

void    ConfigParse::parseUpstreamServer(Upstream &upstream) {
    UpstreamServer  server;

    if (_i < _tokens.size()) {
        std::string addr = _tokens[_i];
        size_t  colonPos = addr.find(":");
        if (colonPos != std::string::npos) {
            server.host = addr.substr(0, colonPos);
            server.port = atoi(addr.substr(colonPos + 1).c_str());
        }
        else {
            server.host = addr;
            server.port = 80;
        }
        _i++;
    }
    while (_i < _tokens.size() && _tokens[_i] != ";") {
        std::string param = _tokens[_i];
        if (param.find("weight=") == 0) {
            server.weight = atoi(param.substr(7).c_str());
            _i++;
        }
    }
    if (_i < _tokens.size() && _tokens[_i] == ";") {
        _i++;
        upstream.servers.push_back(server);
    }
    else {
        throw ConfigException("Expected ';' after upstream server directive");
    }
}

void    ConfigParse::parseUpstreamBlock() {
    Upstream    upstream;

    if (_i < _tokens.size()) {
        upstream.name = _tokens[_i];
        _i++;
    }
    if (_tokens[_i] == "{") {
        _i++;
    }
    else {
        throw ConfigException("Expected '{' after upstream name");
    }
    while (_i < _tokens.size() && _tokens[_i] != "}") {
        if (_tokens[_i] == "server") {
            _i++;
            parseUpstreamServer(upstream);
        }
        else {
            throw ConfigException("Invalid directive in upstream block " + _tokens[_i]);
        }
    }
    if (_tokens[_i] == "}") {
        _i++;
        _upstreams[upstream.name] = upstream;
    }
}

// end 

void ConfigParse::parse()
{
    while (_i < _tokens.size())
    {
        if (ConfigParse::globalDirectives.find(_tokens[_i]) != ConfigParse::globalDirectives.end()) 
        {
            _i++;
            parseGlobalDirs();
        }
        else if (_tokens[_i] == "http")
        {
            _i++;
            parseHttpBlock();
        }
        // temp
        else if (_tokens[_i] == "upstream") {
            _i++;
            parseUpstreamBlock();
        }
        else
            throw ConfigException("invalid directive in global scope " + _tokens[_i]);
    }
}


void ConfigParse::parseSimpleDirective(ServerConfig *conf, Location *loc)
{
    std::vector<std::string> args;

    while (_i < _tokens.size() && _tokens[_i] != ";")
    {
        args.push_back(_tokens[_i]);
        _i++;
    }

    if (_i < _tokens.size() && _tokens[_i] != ";")
        throw ConfigException("not valid end of simple directive " + _tokens[_i] + " must end with ';'");
    else
        _i++;

    if (loc)
        loc->setLocationDirectives(*loc, args);
    else
        conf->setServerDirectives(*conf, args);
}


void ConfigParse::parseLocationBlock(ServerConfig &conf)
{
    Location loc;
    if (WebServeUtils::isValidPath(_tokens[_i]))
    {
        loc.path = _tokens[_i]; 
        _i++;
    }
    else
        throw ConfigException("not valid path for location");
    if (_tokens[_i] == "{")
        _i++;
    else
        throw ConfigException("not valid start of location block " + _tokens[_i]);
    while (_i < _tokens.size() && _tokens[_i] != "}")
    {
        if (locationDirectives.find(_tokens[_i]) != locationDirectives.end())
            parseSimpleDirective(NULL, &loc);
        else
            throw ConfigException("not valid directive inside location block " + _tokens[_i]);
    }


    if (_i < _tokens.size() && _tokens[_i] == "}")
    {
        _i++;
        inheritDefaultLocConfig(loc, conf);
        conf.locations.push_back(loc);
    }
    else
        throw ConfigException("not valid end of location block " + _tokens[_i]);
    _block = SERVER;
}

void ConfigParse::parseServerBlock()
{
    if (_tokens[_i] == "{")
        _i++;
    else
        throw ConfigException("not valid start of server block " + _tokens[_i]);
    _block = SERVER;
    ServerConfig conf;
    while (_i < _tokens.size() && _tokens[_i] != "}")
    {
        if (_tokens[_i] == "location")
        {
            _i++;
            parseLocationBlock(conf);
        }
        else if (serverDirectives.find(_tokens[_i]) != serverDirectives.end())
        {
            parseSimpleDirective(&conf, NULL); // the same function but in the location directive set i pass server conf as NULL . 
            // parse server directive ..
        }
        else
            throw ConfigException("not valid directive inside server block " + _tokens[_i]);
    }

    if (_i < _tokens.size() && _tokens[_i] == "}")
    {
        _i++;
        inheritDefaultServConfig(conf);
        // if already exists with the same ip and port check the server name 
        // map[ip:port, servernames]   
        std::pair<std::string, std::string> param =  std::make_pair(conf.host, conf.listen);
        std::string str = conf.host + ":" + conf.listen;
        std::pair<std::string, std::set<std::string> > id = std::make_pair(str, conf.serverNames);

        if (checkDupMap.find(id) != checkDupMap.end())
        {
            conf.i -= 1;
            Logger::logError(WARN, "Duplicate server configuration found for ignore " + str);
            _block = HTTP;
            return;
        }
        if (listenPairs.find(param) != listenPairs.end())
        {
            conf.is_default = false;
            _configList.push_back(conf);
        }
        else
        {
            conf.is_default = true;
            listenPairs.insert(param);    
            _configList.push_back(conf);
        }
        checkDupMap[id] = conf;
        confRegister[param].push_back(conf);
        // find and push conf . 
    }
    else
        throw ConfigException("not valid end of server block " + _tokens[_i]);
    _block = HTTP;

}

void ConfigParse::inheritDefaultServConfig(ServerConfig &conf)
{
    if (conf.listen.empty())
        conf.listen = "8080";
    if (conf.host.empty())
        conf.host = "0.0.0.0";
    if (conf.root.empty())
        conf.root = "./www";
    if (conf.ClientMaxBodySize == 0)
        conf.ClientMaxBodySize = 1048576;
    if (conf.index.empty())
        conf.index.insert("index.html");
}

void ConfigParse::inheritDefaultLocConfig(Location &loc, const ServerConfig &conf)
{
    if (loc.root.empty())
        loc.root = conf.root;
    if (loc.index.empty())
        loc.index = conf.index;
    if (loc.ClientMaxBodySize == 0)
        loc.ClientMaxBodySize = conf.ClientMaxBodySize;
    if (loc.allowedMethods.empty())
        loc.allowedMethods.insert("GET");
}


void ConfigParse::parseHttpBlock()
{
    Logger::initLogger(_errorLog);
    if (!_configList.empty())
        throw ConfigException("not valid config only one http");
    
    if (_tokens[_i] == "{")
        _i++;
    else
        throw ConfigException("not valid start of http block " + _tokens[_i]);
    
    _block = HTTP;
    while (_i < _tokens.size() && _tokens[_i] != "}") 
    {
        if (_tokens[_i] == "server")
        {
            _i++;
            parseServerBlock();
        }
        else
            throw ConfigException("not valid directive inside http block " + _tokens[_i]);
    }
    if (_i < _tokens.size() && _tokens[_i] != "}")
        throw ConfigException("not valid end of http block " + _tokens[_i]);
    else
        _i++;
}

// config

const std::vector<ServerConfig> &ConfigParse::getConfigList() const
{
    return (this->_configList);
}

const std::set<std::pair<std::string, std::string> > &ConfigParse::getListenPairs() const
{
    return (this->listenPairs);
}


void ConfigParse::printConfig() const
{
    for (size_t i = 0; i < _configList.size(); i++)
    {
        std::cout << "============== server " << (i + 1) << " ============" << std::endl;
        std::cout << _configList[i] << std::endl;
        std::cout << "==============================================" << std::endl;
    }
    // std::cout << "-------------------------------" << std::endl;
    // std::set<std::pair<std::string, std::string> >::iterator it = listenPairs.begin();

    // while (it != listenPairs.end())
    // {
    //     std::cout << (*it).first << " || " << (*it).second << std::endl;
    //     it++;
    // }
    // map[000]
}


const std::map<std::pair<std::string, std::string>, std::vector<ServerConfig> > &ConfigParse::getConfRegister() const
{
    return (this->confRegister);
}
