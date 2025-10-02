#pragma once

#include <iostream>
#include <string>
#include <ctime>
#include <vector>
#include <climits>
#include <map>

// backend struct
struct Backend {
	std::string	id;
	size_t		weight;
	long long	currentWeight;
	bool		down;
	int			activeConn;
	int			failedCount;
	time_t		lastFailedTime;

	Backend(const std::string &i, size_t w) : id(i), weight(w), currentWeight(0),
						down(false), activeConn(0), failedCount(0),
						lastFailedTime(0) {}
};

class RoundRobin {
	private:
		std::vector<Backend>		_servers;
		std::map<std::string, int>	_index;
		long long					_totalWeight;
		int							_maxFails;
		int							_failTimeoutSeconds;
	public:
		RoundRobin(int maxFails, int failTimeout) : _servers(), _index(), _totalWeight(0),
       								_maxFails(maxFails), _failTimeoutSeconds(failTimeout) {}
		// Manage Backend
		void	add(const std::string &id, size_t weight);
		void	remove(const std::string &id);

		// Load balancing
		std::string	pick();

		// Health management
		void	recordFailure(const std::string &id);
		void	recordSuccess(const std::string &id);
		void	markDown(const std::string &id);
		void	markUp(const std::string &id);

		// Debugging
		void	debugPrintState() const;
};

