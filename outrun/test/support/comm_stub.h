/**
 * comm_stub.h - Host-test stand-in for comm.c: records outbound commands.
 */

#ifndef COMM_STUB_H
#define COMM_STUB_H

#include <stdint.h>

void comm_stub_reset(void);
/** Number of commands sent since the last reset. */
int comm_stub_command_count(void);
/** The most recent command sent (0 if none). */
int comm_stub_last_command(void);

#endif // COMM_STUB_H
