#pragma once

#include <string>

#define BODY_IN_MEMORY 1048576	// 1 MB: a bigger body goes to a temp file
#define TMP_DIR "./var/tmp"

class RequestBody {
	public:
		RequestBody();

		bool				start(long long expectedSize, const std::string &tmpFolder);
		bool				append(const char *data, size_t length);
		void				closeTmp();
		bool				saveAs(const std::string &file);
		void				clear();

		long long			size() const;
		const std::string	&memory() const;
		const std::string	&tmpFile() const;	// empty if the body is in memory
	private:
		std::string			_memory;
		std::string			_tmpFolder;
		std::string			_tmpFile;
		int					_fd;
		long long			_size;

		bool				openTmp();
};
