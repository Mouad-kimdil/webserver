#pragma once

#include <map>
#include <iostream>
#include "WebServeUtils.hpp"
// #include "Location.hpp"

struct Location;
#include <exception>

struct ServerConfig
{
    std::string listen;
    std::string host;
    std::set<std::string> serverNames;
    std::string root;
    size_t ClientMaxBodySize;
    std::map<int, std::string> errorPage;
    std::set<std::string> index;
    std::vector<Location> locations;
    bool is_default;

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