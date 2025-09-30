#include "Logger.hpp"
#include <iostream>
#include <ctime>

std::ofstream Logger::_logFile;

void Logger::initLogger(const std::string &logPath)
{
    _logFile.open(logPath.c_str()); 

    if (!_logFile.is_open())
        throw std::runtime_error("cannot open log file");
}
void Logger::logError(TYPE_LOG type, const std::string &msg)
{
    time_t t = time(NULL);
    char timeStr[64];
    strftime(timeStr, sizeof(timeStr), "%Y-%m-%d %H:%M:%S", localtime(&t));
    
    std::string sanitized = msg;
    for (size_t i = 0; i < sanitized.length(); i++) {
        if (sanitized[i] == '\n' || sanitized[i] == '\r') {
            sanitized[i] = ' ';
        }
    }
    
    if (type == WARN)
        _logFile << "[Warn]\t[" << timeStr << "]\t" << sanitized << std::endl;
    else if (type == ERROR)
        _logFile << "[Error]\t[" << timeStr << "]\t" << sanitized << std::endl;
}