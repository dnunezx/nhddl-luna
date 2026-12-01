#ifndef LUNA_UI_APPEARANCE_H
#define LUNA_UI_APPEARANCE_H

#include "target.h"
#include "ui/animation.h"
#include <stdint.h>

enum {
  LUNA_CUBE_COLOR_ORIGINAL, LUNA_CUBE_COLOR_CYAN, LUNA_CUBE_COLOR_BLUE,
  LUNA_CUBE_COLOR_VIOLET, LUNA_CUBE_COLOR_ROSE, LUNA_CUBE_COLOR_GREEN,
  LUNA_CUBE_COLOR_GOLD, LUNA_CUBE_COLOR_COUNT
};
enum { LUNA_CUBE_FINISH_CLEAR, LUNA_CUBE_FINISH_FROSTED, LUNA_CUBE_FINISH_COUNT };
enum { LUNA_CUBE_GLOW_ORIGINAL, LUNA_CUBE_GLOW_SOFT, LUNA_CUBE_GLOW_OFF, LUNA_CUBE_GLOW_COUNT };

typedef struct LunaMenuCubes {
  uint32_t color, finish, glow;
} LunaMenuCubes;

// Storage values have explicit names; enum ordinals are never serialized.
typedef struct {
  uint32_t background, glassColor, font, ambientSound, enabledViews;
  uint32_t classicOverlap, collectionGameList, ps1CaseStyle;
  uint32_t orbsTheme, orbsAppearance, orbsColor, tailsColor, orbShapes;
  uint32_t ringColor;
  uint32_t spaceSpeed, spaceDepth;
  uint32_t ringEffectsColor;
  uint32_t ringOrbInteriorColor;
  uint32_t neoSpeed, neoDensity, neoColor;
  uint32_t collectionCoverEcho;
  LunaAnimations animations;
  LunaMenuCubes menuCubes;
} LunaAppearance;

// Always fills settings, including legacy/default fallback on read errors.
int loadAppearance(Target *target, LunaAppearance *settings);
int saveAppearance(Target *target, const LunaAppearance *settings);
// Device maps and mounted metadata locations can change during a rescan.
void resetAppearanceCache(void);
// Internal migration reader: preserves the individual files' existing rules.
void loadLegacyAppearance(Target *target, LunaAppearance *settings);

#endif
