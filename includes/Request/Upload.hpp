#pragma once

#include <string>
#include <vector>
#include "RequestBody.hpp"

struct UploadedFile {
	std::string	name;
	RequestBody	content;
};

// start() and append() return 0, or the HTTP error code to send
class Upload {
	public:
		Upload();

		int			start(const std::string &contentType, long long expectedSize, const std::string &folder);
		int			append(const char *data, size_t length);
		bool		isComplete() const;
		bool		save();
		void		clear();
	private:
		enum State { SKIPPING, PART_HEADERS, CONTENT, FINISHED };

		State						_state;
		std::string					_delimiter;	// "\r\n--boundary", empty if the body is the file itself
		std::string					_pending;
		std::string					_folder;
		long long					_expectedSize;
		std::vector<UploadedFile>	_files;

		int			addFile(const std::string &name);
};
