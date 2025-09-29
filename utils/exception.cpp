#include "exceptions.hpp"

ConfigException::ConfigException(const std::string &errMsg) : errMsg(errMsg) {}

ConfigException::~ConfigException() throw() {}

const char *ConfigException::what() const throw()
{
    return (this->errMsg.c_str());
}
