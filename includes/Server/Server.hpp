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
#include <signal.h>
#include <sys/stat.h>
#include "WebServeUtils.hpp"
#include "EventPoller.hpp"
#include "HttpRequest.hpp"
#include "RequestParser.hpp"
#include "ServerConfig.hpp"
#include "ConfigParse.hpp"
#include "CgiHandler.hpp"
#include "RequestBody.hpp"
#include "Upload.hpp"

#define BACKLOG 128
#define	BUFFER_SIZE 65536
#define CGI_TIMEOUT 25				// seconds
#define CGI_MAX_OUTPUT 104857600	// 100 MB


enum ConnectionState {
	READING_HEADERS,
	READING_BODY,
	PROCESSING,
	WAITING_CGI,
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
    
    // Chunked transfer state
    enum ChunkState { READING_CHUNK_SIZE, READING_CHUNK_DATA, READING_TRAILERS } chunkState;
    size_t          currentChunkSize;
    size_t          chunkBytesRead;
    std::string     chunkedData;    // received but not decoded yet
    std::string     nextRequest;    // received after the end of the body
    
    RequestBody     body;
    Upload          upload;
    bool            isUpload;
    bool            refused;        // the error is sent: ignore the rest of the body
    
    std::string     headers;        // Parsed headers (separated from body)
    std::string     method;         // GET, POST, DELETE
    std::string     uri;            // /path/to/resource
    std::string     httpVersion;    // HTTP/1.1
    ServerConfig    config;         // the site that the last request asked for
    Location        location;
    
    ClientConnection() : fd(-1), serverFd(-1), state(READING_HEADERS),
                        writeOffset(0), lastActivity(0), keepAlive(false),
                        contentLength(-1), bodyBytesRead(0), isChunked(false),
                        chunkSize(0),
                        chunkState(READING_CHUNK_SIZE), currentChunkSize(0), chunkBytesRead(0),
                        isUpload(false), refused(false) {}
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
		void								receiveData(ClientConnection &conn, const char *data, size_t length);
		int									prepareBody(ClientConnection &conn);
		void								receiveBody(ClientConnection &conn, const char *data, size_t length);
		int									storeBody(ClientConnection &conn, const char *data, size_t length);
		void								refuse(ClientConnection &conn, int code);
		void								handleConnectionWrite(int clientFd);
		void								ProcessRequest(ClientConnection &conn);
		void								closeConnection(int clientFd);
		void								cleanupIdleConnections();

		// Request processing
		std::string							generateResponse(const HttpRequest &request, const ServerConfig &config, const Location &location);
		std::string							handleGetRequest(const std::string &path, const ServerConfig &config, const Location &location);
		std::string							handlePostRequest(const std::string &path, const ServerConfig &config);
		std::string							saveUpload(ClientConnection &conn);
		std::string							redirectResponse(const std::pair<int, std::string> &redirect, const ServerConfig &config);
		std::string							generateDirectoryListing(const std::string &folder, const std::string &path, const ServerConfig &config);
		std::string							handleDeleteRequest(const std::string &uri, const ServerConfig &config);

		// Request routing
		Location							findLocation(const ServerConfig &config, const std::string &path);


		// HTTP utilities
		std::string							getErrorPage(int statusCode, const std::string &text, const ServerConfig &config);
		std::string							getStatusLine(int statusCode);
		std::string							errorResponse(int code, const std::string &text, const ServerConfig &config);

		std::string							getContentType(const std::string &fileName);



		// Configuration and state
		std::string															_configPath;
		ConfigParse															_conf;

		//connection management
		std::map<int, ClientConnection>		_connections;
		// size_t								maxConnections;

		// Event handling
		EventPoller							_eventPoller;

		// CGI
		std::map<int, CgiProcess>			_cgis;			// client fd -> its running script
		std::map<int, int>					_cgiPipes;		// pipe fd   -> client fd
		std::vector<int>					_closeLater;	// pipes to close after this round of events
		bool								startCgi(ClientConnection &conn, const HttpRequest &request, const ServerConfig &config);
		void								handleCgiEvent(const Event &e);
		void								checkCgis();
		void								endCgi(int clientFd);
		void								closeCgiPipe(int &fd);
		void								queueResponse(ClientConnection &conn, const std::string &response);





		// new

		std::string	normalize(const std::string &path);

		// utils
		std::string	trim(const std::string &str);
		bool		parseContentLength(const std::string &value, long long &result);
		std::string	getHeaderValue(const std::string &headers, const std::string &headerName);
		void		sendErrorAndClose(int clientFd, int errorCode);
		int			processChunkedData(ClientConnection &conn, const char *received, size_t length);
	public:
		Server(const std::string &ConfigPath);
		~Server();

		void						init();
		void						run();
		void						stop();
		size_t						getActivateConnections() const;

};

void	ThrowIfNegative(int ret, const char *msg);