/**
 * comm.h - Phone-Watch communication via AppMessage
 */

#pragma once

#include "pace_engine.h"
#include "run_state.h"

typedef void (*CommPlanReceivedCallback)(void);

void comm_init(void);
void comm_deinit(void);
void comm_send_command(int command);
void comm_send_target_pace(int32_t pace);
void comm_set_plan_received_callback(CommPlanReceivedCallback callback);

/**
 * Send CMD_STOP with the finished run's record (RUN_SUMMARY_LEN bytes,
 * run_summary.h; NULL for none, and always none on aplite). The record
 * belongs to this STOP only: if the phone is out of reach and a later run
 * stops before this STOP is delivered, this one goes without a record (the
 * phone then uses its own numbers) instead of carrying the later run's.
 */
void comm_send_stop(const uint8_t *summary);

#define CMD_START 1
#define CMD_STOP 2
#define CMD_PAUSE 3
#define CMD_RESUME 4
#define CMD_REQUEST_PLANS 5
