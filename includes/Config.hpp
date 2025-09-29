#pragma once

#include "WebServeUtils.hpp"
#include "Location.hpp"
#include "ServerConfig.hpp"
#include <fstream>

enum Scope
{
  GLOBAL,
  HTTP,
  SERVER,
  LOCATION,
  NONE,
};

class Config
{
private:
  std::ifstream configFile;
  std::vector<std::string> Tokens;
  std::map<std::pair<int, std::string>, std::vector<ServerConfig> > configList;
  std::string error_log;
  // make it Private Unallowed to use .

  void parse_glob_directive(const std::vector<std::string> &tokens, size_t &i);
  bool isValidDirectiveLine(std::vector<std::string> &vec);
  bool isNotDirectiveLine(const std::string &str);
  void isValidFirstToken(const std::string &str);
  void findAndPushConf(ServerConfig &conf);
  int parseAndSetDirective(const Scope &s, ServerConfig &conf, Location &loc, size_t i);
  void parseHttp(const std::vector<std::string> &tokens, size_t &i, Scope &s);
  size_t parseServerDir(Scope &s, const std::vector<std::string> &tokens, ServerConfig &conf, size_t index);
  void parseServerBlock(Scope &s, const std::vector<std::string> &tokens, size_t &i);
  void parseLocationBlock(Scope &s, const std::vector<std::string> &tokens, ServerConfig &conf, size_t &i);
  size_t parseLocationDir(Scope &s, const std::vector<std::string> &tokens, Location &loc, size_t index);

  Config(const Config &);
  Config &operator=(const Config &);

public:
  Config(const std::string &configPath);
  ~Config();

  //

  void printServersConfig() const;
  void closeFile(void);
  void cleanAndThrow(const std::string &errMsg);
  void parseConfig();
  const std::map<std::pair<int, std::string>, std::vector<ServerConfig> > &getConfigList() const;

  const std::vector<ServerConfig> &operator[](const std::pair<int, std::string> &pair);
  static std::set<std::string> methods;
  static std::set<std::string> configTokens;
  static std::set<std::string> serverDirectives;
  static std::set<std::string> locationDirectives;
  static void setAllowedAttr(void);
  static bool isAttrSet(void);
};

// TODO : learn More About Exception
