#include "Server.hpp"

// "." must be the project folder, wherever webserv is started from
static bool	enterProjectDir(const std::string &program) {
	size_t	slash = program.rfind('/');

	return (slash != std::string::npos && chdir(program.substr(0, slash + 1).c_str()) == 0);
}

int main( int ac, char **av ) {
	std::string ConfigPath;

	if (!enterProjectDir(av[0])) {
		std::cerr << "Error: start the server with its path, like ./webserv" << std::endl;
		return 1;
	}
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
