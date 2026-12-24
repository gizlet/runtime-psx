#ifndef GIZLET_PSX_CONTAINER_H
#define GIZLET_PSX_CONTAINER_H

#include "cli.h"

/* Executes RetroArch + PCSX ReARMed inside private mount + PID namespaces. Returns child exit code. */
int run_retroarch_container(const RunConfig *cfg);

#endif
