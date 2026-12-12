#ifndef LUNA_QUICK_PLAY_H
#define LUNA_QUICK_PLAY_H

#include "target.h"

void quickPlayConfigure(const char *directory, const char *bootPath);
int quickPlayIsBoot(void);
int quickPlayExport(Target *target);
Target *quickPlayFindTarget(TargetList *titles);

#endif
