#ifndef CPU_STATS_H
#define CPU_STATS_H

#include <stdint.h>

void cpuStatsBegin();
void cpuStatsLoop();
int cpuStatsGetLoad(uint8_t core);
uint8_t cpuStatsCoreCount();

#endif
