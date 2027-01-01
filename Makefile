NAME = webserv
CXX = c++
CXXFLAGS = -Wall -Wextra -Werror -std=c++98 -MMD -MP
INCDIR = -Iincludes \
		-Iincludes/Parse \
		-Iincludes/Server \
		-Iincludes/Utils \
		-Iincludes/Request \
		-Iincludes/Response \
		-Iincludes/CGI \

OBJDIR = obj

SOURCES = webserv.cpp Server/Server.cpp Server/EventPoller.cpp Parse/ConfigParse.cpp Utils/WebServeUtils.cpp \
		Parse/Location.cpp Parse/ServerConfig.cpp Utils/exceptions.cpp Utils/Logger.cpp Request/HttpRequest.cpp \
		Server/utils.cpp Request/RequestParser.cpp Request/RequestBody.cpp Request/Upload.cpp Response/ResponseBuilder.cpp CGI/CgiHandler.cpp Server/Cgi.cpp

OBJECTS = $(SOURCES:%.cpp=$(OBJDIR)/%.o)
DEPS = $(patsubst %.o,%.d, $(OBJECTS))
OBJSUB = $(dir $(SOURCES:%.cpp=$(OBJDIR)/%))

all: $(NAME)

$(NAME): $(OBJECTS)
	$(CXX) $^ -o $@

$(OBJDIR)/%.o: %.cpp | $(OBJDIR)
	$(CXX) $(CXXFLAGS) $(INCDIR) -c $< -o $@

$(OBJDIR):
	@mkdir -p $(OBJSUB)

clean:
	rm -rf $(OBJDIR)

fclean: clean
	rm -f $(NAME)

re: fclean all

.PHONY: all clean fclean re

-include $(DEPS)