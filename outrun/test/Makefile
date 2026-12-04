# Makefile for off-target unit tests
# Compiles and runs tests on the host machine using Unity framework

CC = cc
CFLAGS = -Wall -Wextra -g -I./support -I./unity -I../src/c

# Source files
UNITY_SRC = unity/unity.c
PACE_ENGINE_SRC = ../src/c/pace_engine.c
RUN_STATE_SRC = ../src/c/run_state.c
FEATURES_SRC = ../src/c/features.c
ALERT_ENGINE_SRC = ../src/c/alert_engine.c
HR_FILTER_SRC = ../src/c/hr_filter.c
PLAN_SRC = ../src/c/plan.c
HAPTIC_PATTERNS_SRC = ../src/c/haptic_patterns.c
WATCH_SRC = ../src/c/watch.c
FEEDBACK_SRC = ../src/c/feedback.c
HR_STATS_SRC = ../src/c/hr_stats.c
SETTINGS_SRC = ../src/c/settings.c
AUTO_PAUSE_SRC = ../src/c/auto_pause.c
RUN_SESSION_SRC = ../src/c/run_session.c ../src/c/run_summary.c ../src/c/steps.c
RUN_SUMMARY_SRC = ../src/c/run_summary.c
READINESS_SRC = ../src/c/readiness.c
STEPS_SRC = ../src/c/steps.c
MOCK_WATCH_SRC = support/mock_watch.c
PERSIST_STUB_SRC = support/persist_stub.c
COMM_STUB_SRC = support/comm_stub.c
# The real comm.c, on a fake of the SDK's AppMessage (support/pebble_fake.c).
COMM_SRC = ../src/c/comm.c support/pebble_fake.c support/run_window_stub.c

# Test executables
TEST_PACE_ENGINE = test_pace_engine_runner
TEST_RUN_STATE = test_run_state_runner
TEST_FEATURES = test_features_runner
TEST_ALERT_ENGINE = test_alert_engine_runner
TEST_HR_FILTER = test_hr_filter_runner
TEST_PLAN = test_plan_runner
TEST_HAPTIC_PATTERNS = test_haptic_patterns_runner
TEST_FEEDBACK = test_feedback_runner
TEST_HR_STATS = test_hr_stats_runner
TEST_SETTINGS = test_settings_runner
TEST_AUTO_PAUSE = test_auto_pause_runner
TEST_RUN_SESSION = test_run_session_runner
TEST_SCENARIOS = test_scenarios_runner
TEST_RUN_SUMMARY = test_run_summary_runner
TEST_COMM = test_comm_runner
TEST_READINESS = test_readiness_runner
TEST_STEPS = test_steps_runner

.PHONY: all test clean

all: test

test: $(TEST_PACE_ENGINE) $(TEST_RUN_STATE) $(TEST_FEATURES) $(TEST_ALERT_ENGINE) $(TEST_HR_FILTER) $(TEST_PLAN) $(TEST_HAPTIC_PATTERNS) $(TEST_FEEDBACK) $(TEST_HR_STATS) $(TEST_SETTINGS) $(TEST_AUTO_PAUSE) $(TEST_RUN_SESSION) $(TEST_SCENARIOS) $(TEST_RUN_SUMMARY) $(TEST_COMM) $(TEST_READINESS) $(TEST_STEPS)
	@echo "========================================="
	@echo "Running Pace Engine Tests..."
	@echo "========================================="
	@./$(TEST_PACE_ENGINE)
	@echo ""
	@echo "========================================="
	@echo "Running Run State Tests..."
	@echo "========================================="
	@./$(TEST_RUN_STATE)
	@echo ""
	@echo "========================================="
	@echo "Running Features Tests..."
	@echo "========================================="
	@./$(TEST_FEATURES)
	@echo ""
	@echo "========================================="
	@echo "Running Alert Engine Tests..."
	@echo "========================================="
	@./$(TEST_ALERT_ENGINE)
	@echo ""
	@echo "========================================="
	@echo "Running HR Filter Tests..."
	@echo "========================================="
	@./$(TEST_HR_FILTER)
	@echo ""
	@echo "========================================="
	@echo "Running Plan Engine Tests..."
	@echo "========================================="
	@./$(TEST_PLAN)
	@echo ""
	@echo "========================================="
	@echo "Running Haptic Pattern Tests..."
	@echo "========================================="
	@./$(TEST_HAPTIC_PATTERNS)
	@echo ""
	@echo "========================================="
	@echo "Running Feedback Routing Tests..."
	@echo "========================================="
	@./$(TEST_FEEDBACK)
	@echo ""
	@echo "========================================="
	@echo "Running HR Stats Tests..."
	@echo "========================================="
	@./$(TEST_HR_STATS)
	@echo ""
	@echo "========================================="
	@echo "Running Settings Tests..."
	@echo "========================================="
	@./$(TEST_SETTINGS)
	@echo ""
	@echo "========================================="
	@echo "Running Auto-Pause Tests..."
	@echo "========================================="
	@./$(TEST_AUTO_PAUSE)
	@echo ""
	@echo "========================================="
	@echo "Running Run Session Tests..."
	@echo "========================================="
	@./$(TEST_RUN_SESSION)
	@echo ""
	@echo "========================================="
	@echo "Running Scenario Tests..."
	@echo "========================================="
	@./$(TEST_SCENARIOS)
	@echo ""
	@echo "========================================="
	@echo "Running Run Summary Tests..."
	@echo "========================================="
	@./$(TEST_RUN_SUMMARY)
	@echo ""
	@echo "========================================="
	@echo "Running Comm Tests..."
	@echo "========================================="
	@./$(TEST_COMM)
	@echo ""
	@echo "========================================="
	@echo "Running Readiness Tests..."
	@echo "========================================="
	@./$(TEST_READINESS)
	@echo ""
	@echo "========================================="
	@echo "Running Steps Tests..."
	@echo "========================================="
	@./$(TEST_STEPS)
	@echo ""
	@echo "========================================="
	@echo "All tests complete!"
	@echo "========================================="

