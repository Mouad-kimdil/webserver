#include "Upload.hpp"
#include "RequestParser.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <sstream>
#include <fcntl.h>
#include <unistd.h>

Upload::Upload() : _state(SKIPPING), _expectedSize(0) {}

// reads filename="photo.jpg" in the headers of a part; returns "" if the part isn't a file
static std::string	fileName(const std::string &headers) {
	size_t		pos = RequestParser::toLower(headers).find("; filename=");
	std::string	name;

	if (pos == std::string::npos) {
		return ("");
	}
	pos += 11;
	bool	quoted = (headers[pos] == '"');
	pos += quoted;
	while (pos < headers.size() && headers[pos] != '\r' && headers[pos] != (quoted ? '"' : ';')) {
		if (headers.compare(pos, 2, "\\\"") == 0) {
			pos++;	// \" is a quote inside the name
		}
		name += headers[pos++];
	}
	return (name);
}

// the name comes from the client: keep only the last part, so it can't leave the folder
static std::string	cleanName(std::string name) {
	size_t	slash = name.find_last_of("/\\");

	if (slash != std::string::npos) {
		name.erase(0, slash + 1);
	}
	name.erase(0, name.find_first_not_of('.'));
	for (size_t i = 0; i < name.size(); i++) {
		if (std::iscntrl(static_cast<unsigned char>(name[i]))) {
			name[i] = '_';
		}
	}
	// 200 bytes at most, and never cut in the middle of a UTF-8 letter
	while (name.size() > 200 || (!name.empty() && (name[0] & 0xC0) == 0x80)) {
		name.erase(0, 1);
	}
	return (name.empty() ? "file" : name);
}

// creates photo.jpg, or photo_1.jpg, photo_2.jpg... if the name is taken
static std::string	createFile(const std::string &folder, const std::string &name) {
	size_t	dot = name.rfind('.');

	if (dot == std::string::npos) {
		dot = name.size();
	}
	for (int i = 0; ; i++) {
		std::ostringstream	path;
		path << folder << "/" << name.substr(0, dot);
		if (i > 0) {
			path << "_" << i;
		}
		path << name.substr(dot);
		int	fd = open(path.str().c_str(), O_WRONLY | O_CREAT | O_EXCL, 0644);
		if (fd != -1) {
			close(fd);
			return (path.str());
		}
		if (access(path.str().c_str(), F_OK) != 0) {
			return ("");
		}
	}
}

int	Upload::addFile(const std::string &name) {
	_files.push_back(UploadedFile());
	_files.back().name = name;
	_state = CONTENT;
	return (_files.back().content.start(_expectedSize, _folder) ? 0 : 500);
}

int	Upload::start(const std::string &contentType, long long expectedSize, const std::string &folder) {
	clear();
	_expectedSize = expectedSize;
	_folder = folder;
	std::string	type = RequestParser::toLower(contentType);
	if (type.find("multipart/form-data") == std::string::npos) {
		std::ostringstream	name;
		name << "upload_" << time(NULL) << ".dat";
		return (addFile(name.str()));
	}
	size_t	pos = type.find("boundary=");
	if (pos == std::string::npos) {
		return (400);
	}
	std::string	boundary = contentType.substr(pos + 9);
	boundary = (boundary[0] == '"') ? boundary.substr(1, boundary.find('"', 1) - 1) : boundary.substr(0, boundary.find(';'));
	if (boundary.empty()) {
		return (400);
	}
	_delimiter = "\r\n--" + boundary;
	_pending = "\r\n";	// the first delimiter has no line before it
	return (0);
}

int	Upload::append(const char *data, size_t length) {
	if (_delimiter.empty()) {
		return (_files.back().content.append(data, length) ? 0 : 500);
	}
	_pending.append(data, length);
	while (_state != FINISHED) {
		if (_state == PART_HEADERS) {
			if (_pending.compare(0, 2, "--") == 0) {
				_state = FINISHED;
				break ;
			}
			size_t	end = _pending.find("\r\n\r\n");
			if (end == std::string::npos) {
				return (_pending.size() > 8192 ? 400 : 0);
			}
			std::string	name = fileName(_pending.substr(0, end));
			_pending.erase(0, end + 4);
			_state = SKIPPING;
			if (!name.empty() && addFile(cleanName(name)) != 0) {
				return (500);
			}
		}
		else {
			size_t	end = _pending.find(_delimiter);
			size_t	ready = end;
			if (end == std::string::npos) {
				// the end of what we have may be the start of the delimiter: keep it
				ready = _pending.size() - std::min(_pending.size(), _delimiter.size() - 1);
			}
			if (_state == CONTENT && !_files.back().content.append(_pending.data(), ready)) {
				return (500);
			}
			_pending.erase(0, ready);
			if (end == std::string::npos) {
				return (0);
			}
			_pending.erase(0, _delimiter.size());
			if (_state == CONTENT) {
				_files.back().content.closeTmp();
			}
			_state = PART_HEADERS;
		}
	}
	_pending.clear();
	return (0);
}

bool	Upload::isComplete() const {
	return (!_files.empty() && (_delimiter.empty() || _state == FINISHED));
}

bool	Upload::save() {
	for (size_t i = 0; i < _files.size(); i++) {
		std::string	path = createFile(_folder, _files[i].name);
		if (path.empty()) {
			return (false);
		}
		if (!_files[i].content.saveAs(path)) {
			std::remove(path.c_str());
			return (false);
		}
	}
	return (true);
}

void	Upload::clear() {
	for (size_t i = 0; i < _files.size(); i++) {
		_files[i].content.clear();
	}
	_files.clear();
	_pending.clear();
	_delimiter.clear();
	_state = SKIPPING;
}
