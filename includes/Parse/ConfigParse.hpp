#pragma once

#include <vector>
#include <iostream>
#include <fstream>
#include <string>
#include <sstream>
#include <set>
#include <map>
#include "WebServeUtils.hpp"
#include "Logger.hpp"
#include "Upstream.hpp"
#include <stack>
// #include "ServerConfig.hpp"


enum BLOCK
{
    GLOBAL,
    HTTP,
    SERVER,
    LOCATION
};


struct ServerConfig;
struct Location;

class ConfigParse
{
    private :
        std::ifstream _configFile;
        BLOCK _block; // current parsing block .. in config file .
        size_t _i; // current index of tokens
        
        std::map<std::pair<std::string, std::string>, std::vector<ServerConfig> > confRegister; // group the conf by ip and port {ip, port} => vector of config .. 

        std::map<std::pair<std::string, std::set<std::string> >, ServerConfig> checkDupMap;
        std::vector<std::string> _tokens; // tokens of config (parsing)
        std::vector<ServerConfig> _configList; // map of server config , the ones that have simillar ip and port groups toghter .
        void tokenize(const std::string &configPath);
        std::set<std::pair<std::string, std::string> > listenPairs; // ip port  /// 
        std::string _errorLog;
        std::stack<char> braces;

        void parse();
        void parseGlobalDirs();
        void parseHttpBlock();
        void parseServerBlock();
        void parseLocationBlock(ServerConfig &conf);
        void parseSimpleDirective(ServerConfig *conf, Location *loc);
        void inheritDefaultServConfig(ServerConfig &conf);
        void inheritDefaultLocConfig(Location &loc, const ServerConfig &conf);

        //void closeFile(void);

        ConfigParse(const ConfigParse &); 
        void checkBraces();
        // checkHealth
        ConfigParse &operator=(const ConfigParse &);

        // temporary parsing for upstream
        std::map<std::string, Upstream> _upstreams;
        void    parseUpstreamServer(Upstream &upstream);
    public :
        ConfigParse(const std::string &path);
        ~ConfigParse();


        // implement getter for necessary data;
        void printConfig() const;
        const std::vector<ServerConfig> &getConfigList() const;
        const std::set<std::pair<std::string, std::string> > &getListenPairs() const;
        const std::map<std::pair<std::string, std::string>, std::vector<ServerConfig> > &getConfRegister() const;

        // getConfigLIst
        // getlogFile
        // getlistenPairs

        const static  std::set<std::string> methods; // allowed methods . (POST | GET | DELETE)
        const static  std::set<std::string> globalDirectives;
        const static  std::set<std::string> serverDirectives;
        const static  std::set<std::string> locationDirectives;

        static std::set<std::string> initGlobalDirectives();
        static std::set<std::string> initServerDirectives();
        static std::set<std::string> initLocationDirectives();
        static std::set<std::string> initHttpMethods();

        // temp for upstream
        std::set<std::string>   initUpstreamDirectives();
        void    parseUpstreamBlock();
        const std::map<std::string, Upstream> &getUpstreams() const;
        const Upstream  &getUpstream(const std::string &name) const;
};