#pragma once

#include "WebServeUtils.hpp"

struct Location
{
    std::string path;
    std::string root;
    std::set<std::string> allowedMethods;
    std::set<std::string> index;
    std::string alias;
    int autoindex;
    std::map<std::string, std::string> cgiExtension;
    std::string uploadPath;
    std::map<int, std::string> errorPage;
    long long ClientMaxBodySize;
    std::pair<int, std::string> redirect; // status code, url {-1, ""}

    Location();
    ~Location();
    void setLocationDirectives(Location &loc, const std::vector<std::string> &args);
    void setLocationIndex(Location &loc, const std::vector<std::string> &args);
    void setAllowedMethods(Location &loc, const std::vector<std::string> &args);
    void setAutoindex(Location &loc, const std::vector<std::string> &args);
    void setCgiExtension(Location &loc, const std::vector<std::string> &args);
    void setLocationReturn(Location &loc, const std::vector<std::string> &args);
    void setLocationMaxBodySize(Location &loc, const std::string &str);
    void ifLocationEmptySetDef();
    void setLocationErrPage(Location &loc, const std::vector<std::string> &args);
    std::string aliasPath(const std::string &url) const;
    void printLocationConfig(void);
};

std::ostream &operator<<(std::ostream &os, const Location &loc);