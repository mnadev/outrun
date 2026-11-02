/**
 * comm_stub.c - Host-test stand-in for comm.c: records outbound commands.
 */

#include "comm_stub.h"

#include "comm.h"

static int s_count;
static int s_last;

void comm_stub_reset(void) {
  s_count = 0;
  s_last = 0;
}

int comm_stub_command_count(void) { return s_count; }

int comm_stub_last_command(void) { return s_last; }

void comm_send_command(int command) {
  s_count++;
  s_last = command;
}

void comm_send_target_pace(int32_t pace) { (void)pace; }
