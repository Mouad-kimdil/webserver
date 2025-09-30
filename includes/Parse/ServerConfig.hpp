#pragma once

#include <map>
#include <iostream>
#include "ConfigParse.hpp"
// #include "Location.hpp"

#include <exception>


struct Location;

struct ServerConfig
{
    bool is_default;
    static int i;
    std::string listen;
    std::string host;
    std::set<std::string> serverNames;
    std::string root;
    long long ClientMaxBodySize;
    std::map<int, std::string> errorPage;
    std::set<std::string> index;
    std::vector<Location> locations;

    ServerConfig();
    ~ServerConfig();

    bool isServerDirective(const std::string &str);
    void setServerDirectives(ServerConfig &conf, const std::vector<std::string> &args);
    void setListenHelper(ServerConfig &conf, const std::string &str);
    void setServerNames(ServerConfig &conf, const std::vector<std::string> &args);
    void setClientMaxBody(ServerConfig &conf, const std::string &str);
    void setErrorPages(ServerConfig &conf, const std::vector<std::string> &args);
    void setIndex(ServerConfig &conf, const std::vector<std::string> &args);
    void ifEmptySetDef();
};

std::ostream &operator<<(std::ostream &os, const ServerConfig &conf);