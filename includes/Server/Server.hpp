#pragma once

#include <vector>
#include <fcntl.h>
#include <map>
#include <set>
#include <cstring>
#include <iostream>
#include <sys/socket.h>
#include <sys/types.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netdb.h>
#include <cstdlib>
#include <stdexcept>
#include <cerrno>
#include <unistd.h>
#include <fstream>
#include <string>
#include <sstream>
#include <time.h>
#include <sys/wait.h>
#include <signal.h>
#include <sys/stat.h>
#include "WebServeUtils.hpp"
#include "EventPoller.hpp"
#include "HttpRequest.hpp"
#include "RequestParser.hpp"
#include "ServerConfig.hpp"
#include "ConfigParse.hpp"

#define BACKLOG 128
#define	BUFFER_SIZE 4096
#define	SERVER_LOG "server.log"
#define SERVER_ERR_LOG "server_error.log"

enum ConnectionState {
	READING_HEADERS,
	READING_BODY,
	PROCESSING,
	WRITING_RESPONSE,
	KEEP_ALIVE_IDLE
};

struct ClientConnection {
    int             fd;
    int             serverFd;
    ConnectionState state;
    std::string     readBuffer;
    std::string     writeBuffer;
    size_t          writeOffset;
    time_t          lastActivity;
    bool            keepAlive;
    long long       contentLength;
    long long       bodyBytesRead;
    bool            isChunked;
	size_t			chunkSize;
    long long       maxBodySize;
    
    // Chunked transfer state
    enum ChunkState { READING_CHUNK_SIZE, READING_CHUNK_DATA } chunkState;
    size_t          currentChunkSize;
    size_t          chunkBytesRead;
    std::string     bodyData;       // Accumulated body content for chunked
    
    std::string     headers;        // Parsed headers (separated from body)
    size_t          headerEndPos;   // Position where headers end
    std::string     method;         // GET, POST, DELETE
    std::string     uri;            // /path/to/resource
    std::string     httpVersion;    // HTTP/1.1
    
    ClientConnection() : fd(-1), serverFd(-1), state(READING_HEADERS),
                        writeOffset(0), lastActivity(0), keepAlive(false),
                        contentLength(-1), bodyBytesRead(0), isChunked(false),
                        chunkSize(0), maxBodySize(1048576),
                        chunkState(READING_CHUNK_SIZE), currentChunkSize(0), chunkBytesRead(0),
                        headerEndPos(0) {}
};

class Server {
	private:
		// multi socket setup
		void										setupSockets();
		void										setupSocket(const std::pair<std::string, std::string> &param);
		bool										isServerSocket(int fd);
		std::map<int, std::pair<int, std::string> > _serverSockets;

		// server config lookup
		ServerConfig						findServerConfig(int serverFd, const std::string &hostHeader);

		// connection lifecycle
		void								acceptNewConnections(int serverFd);
		void								handleConnectionRead(int clientFd);
		void								handleConnectionWrite(int clientFd);
		void								ProcessRequest(ClientConnection &conn);
		void								closeConnection(int clientFd);
		void								cleanupIdleConnections();

		// Request processing
		std::string							generateResponse(const HttpRequest &request, const ServerConfig &config);
		std::string							handleGetRequest(const std::string &path, const ServerConfig &config, const Location &location);
		std::string							handlePostRequest(const std::string &path, const std::string &request, const ServerConfig &config);

		// Request routing
		Location							findLocation(const ServerConfig &config, const std::string &path);
		std::string							serverRequest(const ServerConfig &config, const Location *loc, const HttpRequest& req);

		// HTTP utilities
		std::string							getErrorPage(int statusCode, ServerConfig& config);
		std::string							getStatusLine(int statusCode);
		std::string							buildHttpResponse(int statusCode, const std::string &contentType, const std::string &body);
		std::string							getContentType(const std::string &fileName);

		// worker and master methods
		void								spawnWorkers();
		void								monitorWorkers();

		// Configuration and state
		std::string															_configPath;
		ConfigParse															_conf;

		//connection management
		std::map<int, ClientConnection>		_connections;
		// size_t								maxConnections;

		// Event handling
		EventPoller							_eventPoller;

		// worker and master utils
		int									numWorkers;
		std::vector<pid_t>					workerPids;
		bool								isMaster;

		// log file
		std::ofstream						file;
		void								logMessage(std::ostringstream &oss);

		// new

		std::string	normalize(const std::string &path);

		// utils
		std::string	trim(const std::string &str);
		bool		parseContentLength(const std::string &value, long long &result);
		std::string	getHeaderValue(const std::string &headers, const std::string &headerName);
		void		sendErrorAndClose(int clientFd, int errorCode);
		void		processChunkedData(ClientConnection &conn);
	public:
		Server(const std::string &ConfigPath);
		~Server();

		void						init();
		void						run();
		void						stop();
		size_t						getActivateConnections() const;
		void						runMaster();
		void						runWorker();
};

void	ThrowIfNegative(int ret, const char *msg);