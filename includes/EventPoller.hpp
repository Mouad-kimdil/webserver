#pragma once

#ifdef __linux__
	#include <sys/epoll.h>
#elif __APPLE__
	#include <sys/event.h>
#endif

#ifndef EVENTPOLLER_MAX_EVENTS
# define EVENRPOLLER_MAX_EVENTS 256
#endif

#include <vector>
#include <unistd.h>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <map>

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
		void	reinit();  // NEW METHOD
		bool	isValid() const;  // NEW METHOD
};