#ifndef LUNA_ROCKET_FAVORITES_H
#define LUNA_ROCKET_FAVORITES_H

#include "target.h"

#define ROCKET_FAVORITE_ARG "-rocket-favorite="

void rocketFavoritesConfigure(const char *directory);
Target *rocketFindFavorite(TargetList *titles, const char *selection);

// Snapshot the Favorites list for export and artwork preparation. The worker
// never borrows targets or accesses the renderer.
void rocketFavoritesQueue(const TargetList *favorites);
void rocketFavoritesService(uint32_t now);
void rocketFavoritesPause(void);
void rocketFavoritesStop(void);

#endif
