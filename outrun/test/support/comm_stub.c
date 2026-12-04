/**
 * comm_stub.c - Host-test stand-in for comm.c: records outbound commands.
 */

#include "comm_stub.h"

#include <stdbool.h>
#include <string.h>

#include "comm.h"
#include "run_summary.h"

static int s_count;
static int s_last;
static int32_t s_target_pace;
static uint8_t s_summary[RUN_SUMMARY_LEN];
static bool s_has_summary;

void comm_stub_reset(void) {
  s_count = 0;
  s_last = 0;
  s_target_pace = -1;
  s_has_summary = false;
}

int comm_stub_command_count(void) { return s_count; }

int comm_stub_last_command(void) { return s_last; }

int32_t comm_stub_last_target_pace(void) { return s_target_pace; }

const uint8_t *comm_stub_run_summary(void) {
  return s_has_summary ? s_summary : NULL;
}

void comm_send_command(int command) {
  s_count++;
  s_last = command;
}

void comm_send_target_pace(int32_t pace) { s_target_pace = pace; }

void comm_send_stop(const uint8_t *summary) {
  if (summary) {
    memcpy(s_summary, summary, RUN_SUMMARY_LEN);
    s_has_summary = true;
  }
  comm_send_command(CMD_STOP);
}
