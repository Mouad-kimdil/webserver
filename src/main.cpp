#include "../includes/Server.hpp"

int main( void ) {
	try {
		Server server("config.conf");
		server.init();
		server.run();
	} catch (const std::exception& e) {
		std::cerr << "Error: " << e.what() << std::endl;
		return 1;
	}
	return 0;
}
