#pragma once
#include <string>
#include <iostream>
#include <exception>

class ConfigException : public std::exception
{
private:
    std::string errMsg;

public:
    ConfigException(const std::string &errMsg);
    ~ConfigException() throw();
    const char *what() const throw();
};