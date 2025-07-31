#pragma once

#ifdef __linux__
	#include <sys/epoll.h>
#elif __APPLE__
	#include <sys/event.h>
#endif

#include <vector>
#include <unistd.h>
#include <cstring>
#include <iostream>

typedef struct {
	int			fd;
	bool		readable;
	bool		writable;
}	Event;

class EventPoller {
	private:
		#ifdef __linux__
			int epollFd;
		#elif __APPLE__
			int kqueueFd;
		#endif
	public:
		EventPoller();
		~EventPoller();

		bool	addFd(int fd, bool readEvent, bool writeEvent);
		bool	modifyFd(int fd, bool readEvent, bool writeEvent);
		bool	removeFd(int fd);
		int		waitEvent(std::vector<Event> &events, int timeOutMs);
};
