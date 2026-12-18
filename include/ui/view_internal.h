// Original LUNA code: Danny Nunez (dnunezx) 2026
#ifndef LUNA_UI_VIEW_INTERNAL_H
#define LUNA_UI_VIEW_INTERNAL_H

#include "ui/graphics.h"
#include "ui/navigation.h"
#include "ui/art_cache.h"
#include "ui/views.h"
#include "ui/view_scroll.h"
#include <stdint.h>

extern char lineBuffer[255];
extern const int keepoutArea;
extern const int headerHeight;
extern const int footerHeight;
PromptBar uiLibraryPrompts(int canLaunch);
uint32_t uiNowMs(void);
int discWave(uint32_t phase);
void holdClassicDiscRotation(uint32_t resumeMs);
int psbbnFieldStableY(int y);
void drawGlassDiamond(int centerX, int centerY, int radius, int z, uint64_t color);
void drawOrbitalDisc(int centerX, int centerY, int radius, int z,
                     uint64_t centerColor, uint64_t edgeColor);
void drawSharedLibraryBackground(uint32_t frameNowMs);
int uiBorrowBackgroundWorkPages(GSTEXTURE *pages);
int uiBorrowCubeGlassMaps(GSTEXTURE **bump, GSTEXTURE **reflection, u32 *workZ);
void drawPSBBNFocusGlow(int left, int top, int rowRight, int textRight);
int orbitVisibleTitleIndex(void);
void drawPSBBNCover(GSTEXTURE *cover, float x1, float y1, float size, int cacheIdx,
                    int emphasis, int visibility, int z);
void formatPSBBNTitle(const char *source, char *destination, int maxWidth);
void getClassicCoverSize(int square, int *width, int *height);

#endif
