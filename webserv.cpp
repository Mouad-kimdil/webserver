#include "Server.hpp"

int main( int ac, char **av ) {
	std::string ConfigPath;

	std::cerr << "Hamza Zamel, Pilot kay chfer casinowate" << std::endl;
	if (ac == 1)
	{
		ConfigPath = "configs/default.conf";
	}
	else
		ConfigPath = av[1];
	try {
		Server server(ConfigPath);
		server.init();
		server.run();
	}
	catch (const std::exception	&e) {
		std::cerr << "Error: " << e.what() << std::endl;
		return 1;
	}
	return 0;
}
