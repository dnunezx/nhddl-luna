#include "rocket_favorites.h"
#include "devices/devices.h"
#include "rocket_cover_cache.h"
#include "rocket_quick_play.h"
#include "ui/worker_lifecycle.h"
#include <kernel.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define FAVORITE_LEGACY_COUNT 6
#define FAVORITE_MAX 2048
#define FAVORITE_COVER_LIMIT 196
#define FAVORITE_MAGIC 0x56414652u /* RFAV */
#define FAVORITE_VERSION_METADATA 2
#define FAVORITE_VERSION 3
#define FAVORITE_JOB_INTERVAL_MS 200
#define FAVORITE_RECHECK_INTERVAL_MS 60000

typedef struct {
  char titleId[16];
  char title[96];
  char path[256];
  uint32_t hasCover;
  uint32_t coverHash;
} RocketFavorite;

typedef struct {
  uint32_t magic;
  uint16_t version;
  uint16_t count;
  uint32_t entriesHash;
  RocketFavorite entries[];
} RocketFavoriteFile;

typedef struct {
  char volume[PATH_MAX + 1];
  char sourcePath[PATH_MAX + 1];
  char titleId[16];
} RocketCoverJob;

_Static_assert(offsetof(RocketFavoriteFile, entries) == 12, "ROCKET favorites header size");
_Static_assert(sizeof(RocketFavorite) == 376, "ROCKET favorite entry size");

static char metadataPath[] = "mc0:/APP_LUNA/FAVORITE.DAT";
static char backupPath[] = "mc0:/APP_LUNA/FAVORITE.BAK";
static char stagePath[] = "mc0:/APP_LUNA/FAVORITE.NEW";
static int metadataEnabled;
static RocketFavoriteFile *pendingMetadata, *activeMetadata;
static char **pendingSources;
static RocketCoverJob activeCover;
static unsigned cursor, readyCovers, revision, activeRevision;
static uint32_t nextServiceMs;
static int deadlineSet, metadataJob;

static uint8_t workerStack[0x5000] __attribute__((aligned(16)));
static int workerId = -1, wakeSema = -1, doneSema = -1;
enum { JOB_IDLE, JOB_RUNNING, JOB_DONE, JOB_RETRY };
static volatile int jobState, coverReady, cancelled, stopping;

static void resetSweep(void) {
  cursor = metadataEnabled ? 0 : 1;
  readyCovers = 0;
}

static unsigned favoriteCoverIndex(unsigned position, unsigned count) {
  // Same as ROCKET: stage 0, 1, 2, then the last two (wrap-left), then 3 onward.
  if (count <= FAVORITE_LEGACY_COUNT || position < 3)
    return position;
  if (position < 5)
    return count - (position - 2);
  return position - 2;
}

void rocketFavoritesConfigure(const char *directory) {
  metadataEnabled = directory && !strncasecmp(directory, "mc", 2) &&
      (directory[2] == '0' || directory[2] == '1') &&
      (!strcasecmp(directory + 3, ":/APP_LUNA/") || !strcasecmp(directory + 3, ":/APP_LUNA"));
  if (metadataEnabled)
    metadataPath[2] = backupPath[2] = stagePath[2] = directory[2];
}

static size_t metadataBytes(const RocketFavoriteFile *file) {
  return offsetof(RocketFavoriteFile, entries) + file->count * sizeof(file->entries[0]);
}

static int readMetadata(const char *path, const RocketFavoriteFile *expected, int *equal,
                        unsigned selected, RocketFavorite *selectedEntry,
                        const volatile int *stop) {
  if (selectedEntry) selectedEntry->titleId[0] = '\0';
  FILE *file = fopen(path, "rb");
  if (!file) return 0;
  RocketFavoriteFile header;
  int valid = fread(&header, sizeof(header), 1, file) == 1 && header.magic == FAVORITE_MAGIC &&
      ((header.version == FAVORITE_VERSION && header.count <= FAVORITE_MAX) ||
       ((header.version == 1 || header.version == FAVORITE_VERSION_METADATA) &&
        header.count <= FAVORITE_LEGACY_COUNT));
  int same = valid && expected && !memcmp(&header, expected, sizeof(header));
  uint32_t hash = 2166136261u;
  for (unsigned i = 0; valid && i < header.count; i++) {
    if (stop && *stop) {
      valid = 0;
      break;
    }
    RocketFavorite entry;
    valid = fread(&entry, sizeof(entry), 1, file) == 1 &&
        entry.titleId[0] && !entry.titleId[sizeof(entry.titleId) - 1] &&
        entry.title[0] && !entry.title[sizeof(entry.title) - 1] &&
        entry.path[0] && !entry.path[sizeof(entry.path) - 1] && entry.hasCover <= 1 &&
        (header.version == 1 || (!entry.hasCover && !entry.coverHash));
    if (!valid) break;
    const uint8_t *bytes = (const uint8_t *)&entry;
    for (size_t offset = 0; offset < sizeof(entry); offset++)
      hash = (hash ^ bytes[offset]) * 16777619u;
    if (same && memcmp(&entry, &expected->entries[i], sizeof(entry))) same = 0;
    if (selectedEntry && i == selected) *selectedEntry = entry;
  }
  valid = valid && hash == header.entriesHash;
  if (valid && header.version != 1) valid = fgetc(file) == EOF && !ferror(file);
  if (equal) *equal = valid && same;
  return !fclose(file) && valid;
}

