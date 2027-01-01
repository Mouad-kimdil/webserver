#include "RequestBody.hpp"
#include <cstdio>
#include <fstream>
#include <fcntl.h>
#include <unistd.h>

RequestBody::RequestBody() : _tmpFolder(TMP_DIR), _fd(-1), _size(0) {}

static bool	writeAll(int fd, const char *data, size_t length) {
	while (length > 0) {
		ssize_t	written = write(fd, data, length);
		if (written <= 0) {
			return (false);
		}
		data += written;
		length -= written;
	}
	return (true);
}

static std::string	randomName() {
	const char		*hex = "0123456789abcdef";
	char			bytes[8] = {0};
	std::ifstream	random("/dev/urandom", std::ios::binary);
	std::string		name;

	random.read(bytes, sizeof(bytes));
	for (size_t i = 0; i < sizeof(bytes); i++) {
		name += hex[(bytes[i] >> 4) & 15];
		name += hex[bytes[i] & 15];
	}
	return (name);
}

bool	RequestBody::start(long long expectedSize, const std::string &tmpFolder) {
	clear();
	_tmpFolder = tmpFolder;
	return (expectedSize <= BODY_IN_MEMORY || openTmp());
}

bool	RequestBody::openTmp() {
	// O_EXCL refuses a name that already exists, so two bodies never share a file
	for (int i = 0; i < 10 && _fd == -1; i++) {
		_tmpFile = _tmpFolder + "/.body_" + randomName();
		_fd = open(_tmpFile.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0644);
	}
	if (_fd == -1) {
		_tmpFile.clear();
		return (false);
	}
	fcntl(_fd, F_SETFD, FD_CLOEXEC);
	bool	written = writeAll(_fd, _memory.data(), _memory.size());
	_memory.clear();
	return (written);
}

bool	RequestBody::append(const char *data, size_t length) {
	_size += length;
	// a chunked body doesn't announce its size: it moves to a temp file when it gets too big
	if (_fd == -1 && _size > BODY_IN_MEMORY && !openTmp()) {
		return (false);
	}
	if (_fd != -1) {
		return (writeAll(_fd, data, length));
	}
	_memory.append(data, length);
	return (true);
}

void	RequestBody::closeTmp() {
	if (_fd != -1) {
		close(_fd);
		_fd = -1;
	}
}

bool	RequestBody::saveAs(const std::string &file) {
	closeTmp();
	if (_tmpFile.empty()) {
		std::ofstream	out(file.c_str(), std::ios::binary);
		out.write(_memory.data(), _memory.size());
		out.close();
		return (!out.fail());
	}
	if (std::rename(_tmpFile.c_str(), file.c_str()) != 0) {
		return (false);
	}
	_tmpFile.clear();
	return (true);
}

void	RequestBody::clear() {
	closeTmp();
	if (!_tmpFile.empty()) {
		std::remove(_tmpFile.c_str());
		_tmpFile.clear();
	}
	_memory.clear();
	_size = 0;
}

long long	RequestBody::size() const {
	return (_size);
}

const std::string	&RequestBody::memory() const {
	return (_memory);
}

const std::string	&RequestBody::tmpFile() const {
	return (_tmpFile);
}
