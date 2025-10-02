#include "RoundRobin.hpp"
#include <cstdlib>  // for rand()
#include <ctime>    // for time()

int main() {
    // Initialize random seed
    srand(time(NULL));

    // Create RoundRobin with maxFails=3, failTimeout=5 seconds
    RoundRobin rr(3, 5);

    // Add some backends with different weights
    rr.add("Server1", 5);
    rr.add("Server2", 1);
    rr.add("Server3", 1);

    // Print initial state
    rr.debugPrintState();

    std::cout << "\n--- Simulate 15 requests ---\n" << std::endl;

    for (int i = 0; i < 15; i++) {
        std::string chosen = rr.pick();
        std::cout << "Request " << i+1 << " -> " << chosen << std::endl;

        // Simulate random failures (20% chance)
        if (rand() % 5 == 0) {
            std::cout << "  " << chosen << " FAILED" << std::endl;
            rr.recordFailure(chosen);
        } else {
            rr.recordSuccess(chosen);
        }

        rr.debugPrintState();
    }

    std::cout << "\n--- Remove Server2 and continue ---\n" << std::endl;
    rr.remove("Server2");
    rr.debugPrintState();

    for (int i = 0; i < 5; i++) {
        std::string chosen = rr.pick();
        std::cout << "Request " << i+1 << " -> " << chosen << std::endl;
        rr.recordSuccess(chosen);
    }

    std::cout << "\nFinal backend state:\n";
    rr.debugPrintState();

    return 0;
}
