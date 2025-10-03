#pragma once

#include <iostream>
#include <string>
#include <vector>

struct UpstreamServer {
    std::string host;
    int         port;
    int         weight;

    UpstreamServer() : port(8080), weight(1) {}
};

struct Upstream {
    std::string                 name;
    std::vector<UpstreamServer> servers;
};