static void writeMetadata(const RocketFavoriteFile *data) {
  int equal = 0;
  int primaryValid = readMetadata(metadataPath, data, &equal, 0, NULL, &cancelled);
  int keepBackup = !primaryValid && !cancelled && readMetadata(backupPath, data, NULL, 0, NULL, &cancelled);
  size_t bytes = metadataBytes(data);
  if (cancelled || (primaryValid && equal)) return;
  FILE *file = fopen(stagePath, "wb");
  if (!file) return;
  size_t offset = 0;
  const unsigned char *record = (const unsigned char *)data;
  while (offset < bytes && !cancelled) {
    size_t chunk = bytes - offset < 8192 ? bytes - offset : 8192;
    if (fwrite(record + offset, 1, chunk, file) != chunk) break;
    offset += chunk;
  }
  if (!fclose(file) && offset == bytes && !cancelled &&
      readMetadata(stagePath, data, &equal, 0, NULL, &cancelled) &&
      equal && !cancelled)
    rocketPublishFile(stagePath, metadataPath, backupPath, keepBackup);
  remove(stagePath);
}

Target *rocketFindFavorite(TargetList *titles, const char *selection) {
  if (!metadataEnabled || !titles || !selection) return NULL;
  size_t digits = strspn(selection, "0123456789");
  if (!digits || digits > 4 || selection[digits] != ',' || strlen(selection + digits + 1) != 8 ||
      strspn(selection + digits + 1, "0123456789ABCDEFabcdef") != 8) return NULL;
  unsigned index = strtoul(selection, NULL, 10);
  if (index >= FAVORITE_MAX) return NULL;
  RocketFavorite entry;
  if (!readMetadata(metadataPath, NULL, NULL, index, &entry, NULL) &&
      !readMetadata(backupPath, NULL, NULL, index, &entry, NULL)) return NULL;
  if (!entry.titleId[0] ||
      rocketQuickPlayHash(&entry, sizeof(entry)) != strtoul(selection + digits + 1, NULL, 16)) return NULL;
  Target *matching = NULL;
  for (Target *target = titles->first; target; target = target->next) {
    if (target->id && target->fullPath && !strcmp(target->id, entry.titleId) &&
        !strcmp(target->fullPath, entry.path)) {
      if (matching) return NULL;
      matching = target;
    }
  }
  return matching;
}

void rocketFavoritesQueue(const TargetList *favorites) {
  unsigned capacity = favorites->total < FAVORITE_MAX ? favorites->total : FAVORITE_MAX;
  RocketFavoriteFile *data = calloc(1, sizeof(*data) + capacity * sizeof(data->entries[0]));
  char **sources = capacity ? calloc(capacity, sizeof(*sources)) : NULL;
  if (!data || (capacity && !sources)) {
    free(data);
    free(sources);
    return;
  }
  rocketFavoritesPause();
  if (pendingMetadata)
    for (unsigned i = 0; i < pendingMetadata->count; i++) free(pendingSources[i]);
  if (pendingMetadata != activeMetadata) free(pendingMetadata);
  free(pendingSources);
  pendingMetadata = data;
  pendingSources = sources;
  data->magic = FAVORITE_MAGIC;
  for (int i = 0; i < favorites->total && data->count < capacity; i++) {
    const Target *target = favorites->byIndex[i];
    RocketFavorite *entry = &data->entries[data->count];
    if (!target->id || !target->id[0] || strlen(target->id) >= sizeof(entry->titleId) ||
        !target->fullPath || !target->fullPath[0] || strlen(target->fullPath) >= sizeof(entry->path) ||
        !target->device) continue;
    strcpy(entry->titleId, target->id);
    strcpy(entry->path, target->fullPath);
    snprintf(entry->title, sizeof(entry->title), "%s",
             target->name && target->name[0] ? target->name : target->id);
    const struct DeviceMapEntry *device = target->device->metadev ? target->device->metadev : target->device;
    char source[PATH_MAX + 1];
    if (!buildCoverArtPath(source, sizeof(source), device, target->id))
      sources[data->count] = strdup(source);
    data->count++;
  }
  data->version = data->count <= FAVORITE_LEGACY_COUNT ? FAVORITE_VERSION_METADATA : FAVORITE_VERSION;
  data->entriesHash = rocketQuickPlayHash(data->entries, data->count * sizeof(data->entries[0]));
  revision++;
  resetSweep();
  deadlineSet = 0;
}

