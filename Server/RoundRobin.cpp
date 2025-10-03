#include "RoundRobin.hpp"

std::string RoundRobin::pick() {
	Backend *chosen = NULL;						// Pointer to the backend that will be selected
	long long maxWeight = LLONG_MIN;			// Keep track of the highest current weight
	time_t currentTime = time(NULL);			// Current system time for fail timeout checks

	if (_servers.empty()) {						// If there are no servers available
		return ("");							// Return empty string (no backend to pick)
	}
	for (size_t i = 0; i < _servers.size(); i++) {
		if (_servers[i].down == true) {			// If the backend is marked as down, skip it
			continue ;
		}
		// Skip server if it has failed too many times AND still in "cooldown"
		if (_servers[i].failedCount >= _maxFails && 
			(currentTime - _servers[i].lastFailedTime) < _failTimeoutSeconds) {
			continue ;
		}
		// Add backend’s weight to its currentWeight (Smooth Weighted RR logic)
		_servers[i].currentWeight += _servers[i].weight;
		// If this backend’s currentWeight is the largest so far, choose it
		if (_servers[i].currentWeight > maxWeight) {
			maxWeight = _servers[i].currentWeight;
			chosen = &_servers[i];			// Remember pointer to chosen backend
		}
	}
	if (chosen == NULL) {						// If no backend was suitable
		return ("");							// Return empty string
	}
	// Adjust the chosen backend’s current weight (core of SWRR algorithm)
	chosen->currentWeight -= _totalWeight;
	return (chosen->id);						// Return the chosen backend’s ID
}


void RoundRobin::add(const std::string &id, size_t weight) {
	std::map<std::string, int>::iterator it = _index.find(id);	// Check if backend already exists

	if (it != _index.end()) {					// Case 1: Backend exists → update weight
		int idx = it->second;					// Get backend index
		_totalWeight -= _servers[idx].weight;	// Remove old weight from total
		_servers[idx].weight = weight;			// Update backend weight
		_totalWeight += weight;					// Add new weight
		return ;								// MUST RETURN here (otherwise you add duplicate)
	}

	// Case 2: Backend is new → create and add to list
	Backend b(id, weight);					// Create a new backend
	_servers.push_back(b);					// Add it to the vector
	_index[id] = _servers.size() - 1;		// Store its index in map for O(1) lookup
	_totalWeight += weight;					// Update total weight
}

void	RoundRobin::remove(const std::string &id) {
	std::map<std::string, int>::iterator it = _index.find(id);
	if (it == _index.end()) {
		return ;
	}
	int	idx = it->second;
	_totalWeight -= _servers[idx].weight;
	int	lastIdx = _servers.size() - 1;
	if (idx != lastIdx) {
		std::swap(_servers[idx], _servers[lastIdx]);
		_index[_servers[idx].id] = idx;
	}
	_servers.pop_back();
	_index.erase(it);
}

void	RoundRobin::recordFailure(const std::string &id) {
	std::map<std::string, int>::iterator it = _index.find(id);
	if (it == _index.end()) {
		return ;
	}
	int	idx = it->second;
	Backend	&b = _servers[idx];
	b.failedCount++;
	b.lastFailedTime = time(NULL);
	if (b.failedCount >= _maxFails) {
		b.down = true;
	}
}

void	RoundRobin::recordSuccess(const std::string &id) {
	std::map<std::string, int>::iterator it = _index.find(id);
	if (it == _index.end()) {
		return ;
	}
	int	idx = it->second;
	Backend	&b = _servers[idx];
	b.failedCount = 0;
	b.down = false;
}

void	RoundRobin::markDown(const std::string &id) {
	std::map<std::string, int>::iterator it = _index.find(id);
	if (it == _index.end()) {
		return ;
	}
	int idx = it->second;
	Backend	&b = _servers[idx];
	b.down = true;
}

void	RoundRobin::markUp(const std::string &id) {
	std::map<std::string, int>::iterator it = _index.find(id);
	if (it == _index.end()) {
		return ;
	}
	int	idx = it->second;
	Backend	&b = _servers[idx];
	b.down = false;
	b.failedCount = 0;
}

void	RoundRobin::debugPrintState() const {
	std::cout << "===== RoundRobin Backend State =====" << std::endl;
	for (size_t i = 0; i < _servers.size(); i++) {
		const Backend &b = _servers[i];
		std::cout << "Backend: " << b.id 
				  << " | weight: " << b.weight
				  << " | currentWeight: " << b.currentWeight
				  << " | down: " << (b.down ? "true" : "false")
				  << " | activeConn: " << b.activeConn
				  << " | failedCount: " << b.failedCount
				  << " | lastFailedTime: " << b.lastFailedTime
				  << std::endl;
	}
	std::cout << "===================================" << std::endl;
}
