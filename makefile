CXX      ?= clang++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -O2 -pthread
BIN      := bin

LB_SRC := \
  src/main.cc \
  src/net/Socket.cc \
  src/http/HttpParser.cc \
  src/scheduler/Scheduler.cc \
  src/health/HealthChecker.cc \
  src/metrics/Metrics.cc \
  src/config/Config.cc \
  src/core/Connection.cc \
  src/core/Server.cc

.PHONY: all lb tools clean
all: lb tools

lb: $(BIN)/lb
$(BIN)/lb: $(LB_SRC)
	@mkdir -p $(BIN)
	$(CXX) $(CXXFLAGS) $^ -o $@

tools: $(BIN)/backend_server
$(BIN)/backend_server: tools/backend_server.cc src/net/Socket.cc
	@mkdir -p $(BIN)
	$(CXX) $(CXXFLAGS) $^ -o $@

clean:
	rm -rf $(BIN)
