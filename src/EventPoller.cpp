#include "../includes/EventPoller.hpp"

#ifdef __linux__

EventPoller::EventPoller() {
	epollFd = epoll_create1(0);
	if (epollFd < 0) {
		std::cerr << "epoll_create1 failed: " << strerror(errno) << std::endl;
	}
}

EventPoller::~EventPoller() {
	if (epollFd >= 0) {
		close(epollFd);
	}
}

void EventPoller::reinit() {
	// Close old epoll fd if valid
	if (epollFd >= 0) {
		close(epollFd);
	}
	
	// Create new epoll fd
	epollFd = epoll_create1(0);
	if (epollFd < 0) {
		std::cerr << "reinit: epoll_create1 failed: " << strerror(errno) << std::endl;
		throw std::runtime_error("Failed to create epoll fd");
	}
	
	std::cout << "EventPoller reinitialized with epoll fd=" << epollFd << std::endl;
}

bool EventPoller::isValid() const {
	return epollFd >= 0;
}

bool	EventPoller::addFd(int fd, bool readEvent, bool writeEvent) {
	struct epoll_event	ev;

	memset(&ev, 0, sizeof(ev));
	ev.data.fd = fd;
	if (readEvent) {
		ev.events |= EPOLLIN;
	}
	if (writeEvent) {
		ev.events |= EPOLLOUT;
	}
	
	int result = epoll_ctl(epollFd, EPOLL_CTL_ADD, fd, &ev);
	if (result != 0) {
		std::cerr << "epoll_ctl ADD failed for fd=" << fd << ": " << strerror(errno) << std::endl;
	}
	return (result == 0);
}

bool	EventPoller::modifyFd(int fd, bool readEvent, bool writeEvent) {
	struct epoll_event	ev;

	memset(&ev, 0, sizeof(ev));
	ev.data.fd = fd;
	if (readEvent) {
		ev.events |= EPOLLIN;
	}
	if (writeEvent) {
		ev.events |= EPOLLOUT;
	}
	return (epoll_ctl(epollFd, EPOLL_CTL_MOD, fd, &ev) == 0);
}

bool	EventPoller::removeFd(int fd) {
	return (epoll_ctl(epollFd, EPOLL_CTL_DEL, fd, NULL) == 0);
}

int	 EventPoller::waitEvent(std::vector<Event> &events, int timeOutMs) {
	struct epoll_event	evlist[64];
	int					n = epoll_wait(epollFd, evlist, 64, timeOutMs);

	if (n < 0)
		return (-1);
	events.clear();
	for (int i = 0; i < n; i++) {
		Event	e;

		e.fd = evlist[i].data.fd;
		e.readable = evlist[i].events & EPOLLIN;
		e.writable = evlist[i].events & EPOLLOUT;
		events.push_back(e);
	}
	return (n);
}

#elif __APPLE__

EventPoller::EventPoller() {
	kqueueFd = kqueue();
	if (kqueueFd < 0) {
		std::cerr << "kqueue failed: " << strerror(errno) << std::endl;
	}
}

EventPoller::~EventPoller() {
	if (kqueueFd >= 0) {
		close(kqueueFd);
	}
}

void EventPoller::reinit() {
	if (kqueueFd >= 0) {
		close(kqueueFd);
	}

	kqueueFd = kqueue();
	if (kqueueFd < 0) {
		throw std::runtime_error("Failed to create kqueue fd");
	}
}

bool EventPoller::isValid() const {
	return (kqueueFd >= 0);
}

bool	EventPoller::addFd(int fd, bool readEvent, bool writeEvent) {
	struct kevent	changes[2];
	int				n = 0;

	if (readEvent) {
		EV_SET(&changes[n++], fd, EVFILT_READ, EV_ADD, 0, 0, NULL);
	}
	if (writeEvent) {
		EV_SET(&changes[n++], fd, EVFILT_WRITE, EV_ADD, 0, 0, NULL);
	}
	
	int result = kevent(kqueueFd, changes, n, NULL, 0, NULL);
	if (result < 0) {
		std::cerr << "kevent ADD failed for fd=" << fd << ": " << strerror(errno) << std::endl;
	}
	return (result >= 0);
}

bool	EventPoller::modifyFd(int fd, bool readEvent, bool writeEvent) {
	struct kevent	changes[2];
	int				n = 0;

	EV_SET(&changes[n++], fd, EVFILT_READ, readEvent ? EV_ADD : EV_DELETE, 0, 0, NULL);
	EV_SET(&changes[n++], fd, EVFILT_WRITE, writeEvent ? EV_ADD : EV_DELETE, 0, 0, NULL);
	return (kevent(kqueueFd, changes, n, NULL, 0, NULL) >= 0);
}

bool	EventPoller::removeFd(int fd) {
	struct kevent	changes[2];

	EV_SET(&changes[0], fd, EVFILT_READ, EV_DELETE, 0, 0, NULL);
	EV_SET(&changes[1], fd, EVFILT_WRITE, EV_DELETE, 0, 0, NULL);
	return (kevent(kqueueFd, changes, 2, NULL, 0, NULL) >= 0);
}

int		EventPoller::waitEvent(std::vector<Event> &events, int timeOutMs) {
	struct kevent	evlist[64];
	struct timespec	ts;
	int				n;

	ts.tv_sec = timeOutMs / 1000;
	ts.tv_nsec = (timeOutMs % 1000) * 1000000;
	n = kevent(kqueueFd, NULL, 0, evlist, 64, &ts);
	if (n < 0)
		return (-1);
	events.clear();
	for (int i = 0; i < n; ++i) {
		Event	e;

		e.fd = evlist[i].ident;
		e.readable = evlist[i].filter == EVFILT_READ;
		e.writable = evlist[i].filter == EVFILT_WRITE;
		events.push_back(e);
	}
	return (n);
}

#endif