static void favoritesWorker(void) {
  for (;;) {
    WaitSema(wakeSema);
    if (stopping) break;
    coverReady = 0;
    if (!cancelled) {
      if (metadataJob)
        writeMetadata(activeMetadata);
      else if (activeCover.volume[0])
        coverReady = rocketCacheCover(activeCover.volume, activeCover.sourcePath, activeCover.titleId, &cancelled);
    }
    jobState = cancelled ? JOB_RETRY : JOB_DONE;
  }
  SignalSema(doneSema);
  ExitThread();
}

static int startWorker(void) {
  extern void *_gp;
  ee_sema_t sema = {.init_count = 0, .max_count = 1};
  wakeSema = CreateSema(&sema);
  doneSema = CreateSema(&sema);
  if (wakeSema >= 0 && doneSema >= 0) {
    ee_thread_t thread = {.func = favoritesWorker, .stack = workerStack, .stack_size = sizeof(workerStack),
                          .gp_reg = &_gp, .initial_priority = 0x28};
    workerId = CreateThread(&thread);
    if (workerId >= 0 && StartThread(workerId, NULL) >= 0) return 0;
    if (workerId >= 0) DeleteThread(workerId);
    workerId = -1;
  }
  rocketFavoritesStop();
  return -1;
}

void rocketFavoritesService(uint32_t now) {
  if (!pendingMetadata || jobState == JOB_RUNNING || (deadlineSet && (int32_t)(now - nextServiceMs) < 0)) return;
  if (activeMetadata != pendingMetadata) free(activeMetadata);
  activeMetadata = NULL;
  if (jobState == JOB_RETRY || jobState == JOB_DONE) {
    if (activeRevision == revision) {
      if (jobState == JOB_RETRY)
        cursor--;
      else
        readyCovers += coverReady;
    }
    jobState = JOB_IDLE;
  }
  deadlineSet = 1;
  if (cursor > pendingMetadata->count || readyCovers >= FAVORITE_COVER_LIMIT) {
    resetSweep();
    nextServiceMs = now + FAVORITE_RECHECK_INTERVAL_MS;
    return;
  }
  if (workerId < 0 && startWorker()) {
    nextServiceMs = now + FAVORITE_RECHECK_INTERVAL_MS;
    deadlineSet = 1;
    return;
  }
  nextServiceMs = now + FAVORITE_JOB_INTERVAL_MS;
  metadataJob = cursor == 0;
  if (metadataJob)
    activeMetadata = pendingMetadata;
  else {
    unsigned index = favoriteCoverIndex(cursor - 1, pendingMetadata->count);
    const char *source = pendingSources[index];
    activeCover.volume[0] = '\0';
    if (source) {
      // APA can put ART under pfs0:/OPL. Keep ROCKET at the volume root.
      size_t rootLength = strcspn(source, "/");
      memcpy(activeCover.volume, source, rootLength);
      activeCover.volume[rootLength] = '\0';
      strcpy(activeCover.sourcePath, source);
      strcpy(activeCover.titleId, pendingMetadata->entries[index].titleId);
    }
  }
  cursor++;
  activeRevision = revision;
  cancelled = 0;
  jobState = JOB_RUNNING;
  SignalSema(wakeSema);
}

void rocketFavoritesPause(void) {
  if (jobState == JOB_RUNNING) cancelled = 1;
}

void rocketFavoritesStop(void) {
  if (workerId >= 0) {
    stopping = cancelled = 1;
    SignalSema(wakeSema);
    WaitSema(doneSema);
    deleteFinishedWorker(workerId);
    workerId = -1;
    stopping = 0;
  }
  if (wakeSema >= 0) DeleteSema(wakeSema);
  if (doneSema >= 0) DeleteSema(doneSema);
  wakeSema = doneSema = -1;
  jobState = JOB_IDLE;
  if (activeMetadata != pendingMetadata) free(activeMetadata);
  activeMetadata = NULL;
}
