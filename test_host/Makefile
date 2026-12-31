# Host unit-test build for processor and runtime-safety logic.
#
# Plain native gcc build (NOT the ESP-IDF linux target). Production processor,
# runtime task, and composition sources compile against minimal deterministic
# FreeRTOS/ESP_LOG fakes, keeping startup wiring testable without hardware.
#
# Targets:
#   make test       build and run the unit tests
#   make coverage   build with gcov, run, and print a coverage summary
#   make valgrind   run the tests under valgrind (fails on leaks/errors)
#   make asan       build+run with Address/UB sanitizers (fails on any finding)
#   make clean      remove build artifacts
#
# Unity is sourced from ESP-IDF so we don't vendor a copy. Override UNITY_DIR
# if your Unity lives elsewhere.

CC      ?= gcc
IDF_PATH ?= $(HOME)/esp/esp-idf
UNITY_DIR ?= $(IDF_PATH)/components/unity/unity/src
PROC_DIR     := ../components/processor
REPORTER_DIR := ../components/reporter
SAMPLER_DIR  := ../components/sampler
APP_CORE_DIR := ../components/app_core
CONTRACTS_DIR := ../components/contracts
FAKES_DIR    := fakes

CFLAGS  := -std=c11 -Wall -Wextra -Werror -O0 -g \
           -I$(FAKES_DIR) -I$(UNITY_DIR) -I$(PROC_DIR)/include \
           -I$(REPORTER_DIR)/include -I$(SAMPLER_DIR)/include \
           -I$(APP_CORE_DIR)/include -I$(CONTRACTS_DIR)/include
LDFLAGS := -lm -Wl,--wrap=processor_filter_init -Wl,--wrap=processor_filter_push

SRCS := test_processor.c test_runtime_safety.c $(UNITY_DIR)/unity.c \
        $(PROC_DIR)/processor.c $(REPORTER_DIR)/reporter.c \
        $(SAMPLER_DIR)/sampler.c $(APP_CORE_DIR)/app_core.c \
        $(FAKES_DIR)/fake_freertos.c $(FAKES_DIR)/fake_processor.c
BIN  := test_host

.PHONY: test coverage valgrind asan clean

test: clean $(BIN)
	./$(BIN)

$(BIN): $(SRCS)
	$(CC) $(CFLAGS) $(SRCS) -o $(BIN) $(LDFLAGS)

COVERAGE_FILTERS := --filter '$(PROC_DIR)/' --filter '$(REPORTER_DIR)/' \
                    --filter '$(SAMPLER_DIR)/' --filter '$(APP_CORE_DIR)/'
COVERAGE_LIMITS := --fail-under-line 90 --fail-under-function 100 \
                   --fail-under-branch 80

coverage: CFLAGS += --coverage
coverage: LDFLAGS += --coverage
coverage: clean $(BIN)
	./$(BIN)
	@echo "---- coverage ----"
	gcovr --root .. $(COVERAGE_FILTERS) $(COVERAGE_LIMITS) \
	      --print-summary --txt --xml coverage.xml
	test -s coverage.xml

valgrind: clean $(BIN)
	valgrind --leak-check=full --error-exitcode=1 ./$(BIN)

# Address + Undefined Behavior sanitizers. Instrumented at compile time, so we
# build a dedicated binary. halt_on_error=1 makes any finding fail the run.
asan: CFLAGS += -fsanitize=address,undefined -fno-omit-frame-pointer
asan: LDFLAGS += -fsanitize=address,undefined
asan: clean $(BIN)
	ASAN_OPTIONS=halt_on_error=1:abort_on_error=1 \
	UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
	./$(BIN)

clean:
	rm -f $(BIN) *.gcno *.gcda *.gcov coverage.xml
