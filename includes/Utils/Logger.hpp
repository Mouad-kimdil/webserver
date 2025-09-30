#pragma once
#include <fstream>


enum TYPE_LOG
{
    WARN,
    ERROR
};

class Logger
{
    private :
        static std::ofstream _logFile;
        Logger();
    public :
        static void initLogger(const std::string &logPath);
        static void logError(TYPE_LOG type, const std::string &msg);
};