$(TEST_PACE_ENGINE): test_pace_engine.c $(PACE_ENGINE_SRC) $(UNITY_SRC)
	$(CC) $(CFLAGS) -o $@ $^

$(TEST_RUN_STATE): test_run_state.c $(RUN_STATE_SRC) $(WATCH_SRC) $(MOCK_WATCH_SRC) $(UNITY_SRC)
	$(CC) $(CFLAGS) -o $@ $^

$(TEST_FEATURES): test_features.c $(FEATURES_SRC) $(UNITY_SRC)
	$(CC) $(CFLAGS) -o $@ $^

$(TEST_ALERT_ENGINE): test_alert_engine.c $(ALERT_ENGINE_SRC) $(UNITY_SRC)
	$(CC) $(CFLAGS) -o $@ $^

$(TEST_HR_FILTER): test_hr_filter.c $(HR_FILTER_SRC) $(UNITY_SRC)
	$(CC) $(CFLAGS) -o $@ $^

$(TEST_PLAN): test_plan.c $(PLAN_SRC) $(UNITY_SRC)
	$(CC) $(CFLAGS) -o $@ $^

$(TEST_HAPTIC_PATTERNS): test_haptic_patterns.c $(HAPTIC_PATTERNS_SRC) $(UNITY_SRC)
	$(CC) $(CFLAGS) -o $@ $^

$(TEST_FEEDBACK): test_feedback.c $(FEEDBACK_SRC) $(WATCH_SRC) $(HAPTIC_PATTERNS_SRC) $(MOCK_WATCH_SRC) $(UNITY_SRC)
	$(CC) $(CFLAGS) -o $@ $^

$(TEST_HR_STATS): test_hr_stats.c $(HR_STATS_SRC) $(UNITY_SRC)
	$(CC) $(CFLAGS) -o $@ $^

$(TEST_SETTINGS): test_settings.c $(SETTINGS_SRC) $(PERSIST_STUB_SRC) $(UNITY_SRC)
	$(CC) $(CFLAGS) -o $@ $^

$(TEST_AUTO_PAUSE): test_auto_pause.c $(AUTO_PAUSE_SRC) $(UNITY_SRC)
	$(CC) $(CFLAGS) -o $@ $^

$(TEST_RUN_SESSION): test_run_session.c $(RUN_SESSION_SRC) $(AUTO_PAUSE_SRC) $(PACE_ENGINE_SRC) $(RUN_STATE_SRC) $(ALERT_ENGINE_SRC) $(PLAN_SRC) $(HR_STATS_SRC) $(SETTINGS_SRC) $(FEEDBACK_SRC) $(HAPTIC_PATTERNS_SRC) $(WATCH_SRC) $(MOCK_WATCH_SRC) $(PERSIST_STUB_SRC) $(COMM_STUB_SRC) $(UNITY_SRC)
	$(CC) $(CFLAGS) -o $@ $^

$(TEST_SCENARIOS): test_scenarios.c $(RUN_SESSION_SRC) $(AUTO_PAUSE_SRC) $(PACE_ENGINE_SRC) $(RUN_STATE_SRC) $(ALERT_ENGINE_SRC) $(PLAN_SRC) $(HR_STATS_SRC) $(SETTINGS_SRC) $(FEEDBACK_SRC) $(HAPTIC_PATTERNS_SRC) $(WATCH_SRC) $(MOCK_WATCH_SRC) $(PERSIST_STUB_SRC) $(COMM_STUB_SRC) $(UNITY_SRC)
	$(CC) $(CFLAGS) -o $@ $^ -lm

$(TEST_RUN_SUMMARY): test_run_summary.c $(RUN_SUMMARY_SRC) $(UNITY_SRC)
	$(CC) $(CFLAGS) -o $@ $^

$(TEST_COMM): test_comm.c $(COMM_SRC) $(FEATURES_SRC) $(RUN_SESSION_SRC) $(AUTO_PAUSE_SRC) $(PACE_ENGINE_SRC) $(RUN_STATE_SRC) $(ALERT_ENGINE_SRC) $(PLAN_SRC) $(HR_STATS_SRC) $(SETTINGS_SRC) $(FEEDBACK_SRC) $(HAPTIC_PATTERNS_SRC) $(WATCH_SRC) $(MOCK_WATCH_SRC) $(PERSIST_STUB_SRC) $(UNITY_SRC)
	$(CC) $(CFLAGS) -Wno-unused-parameter -o $@ $^ # SDK callback signatures

$(TEST_READINESS): test_readiness.c $(READINESS_SRC) $(PERSIST_STUB_SRC) $(UNITY_SRC)
	$(CC) $(CFLAGS) -o $@ $^

$(TEST_STEPS): test_steps.c $(STEPS_SRC) $(UNITY_SRC)
	$(CC) $(CFLAGS) -o $@ $^

clean:
	rm -f $(TEST_PACE_ENGINE) $(TEST_RUN_STATE) $(TEST_FEATURES) $(TEST_ALERT_ENGINE) $(TEST_HR_FILTER) $(TEST_PLAN) $(TEST_HAPTIC_PATTERNS) $(TEST_FEEDBACK) $(TEST_HR_STATS) $(TEST_SETTINGS) $(TEST_AUTO_PAUSE) $(TEST_RUN_SESSION) $(TEST_SCENARIOS) $(TEST_RUN_SUMMARY) $(TEST_COMM) $(TEST_READINESS) $(TEST_STEPS)
	rm -rf *.dSYM
