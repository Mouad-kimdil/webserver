#include "exceptions.hpp"
#include <stdexcept>
#include <cstring>
#include <cerrno>

ConfigException::ConfigException(const std::string &errMsg) : errMsg(errMsg) {}

ConfigException::~ConfigException() throw() {}

const char *ConfigException::what() const throw()
{
    return (this->errMsg.c_str());
}

void ThrowIfNegative(int ret, const char *msg) {
    if (ret < 0) {
        throw std::runtime_error(std::string(msg) + ": " + strerror(errno));
    }
}
