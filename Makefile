NAME = webserv
CXX = c++
CXXFLAGS = -Wall -Wextra -Werror -std=c++98 -MMD -MP
INCDIR = includes
OBJDIR = obj

SOURCES = src/Client.cpp src/EventPoller.cpp src/main.cpp src/Server.cpp src/utils.cpp \
			src/http/HttpRequest.cpp src/http/httpResponse.cpp \
			Parse/Config.cpp Parse/Location.cpp Parse/ServerConfig.cpp \
			utils/WebServeUtils.cpp utils/exception.cpp 
OBJECTS = $(SOURCES:%.cpp=$(OBJDIR)/%.o)
DEPS = $(patsubst %.o,%.d, $(OBJECTS))
OBJSUB = $(dir $(SOURCES:%.cpp=$(OBJDIR)/%))

all: $(NAME)

$(NAME): $(OBJECTS)
	$(CXX) $^ -o $@

$(OBJDIR)/%.o: %.cpp | $(OBJDIR)
	$(CXX) $(CXXFLAGS) -I$(INCDIR) -c $< -o $@

$(OBJDIR):
	@mkdir -p $(OBJSUB)

clean:
	rm -rf $(OBJDIR)

fclean: clean
	rm -f $(NAME)

re: fclean all

.PHONY: all clean fclean re

-include $(DEPS)