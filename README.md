# Webserv

An HTTP/1.1 web server written in C++98, built from scratch as part of the 42 School curriculum.

![C++](https://img.shields.io/badge/C++-98-blue.svg)

## About

Webserv is an HTTP/1.1 web server that handles client requests over TCP. It uses an event-driven architecture for I/O multiplexing and covers network programming, socket management, HTTP parsing, and concurrent connection handling.

## Features

- Core HTTP/1.1 request and response handling
- GET, POST, and DELETE methods
- Event-driven I/O multiplexing using epoll (Linux) and kqueue (macOS)
- NGINX-like configuration file format
- Virtual hosting with multiple server blocks
- CGI script execution (.php, .py, .pl)
- Chunked transfer encoding for request bodies
- Keep-alive connections
- Configurable error pages (404, 500, etc.)
- Optional directory listing (autoindex)
- HTTP redirects (301, 302, etc.)
- File uploads with configurable body size limits
- Logging for debugging and monitoring

## Architecture

The server is organized around three core components: an event poller for I/O multiplexing, a configuration parser for NGINX-style config files, and a logger for runtime output. The event poller uses epoll on Linux and kqueue on macOS. Incoming connections are managed by a connection handler that parses HTTP requests and builds responses through dedicated request and response modules.

## Installation

### Prerequisites

- C++ compiler with C++98 support (g++, clang++)
- Make
- Supported platforms: Linux (epoll), macOS (kqueue)

### Build

```bash
git clone https://github.com/Mouad-kimdil/webserver.git
cd webserver
make
```

Additional make targets:

```bash
make clean   # Remove object files
make fclean  # Remove object files and binary
make re      # Rebuild from scratch
```

## Usage

### Basic Usage

```bash
./webserv
./webserv configs/your_config.conf
```

### Testing

Manual checks with curl:

```bash
curl http://localhost:8081/
curl -X POST -d "data=test" http://localhost:8081/upload/
```

You can also open `http://localhost:8081` in a web browser.

### 42 Evaluation Testers

The official 42 School test binaries (`tester` and `cgi_tester`) are not included in this repository because of their size. Obtain them from the webserv subject resources or your campus, then place them in the `testers/` directory:

```bash
mkdir -p testers
cp /path/to/tester testers/tester
cp /path/to/cgi_tester testers/cgi_tester
chmod +x testers/tester testers/cgi_tester
```

Run the server first, then execute the testers from another terminal:

```bash
./testers/tester http://localhost:8081
./testers/cgi_tester
```

For setup requirements and expected directory layout, see the [42 webserv tester documentation](https://42seoul.gitbook.io/webserv/or-tester).

## Configuration

The server uses an NGINX-like configuration format. Configuration files are located in the `configs/` directory.

A path that starts with `/` means the project folder, so `/var/www/html` is `./var/www/html`. Only CGI interpreters are real paths on the machine.

### Configuration Example

```nginx
error_log error.log;

http {
    server {
        listen 8081;
        server_name localhost www.localhost;
        root /var/www/html;
        index index.html;
        client_max_body_size 10M;
        
        error_page 404 /404.html;
        error_page 500 /500.html;

        location / {
            allowed_methods GET POST DELETE;
            autoindex off;
        }

        location /upload/ {
            allowed_methods GET POST DELETE;
            upload_store /var/www/html/uploads;
            client_max_body_size 100M;
        }

        location /cgi-bin/ {
            root /var/www/cgi-bin;
            cgi_extension .php /usr/bin/php;
            cgi_extension .py /usr/bin/python3;
            allowed_methods GET POST;
        }

        location /old-page {
            return 301 /new-page;
        }
    }
}
```

### Configuration Directives

| Directive | Description |
|-----------|-------------|
| `listen` | Port and optional IP address to listen on |
| `server_name` | Virtual host names |
| `root` | Document root directory |
| `index` | Default index file |
| `error_page` | Custom error pages, inside the site's `root` |
| `client_max_body_size` | Maximum allowed request body size |
| `upload_store` | Folder where uploaded files are saved |
| `alias` | Folder that replaces the location path |
| `allowed_methods` | Permitted HTTP methods |
| `autoindex` | Enable/disable directory listing |
| `cgi_extension` | CGI script extensions and interpreters |
| `return` | HTTP redirects |

## Project Structure

```
webserver/
├── configs/                 # Configuration files
│   ├── default.conf         # Main config, one location per feature
│   ├── multi_server.conf    # Three websites
│   └── invalid.conf         # Parse errors, must fail
├── includes/                # Header files
│   ├── Parse/
│   ├── Request/
│   ├── Response/
│   ├── Server/
│   └── Utils/
├── Parse/                   # Configuration parsing
├── Request/                 # HTTP request handling
├── Response/                # HTTP response building
├── Server/                  # Core server implementation
├── Utils/                   # Utility functions
├── var/tmp/                 # Big request bodies, deleted after use
├── var/www/                 # All web content
│   ├── html/                # Main site (errors, files, private, uploads)
│   ├── cgi-bin/             # CGI scripts
│   ├── blog/                # Second site
│   └── shop/                # Third site
├── resources/               # Documentation and references
├── Subject/                 # Project subject and requirements
├── testers/                 # 42 test binaries (local only, not tracked)
├── webserv.cpp              # Main entry point
├── Makefile
└── README.md
```

## Contributors

- Mouad Kimdil
- Es-salhi Mohammed Amine
- Hamza El Asli
