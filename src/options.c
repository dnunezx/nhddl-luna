// LUNA 2026
#include "options.h"
#include "cheat_storage.h"
#include "common.h"
#include "devices/devices.h"
#include "ui/game_options.h"
#include "storage.h"
#include "vmc_storage.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <libcdvd.h>
#include <ps2sdkapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#define NEWLIB_PORT_AWARE
#include <fileXio_rpc.h>

int loadArgumentList(ArgumentList *options, struct DeviceMapEntry *device, char *filePath);
int parseOptionsFile(ArgumentList *result, FILE *file, struct DeviceMapEntry *device);
void appendArgument(ArgumentList *target, Argument *arg);
uint32_t getTimestamp();

const char BASE_CONFIG_PATH[] = "/LUNA";
const size_t BASE_CONFIG_PATH_LEN = sizeof(BASE_CONFIG_PATH) / sizeof(char);
const char LEGACY_BASE_CONFIG_PATH[] = "/nhddl";

const char globalOptionsPath[] = "/global.yaml";
const char lastTitlePath[] = "/lastTitle.bin";
static const char lastTitleTempPath[] = "/lastTitle.bin.tmp";
static const char ps2LogoPath[] = "/ps2Logo.txt";
static const char ps2LogoTempPath[] = "/ps2Logo.txt.tmp";
static const char gameCorePath[] = "/gameCore.txt";
static const char gameCoreTempPath[] = "/gameCore.txt.tmp";

static int buildConfigFilePathAtBase(char *targetPath, size_t targetSize,
                                     const char *targetMountpoint, const char *basePath,
                                     const char *targetFileName) {
  int length = snprintf(targetPath, targetSize, "%s%s%s%s", targetMountpoint, basePath,
                        (targetFileName != NULL && targetFileName[0] != '/') ? "/" : "",
                        targetFileName != NULL ? targetFileName : "");
  if (length < 0 || (size_t)length >= targetSize) {
    if (targetSize > 0)
      targetPath[0] = '\0';
    return -ENAMETOOLONG;
  }
  return 0;
}

// Writes full path to targetFileName into targetPath.
// If targetFileName is NULL, will return path to config directory
int buildConfigFilePath(char *targetPath, size_t targetSize, const char *targetMountpoint,
                        const char *targetFileName) {
  return buildConfigFilePathAtBase(targetPath, targetSize, targetMountpoint, BASE_CONFIG_PATH,
                                   targetFileName);
}

int buildLegacyConfigFilePath(char *targetPath, size_t targetSize, const char *targetMountpoint,
                              const char *targetFileName) {
  return buildConfigFilePathAtBase(targetPath, targetSize, targetMountpoint,
                                   LEGACY_BASE_CONFIG_PATH, targetFileName);
}

static int mmcePathMissing(const char *path) {
  const char *name = strrchr(path, '/');
  if (!name || !name[1])
    return 0;
  char parent[PATH_MAX];
  size_t length = (size_t)(name - path);
  int atRoot = length && name[-1] == ':';
  if (length + atRoot >= sizeof(parent))
    return 0;
  memcpy(parent, path, length);
  // The raw fileXio call needs a slash to address the MMCE root directory.
  if (atRoot) parent[length++] = '/';
  parent[length] = '\0';

  int directory = fileXioDopen(parent);
  if (directory < 0)
    return !atRoot && (directory == -ENOENT || (directory == -1 && mmcePathMissing(parent)));
  iox_dirent_t entry;
  int result;
  while ((result = fileXioDread(directory, &entry)) > 0) {
    if (!strcasecmp(entry.name, name + 1))
      break;
  }
  return fileXioDclose(directory) >= 0 && result == 0;
}

int configFileMissing(const char *path) {
  iox_stat_t info;
  // BDM exposes raw FatFs errors. PS2SDK's stat wrapper can also obscure the
  // UDPFS server's distinction between a missing file and a storage error.
  if (!strncmp(path, "mass", 4) && path[4] >= '0' && path[4] <= '9' && path[5] == ':') {
    int result = fileXioGetStat(path, &info);
    return result == -4 || result == -5;
  }
  if (!strncmp(path, "udpfs0:", 7))
    return fileXioGetStat(path, &info) == -ENOENT;
  if (!strncmp(path, "mmce0:", 6) || !strncmp(path, "mmce1:", 6)) {
    int result = fileXioGetStat(path, &info);
    // MMCE can return the same -1 for a missing file and a device error.
    // Require a complete directory listing before treating the path as absent.
    return result == -ENOENT || (result == -1 && mmcePathMissing(path));
  }
  struct stat posixInfo;
  return stat(path, &posixInfo) < 0 && errno == ENOENT;
}

static int readAll(int fd, void *buffer, size_t length) {
  size_t offset = 0;
  while (offset < length) {
    int result = read(fd, (char *)buffer + offset, length - offset);
    if (result <= 0)
      return -EIO;
    offset += (size_t)result;
  }
  return 0;
}

static int writeAll(int fd, const void *buffer, size_t length) {
  size_t offset = 0;
  while (offset < length) {
    int result = write(fd, (const char *)buffer + offset, length - offset);
    if (result <= 0)
      return -EIO;
    offset += (size_t)result;
  }
  return 0;
}

int commitConfigFileBuffered(const char *tempPath, const char *path, void *buffer, size_t capacity) {
  if (!buffer || !capacity || !strcmp(tempPath, path))
    return -EINVAL;
  // Keep the complete staged record until the destination is closed. On the
  // ATA filesystem, remove/rename has left neither file available after a
  // failed commit. Readers accept the temporary record if a copy is interrupted.
  int source = open(tempPath, O_RDONLY);
  if (source < 0) {
    return -EIO;
  }
  int destination = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (destination < 0) {
    close(source);
    return -EIO;
  }
  int result = 0;
  ssize_t count;
  while ((count = read(source, buffer, capacity)) > 0) {
    if (writeAll(destination, buffer, (size_t)count)) {
      result = -EIO;
      break;
    }
  }
  if (count < 0)
    result = -EIO;
  if (close(destination) < 0)
    result = -EIO;
  close(source);
  if (result) {
    return result;
  }
  remove(tempPath);
  return 0;
}

int commitConfigFile(const char *tempPath, const char *path) {
  char buffer[256];
  return commitConfigFileBuffered(tempPath, path, buffer, sizeof(buffer));
}

static int readLastTitleFile(const char *path, char *titlePath, size_t titlePathSize,
                             uint32_t *timestamp) {
  char candidate[PATH_MAX + 1];
  int fd = open(path, O_RDONLY);
  int fileSize;
  size_t pathLength;
  uint32_t candidateTimestamp;

  if (fd < 0)
    return fd;
  fileSize = lseek(fd, 0, SEEK_END);
  if (fileSize < (int)(sizeof(candidateTimestamp) + 1) ||
      fileSize > (int)(sizeof(candidateTimestamp) + PATH_MAX)) {
    close(fd);
    return -EFBIG;
  }
  pathLength = (size_t)fileSize - sizeof(candidateTimestamp);
  if (pathLength >= titlePathSize || lseek(fd, 0, SEEK_SET) < 0 ||
      readAll(fd, &candidateTimestamp, sizeof(candidateTimestamp)) ||
      readAll(fd, candidate, pathLength)) {
    close(fd);
    return -EIO;
  }
  close(fd);
  candidate[pathLength] = '\0';
  memcpy(titlePath, candidate, pathLength + 1);
  *timestamp = candidateTimestamp;
  return 0;
}

// Gets last launched title path into titlePath
// Searches for the latest file across all mounted BDM devices
int getLastLaunchedTitle(char *titlePath, size_t titlePathSize) {
  char targetPath[PATH_MAX];
  uint32_t maxTimestamp = 0;
  int found = 0;

  if (titlePath == NULL || titlePathSize == 0)
    return -EINVAL;
  titlePath[0] = '\0';
  for (int i = 0; i < MAX_DEVICES; i++) {
    struct DeviceMapEntry *device;
    const char *paths[] = {lastTitlePath, lastTitleTempPath, lastTitlePath};
    if (deviceModeMap[i].mode == MODE_NONE || deviceModeMap[i].mountpoint == NULL) {
      break;
    }
    device = deviceModeMap[i].metadev ? deviceModeMap[i].metadev : &deviceModeMap[i];

    for (int pathIndex = 0; pathIndex < 3; pathIndex++) {
      char candidate[PATH_MAX + 1];
      uint32_t timestamp;
      int pathResult = (pathIndex < 2)
                           ? buildConfigFilePath(targetPath, sizeof(targetPath), device->mountpoint,
                                                 paths[pathIndex])
                           : buildLegacyConfigFilePath(targetPath, sizeof(targetPath), device->mountpoint,
                                                       paths[pathIndex]);
      if (pathResult || readLastTitleFile(targetPath, candidate, sizeof(candidate), &timestamp))
        continue;
      if (!found || timestamp >= maxTimestamp) {
        strlcpy(titlePath, candidate, titlePathSize);
        maxTimestamp = timestamp;
        found = 1;
      }
    }
  }
  return found ? 0 : -ENOENT;
}

// Writes last launched title path into lastTitle file on title mountpoint
int updateLastLaunchedTitle(struct DeviceMapEntry *device, char *titlePath) {
  if (device->metadev) { // Fallback to metadata device if set
    device = device->metadev;
  }

  char targetPath[PATH_MAX];
  char tempPath[PATH_MAX];
  if (buildConfigFilePath(targetPath, sizeof(targetPath), device->mountpoint, NULL))
    return -ENAMETOOLONG;

  // Make sure config directory exists
  struct stat st;
  if (stat(targetPath, &st) == -1) {
    mkdir(targetPath, 0777);
  }

  // Append last title file path
  if (buildConfigFilePath(targetPath, sizeof(targetPath), device->mountpoint, lastTitlePath) ||
      buildConfigFilePath(tempPath, sizeof(tempPath), device->mountpoint, lastTitleTempPath))
    return -ENAMETOOLONG;

  // Stage the complete record before replacing the prior known-good file.
  int fd = open(tempPath, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (fd < 0) {
    return -ENOENT;
  }

  // Write timestamp
  uint32_t timestamp = getTimestamp();
  if (writeAll(fd, &timestamp, sizeof(timestamp))) {
    close(fd);
    remove(tempPath);
    return -EIO;
  }

  // Write path without the mountpoint
  int mountpointLen = getRelativePathIdx(titlePath);
  if (mountpointLen < 0)
    mountpointLen = 0; // Write path as-is

  size_t writeLen = strlen(titlePath) + 1 - mountpointLen;
  if (writeLen > PATH_MAX || writeAll(fd, titlePath + mountpointLen, writeLen)) {
    close(fd);
    remove(tempPath);
    return -EIO;
  }
  close(fd);

  // Readers also accept the temporary path, so interrupted replacement cannot
  // discard the newly completed record even on filesystems without overwrite-rename.
  remove(targetPath);
  if (rename(tempPath, targetPath)) {
    return -EIO;
  }
  return 0;
}

// Generates ArgumentList from global config file located at targetMounpoint (usually ISO full path)
int getGlobalLaunchArguments(ArgumentList *result, struct DeviceMapEntry *device) {
  if (device->metadev) { // Fallback to metadata device if set
    device = device->metadev;
  }

  char targetPath[PATH_MAX];
  if (buildConfigFilePath(targetPath, sizeof(targetPath), device->mountpoint, globalOptionsPath))
    return -ENAMETOOLONG;
  int ret = loadArgumentList(result, device, targetPath);
  if (ret == -ENOENT &&
      !buildLegacyConfigFilePath(targetPath, sizeof(targetPath), device->mountpoint,
                                 globalOptionsPath))
    ret = loadArgumentList(result, device, targetPath);
  Argument *curArg = result->first;
  while (curArg != NULL) {
    curArg->isGlobal = 1;
    curArg = curArg->next;
  }
  return ret;
}

int loadPS2LogoEnabled(Target *target) {
  if (target == NULL || target->device == NULL)
    return 1;
  struct DeviceMapEntry *device = target->device->metadev ?
                                  target->device->metadev : target->device;
  if (device->mountpoint == NULL)
    return 1;
  const char *const paths[] = {ps2LogoTempPath, ps2LogoPath};
  char path[PATH_MAX];
  char value[16];
  for (int i = 0; i < 2; i++) {
    if (buildConfigFilePath(path, sizeof(path), device->mountpoint, paths[i]))
      continue;
    FILE *file = fopen(path, "r");
    if (file == NULL)
      continue;
    int readable = fgets(value, sizeof(value), file) != NULL;
    fclose(file);
    if (!readable)
      continue;
    value[strcspn(value, "\r\n")] = '\0';
    if (!strcmp(value, "off"))
      return 0;
    if (!strcmp(value, "on"))
      return 1;
  }
  return 1;
}

int savePS2LogoEnabled(Target *target, int enabled) {
  if (target == NULL || target->device == NULL)
    return -EINVAL;
  struct DeviceMapEntry *device = target->device->metadev ?
                                  target->device->metadev : target->device;
  if (device->mountpoint == NULL)
    return -EINVAL;
  char directory[PATH_MAX];
  char path[PATH_MAX];
  char tempPath[PATH_MAX];
  struct stat st;
  if (buildConfigFilePath(directory, sizeof(directory), device->mountpoint, NULL) ||
      buildConfigFilePath(path, sizeof(path), device->mountpoint, ps2LogoPath) ||
      buildConfigFilePath(tempPath, sizeof(tempPath), device->mountpoint,
                          ps2LogoTempPath))
    return -ENAMETOOLONG;
  if (stat(directory, &st) == -1 && mkdir(directory, 0777))
    return -EIO;
  FILE *file = fopen(tempPath, "w");
  if (file == NULL)
    return -EIO;
  int writeResult = fprintf(file, "%s\n", enabled ? "on" : "off");
  int closeResult = fclose(file);
  if (writeResult < 0 || closeResult) {
    remove(tempPath);
    return -EIO;
  }
  return commitConfigFile(tempPath, path);
}

// -1 means no valid saved choice, so existing global.yaml settings can apply.
static int readGameCorePreference(Target *target) {
  if (target == NULL || target->device == NULL)
    return -1;
  struct DeviceMapEntry *device = target->device->metadev ?
                                  target->device->metadev : target->device;
  if (device->mountpoint == NULL)
    return -1;
  const char *const paths[] = {gameCoreTempPath, gameCorePath};
  char path[PATH_MAX];
  char value[16];
  for (int i = 0; i < 2; i++) {
    if (buildConfigFilePath(path, sizeof(path), device->mountpoint, paths[i]))
      continue;
    FILE *file = fopen(path, "r");
    if (file == NULL)
      continue;
    int readable = fgets(value, sizeof(value), file) != NULL;
    fclose(file);
    if (!readable)
      continue;
    value[strcspn(value, "\r\n")] = '\0';
    if (!strcmp(value, "opl"))
      return 1;
    if (!strcmp(value, "neutrino"))
      return 0;
  }
  return -1;
}

int loadGameCoreOpl(Target *target) {
  int saved = readGameCorePreference(target);
  if (saved >= 0)
    return saved;
  if (target == NULL || target->device == NULL)
    return 0;
  ArgumentList *global = calloc(1, sizeof(*global));
  if (global == NULL)
    return 0;
  int result = getGlobalLaunchArguments(global, target->device);
  if (result) {
    freeArgumentList(global);
    return 0;
  }
  Argument *core = getArgument(global, "luna_core");
  int opl = core != NULL && !core->isDisabled && core->value != NULL &&
            !strcmp(core->value, "opl");
  freeArgumentList(global);
  return opl;
}

int saveGameCoreOpl(Target *target, int opl) {
  if (target == NULL || target->device == NULL)
    return -EINVAL;
  struct DeviceMapEntry *device = target->device->metadev ?
                                  target->device->metadev : target->device;
  if (device->mountpoint == NULL)
    return -EINVAL;
  char directory[PATH_MAX], path[PATH_MAX], tempPath[PATH_MAX];
  struct stat st;
  if (buildConfigFilePath(directory, sizeof(directory), device->mountpoint, NULL) ||
      buildConfigFilePath(path, sizeof(path), device->mountpoint, gameCorePath) ||
      buildConfigFilePath(tempPath, sizeof(tempPath), device->mountpoint,
                          gameCoreTempPath))
    return -ENAMETOOLONG;
  if (stat(directory, &st) == -1 && mkdir(directory, 0777))
    return -EIO;
  FILE *file = fopen(tempPath, "w");
  if (file == NULL)
    return -EIO;
  int writeResult = fprintf(file, "%s\n", opl ? "opl" : "neutrino");
  int closeResult = fclose(file);
  if (writeResult < 0 || closeResult) {
    remove(tempPath);
    return -EIO;
  }
  return commitConfigFile(tempPath, path);
}

static uint32_t gameOptionsChecksum(uint32_t hash, const char *bytes, size_t length) {
  for (size_t i = 0; i < length; i++)
    hash = (hash ^ (unsigned char)bytes[i]) * 16777619U;
  return hash;
}

// A complete footer distinguishes a published recovery copy from an interrupted
// copy. No rename support is required from the storage driver.
static int gameOptionsBackupValid(const char *path) {
  FILE *file = fopen(path, "rb");
  if (!file) return 0;
  char line[PATH_MAX + 64], expected[64];
  uint32_t hash = 2166136261U;
  int valid = 0;
  while (fgets(line, sizeof(line), file)) {
    if (!strncmp(line, "# LUNA_CONFIG_BACKUP ", 21)) {
      snprintf(expected, sizeof(expected), "# LUNA_CONFIG_BACKUP %08x\n", (unsigned)hash);
      valid = !strcmp(line, expected) && fgetc(file) == EOF && !ferror(file);
      break;
    }
    hash = gameOptionsChecksum(hash, line, strlen(line));
  }
  if (fclose(file)) valid = 0;
  return valid;
}

static int titleConfigFileMissing(const char *path) {
  if (strncmp(path, "udpfs0:", 7)) return configFileMissing(path);
  // Some UDPFS servers return EIO from GETSTAT for absent files.
  int fd = open(path, O_RDONLY);
  if (fd < 0) return errno == ENOENT;
  close(fd);
  return 0;
}

static int readTitleArguments(ArgumentList *result, Target *target, int *cheatSettingsAbsent) {
  struct DeviceMapEntry *device = target->device;
  if (device->metadev) { // Fallback to metadata device if set
    device = device->metadev;
  }

  char directoryPath[PATH_MAX + 1];
  char targetPath[PATH_MAX + 1];
  // Prefer the current config directory, then older installations. Keep the
  // directory in the path: a bare "/<game>.yaml" cannot be loaded from the device.
  for (int base = 0; base < 2; base++) {
    int pathResult = base == 0
                         ? buildConfigFilePath(directoryPath, sizeof(directoryPath), device->mountpoint, NULL)
                         : buildLegacyConfigFilePath(directoryPath, sizeof(directoryPath), device->mountpoint, NULL);
    if (pathResult)
      return pathResult;
    DIR *directory = opendir(directoryPath);
    if (directory == NULL)
      continue;

    // Preserve legacy PS2 ISO prefix matching. A PS1 title or playlist
    // must match its own filename, including its recovery copy if present.
    char filename[PATH_MAX + 1] = "";
    struct dirent *entry;
    char setName[48];
    if (target->discs && target->discs->key[0])
      snprintf(setName, sizeof(setName), "PS1SET-%s", target->discs->key);
    const char *configName = target->discs && target->discs->key[0] ? setName : target->name;
    size_t nameLength = strlen(configName);
    // Check the primary and backup together, including differently cased names
    // and unreadable entries. Only a complete /LUNA listing proves absence.
    char cheatName[sizeof(LUNA_CHEAT_SETTINGS_FORMAT ".bak") + 11];
    size_t cheatLength = 0;
    if (!base && cheatSettingsAbsent && target->platform == TARGET_PS2 &&
        target->id && strlen(target->id) == 11) {
      snprintf(cheatName, sizeof(cheatName), LUNA_CHEAT_SETTINGS_FORMAT ".bak", target->id);
      cheatLength = strlen(cheatName) - 4;
    }
    errno = 0;
    while ((entry = readdir(directory)) != NULL) {
      size_t entryLength = strlen(entry->d_name);
      if (cheatLength && (entryLength == cheatLength || entryLength == cheatLength + 4) &&
          !strncasecmp(entry->d_name, cheatName, entryLength))
        cheatLength = 0;
      if (entryLength >= 9 && !strcmp(entry->d_name + entryLength - 9, ".yaml.bak"))
        entryLength -= 4;
      if (entry->d_type == DT_DIR || entryLength < nameLength + 5 ||
          (target->platform == TARGET_PS1 && entryLength != nameLength + 5) ||
          strncmp(entry->d_name, configName, nameLength) ||
          strncmp(entry->d_name + entryLength - 5, ".yaml", 5))
        continue;
      if (filename[0] == '\0' ||
          (entryLength == nameLength + 5 && entry->d_name[nameLength] == '.'))
      {
        strlcpy(filename, entry->d_name, sizeof(filename));
        filename[entryLength] = '\0';
      }
      if (entryLength == nameLength + 5 && entry->d_name[nameLength] == '.')
        break;
    }
    int complete = entry == NULL && errno == 0;
    // Some PS2 drivers return the closed descriptor on success.
    if (closedir(directory) >= 0 && complete && cheatLength)
      *cheatSettingsAbsent = 1;
    if (filename[0] == '\0')
      continue;
    if (snprintf(targetPath, sizeof(targetPath), "%s/%s", directoryPath, filename) >= sizeof(targetPath))
      return -ENAMETOOLONG;

    // A backup remains authoritative until the entire replacement succeeds.
    char backup[PATH_MAX + 8];
    if (snprintf(backup, sizeof(backup), "%s.bak", targetPath) >= sizeof(backup))
      return -ENAMETOOLONG;
    if (gameOptionsBackupValid(backup))
      return loadArgumentList(result, device, backup);
    if (titleConfigFileMissing(targetPath))
      continue; // An incomplete first backup must not hide legacy/default settings.
    return loadArgumentList(result, device, targetPath);
  }
  if (target->discs && target->discs->count && !target->discs->error[0]) {
    // Inherit Disc 1's existing compatibility choice until the set is saved.
    char memberName[256];
    const char *member = strrchr(target->discs->paths[0], '/');
    snprintf(memberName, sizeof(memberName), "%s", member ? member + 1 : target->discs->paths[0]);
    char *extension = strrchr(memberName, '.'); if (extension) *extension = 0;
    Target first = *target; first.discs = NULL; first.name = memberName;
    return getTitleLaunchArguments(result, &first);
  }
  return 0;
}

int getTitleLaunchArguments(ArgumentList *result, Target *target) {
  return readTitleArguments(result, target, NULL);
}

// UDPFS honors O_TRUNC on create and overwrite. Leave the destination in
// place until the write opens it. Other drivers can retain old trailing bytes.
static int prepareTitleConfigWrite(const char *path) {
  if (!strncmp(path, "udpfs0:", 7)) return 0;
  return remove(path) && !configFileMissing(path) ? -EIO : 0;
}

// Saves title launch arguments to title-specific config file.
// '$' before the argument name is used as 'disabled' flag.
// Empty value means that the argument is empty, but still should be used without the value.
static int writeTitleArgumentsFile(Target *target, ArgumentList *options,
                                    const char *path, int recovery) {
  if (prepareTitleConfigWrite(path)) return -EIO;
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (fd < 0) return -EIO;
  // Write each argument into the file
  char lineBuffer[PATH_MAX + 1];
  int len = 0;
  int ret = 0;
  uint32_t hash = 2166136261U;
  Argument *tArg = options->first;
  while (tArg != NULL) {
    len = 0;
    // Skip enabled global arguments
    // Write disabled global arguments as disabled empty arguments
    if (!tArg->isGlobal) {
      // Check if arg is a file path and trim mountpoint
      const char *value = tArg->value ? tArg->value : "";
      if (!strcmp(tArg->arg, "mc0") || !strcmp(tArg->arg, "mc1"))
        value = storageVMCRelativePath(target->device, value);
      else {
        len = tArg->value ? getRelativePathIdx(tArg->value) : 0;
        if (len > 0) value += len;
      }
      len = snprintf(lineBuffer, sizeof(lineBuffer), "%s%s: %s\n", (tArg->isDisabled) ? "$" : "", tArg->arg,
                     value);
    } else if (tArg->isDisabled && strcmp(tArg->arg, "logo")) {
      // The disabled library logo default is not a per-game override.
      len = snprintf(lineBuffer, sizeof(lineBuffer), "$%s:\n", tArg->arg);
    }
    if (len > 0) {
      if ((size_t)len >= sizeof(lineBuffer)) {
        ret = -ENAMETOOLONG;
        goto out;
      }
      if (writeAll(fd, lineBuffer, len)) {
        ret = -EIO;
        goto out;
      }
      hash = gameOptionsChecksum(hash, lineBuffer, (size_t)len);
    }
    tArg = tArg->next;
  }
  if (recovery) {
    len = snprintf(lineBuffer, sizeof(lineBuffer), "# LUNA_CONFIG_BACKUP %08x\n", (unsigned)hash);
    ret = writeAll(fd, lineBuffer, (size_t)len);
  }
out:
  if (close(fd) < 0 && !ret)
    ret = -EIO;
  return ret;
}

int updateTitleLaunchArguments(Target *target, ArgumentList *options) {
  struct DeviceMapEntry *device = target->device;
  if (device->metadev) { // Fallback to metadata device if set
    device = device->metadev;
  }

  // Build file path
  char lineBuffer[PATH_MAX + 1];
  if (buildConfigFilePath(lineBuffer, sizeof(lineBuffer), device->mountpoint, NULL))
    return -ENAMETOOLONG;
  struct stat st;
  if (stat(lineBuffer, &st) == -1 && mkdir(lineBuffer, 0777))
    return -EIO;
  char filename[PATH_MAX + 1];
  char setName[48];
  if (target->discs && target->discs->key[0])
    snprintf(setName, sizeof(setName), "PS1SET-%s", target->discs->key);
  const char *configName = target->discs && target->discs->key[0] ? setName : target->name;
  if (snprintf(filename, sizeof(filename), "%s.yaml", configName) >= sizeof(filename))
    return -ENAMETOOLONG;
  if (buildConfigFilePath(lineBuffer, sizeof(lineBuffer), device->mountpoint, filename))
    return -ENAMETOOLONG;

  char path[PATH_MAX + 1], stage[PATH_MAX + 8];
  char backup[PATH_MAX + 8], backupStage[PATH_MAX + 16];
  strcpy(path, lineBuffer);
  if (snprintf(stage, sizeof(stage), "%s.tmp", path) >= sizeof(stage) ||
      snprintf(backup, sizeof(backup), "%s.bak", path) >= sizeof(backup) ||
      snprintf(backupStage, sizeof(backupStage), "%s.bak.tmp", path) >= sizeof(backupStage))
    return -ENAMETOOLONG;

  int result = writeTitleArgumentsFile(target, options, stage, 0);
  if (result) return result;
  // Preserve the previous loaded choice, including legacy files and disc-set
  // inheritance. Publish the recovery file only after it is completely written.
  ArgumentList *previous = calloc(1, sizeof(*previous));
  if (!previous) return -ENOMEM;
  result = getTitleLaunchArguments(previous, target);
  if (!result && !gameOptionsBackupValid(backup)) {
    result = writeTitleArgumentsFile(target, previous, backupStage, 1);
    if (!result) result = prepareTitleConfigWrite(backup);
    if (!result) result = commitConfigFile(backupStage, backup);
    if (!result && !gameOptionsBackupValid(backup)) result = -EIO;
  }
  freeArgumentList(previous);
  if (result) return result;
  if (prepareTitleConfigWrite(path)) return -EIO;
  result = commitConfigFile(stage, path);
  if (result) return result;
  // Removing the recovery file publishes the new choice to readers.
  return remove(backup) && !titleConfigFileMissing(backup) ? -EIO : 0;
}

// Parses options file into ArgumentList
int loadArgumentList(ArgumentList *options, struct DeviceMapEntry *device, char *filePath) {
  // Open options file
  FILE *file = fopen(filePath, "r");
  if (file == NULL) {
    return -ENOENT;
  }

  // Initialize ArgumentList
  options->total = 0;
  options->first = NULL;
  options->last = NULL;

  // Parse options file
  if (parseOptionsFile(options, file, device)) {
    fclose(file);
    Argument *argument = options->last;
    while (argument != NULL) {
      Argument *previous = argument->prev;
      free(argument->arg);
      free(argument->value);
      free(argument);
      argument = previous;
    }
    options->first = NULL;
    options->last = NULL;
    options->total = 0;
    return -EIO;
  }

  fclose(file);
  return 0;
}

// Parses file into ArgumentList. Result may contain parsed arguments even if an error is returned.
// Adds mountpoint with the deviceNumber to arguments values that start with \ or /
int parseOptionsFile(ArgumentList *result, FILE *file, struct DeviceMapEntry *device) {
  // Our lines will mostly consist of file paths, which aren't likely to exceed 300 characters due to 255 character limit in exFAT path component
  char lineBuffer[PATH_MAX + 1];
  lineBuffer[0] = '\0';
  int isDisabled = 0;
  char *valuePtr = NULL;
  char *argPtr = NULL;

  while (fgets(lineBuffer, PATH_MAX, file)) { // fgets reutrns NULL if EOF or an error occurs
    argPtr = lineBuffer;
    while (isspace((int)*argPtr))
      argPtr++; // Advance argument until the first non-whitespace character

    if (argPtr[0] == '#') // Ignore commented lines
      continue;

    // Find the start of the value
    valuePtr = strchr(lineBuffer, ':');
    if (!valuePtr)
      continue;

    // Terminate the string argPtr points to at the argument name
    *valuePtr = '\0';

    // Trim whitespace and terminate the value
    do {
      valuePtr++;
    } while (isspace((int)*valuePtr));
    valuePtr[strcspn(valuePtr, "#\r\n")] = '\0'; // Terminate the value at the line end or comment token

    // Trim whitespace at the end of argument and value strings
    char *tempPtr = argPtr + strlen(argPtr) - 1;
    while (isspace((int)*tempPtr)) {
      *tempPtr = '\0';
      tempPtr--;
    }
    tempPtr = valuePtr + strlen(valuePtr) - 1;
    while (isspace((int)*tempPtr)) {
      *tempPtr = '\0';
      tempPtr--;
    }

    // Admit only the supported frontend metadata; it is filtered at handoff.
    const char *name = argPtr[0] == '$' ? argPtr + 1 : argPtr;
    if (!strncmp(name, "luna_", 5) &&
        strcmp(name, "luna_ps1_code_validation") &&
        strcmp(name, "luna_ps1_hdtv_fix") &&
        strcmp(name, "luna_ps1_start_disc") &&
        strcmp(name, "luna_neutrino_disable_igr") &&
        strcmp(name, "luna_core") && strcmp(name, "luna_opl_compat") &&
        strcmp(name, "luna_opl_gsm") && strcmp(name, "luna_opl_field_flip"))
      continue;

    char *newValue = NULL;
    if (device && (valuePtr[0] == '/' || valuePtr[0] == '\\')) {
      // Add device mountpoint to argument value if path starts with \ or /
      newValue = calloc(sizeof(char), strlen(valuePtr) + 1 + strlen(device->mountpoint));
      // Replace current mountpoint with device number.
      strcpy(newValue, device->mountpoint);
      strcat(newValue, valuePtr);
    }

    if (argPtr[0] == '$') {
      argPtr++;
      isDisabled = 1;
    } else
      isDisabled = 0;

    Argument *arg = NULL;
    if (newValue) {
      arg = newArgument(argPtr, newValue);
      free(newValue);
    } else
      arg = newArgument(argPtr, valuePtr);

    arg->isDisabled = isDisabled;
    appendArgument(result, arg);
  }
  if (ferror(file) || !feof(file)) {
    return -EIO;
  }

  return 0;
}

// Completely frees Argument and returns pointer to a previous argument in the list
Argument *freeArgument(Argument *arg) {
  Argument *prev = NULL;
  if (arg->arg)
    free(arg->arg);
  if (arg->value)
    free(arg->value);
  if (arg->prev)
    prev = arg->prev;

  free(arg);
  return prev;
}

// Completely frees ArgumentList. Passed pointer will not be valid after this function executes
void freeArgumentList(ArgumentList *result) {
  Argument *tArg = result->last;
  while (tArg != NULL) {
    tArg = freeArgument(tArg);
  }
  result->first = NULL;
  result->last = NULL;
  result->total = 0;
  free(result);
}

// Makes and returns a deep copy of src without prev/next pointers.
Argument *copyArgument(Argument *src) {
  // Do a deep copy for argument and value
  Argument *copy = calloc(sizeof(Argument), 1);
  copy->isGlobal = src->isGlobal;
  copy->isDisabled = src->isDisabled;
  if (src->arg)
    copy->arg = strdup(src->arg);
  if (src->value)
    copy->value = strdup(src->value);
  return copy;
}

// Replaces argument and value in dst, freeing arg and value.
// Keeps next and prev pointers.
void replaceArgument(Argument *dst, Argument *src) {
  // Do a deep copy for argument and value
  if (dst->arg)
    free(dst->arg);
  if (dst->value)
    free(dst->value);
  dst->isGlobal = src->isGlobal;
  dst->isDisabled = src->isDisabled;
  if (src->arg)
    dst->arg = strdup(src->arg);
  if (src->value)
    dst->value = strdup(src->value);
}

// Creates new Argument with passed argName and value.
// Copies both argName and value
Argument *newArgument(const char *argName, const char *value) {
  Argument *arg = malloc(sizeof(Argument));
  arg->isDisabled = 0;
  arg->isGlobal = 0;
  arg->prev = NULL;
  arg->next = NULL;
  if (argName)
    arg->arg = strdup(argName);
  if (value)
    arg->value = strdup(value);

  return arg;
}

// Appends arg to the end of target
void appendArgument(ArgumentList *target, Argument *arg) {
  target->total++;

  if (!target->first) {
    target->first = arg;
  } else {
    target->last->next = arg;
    arg->prev = target->last;
  }
  target->last = arg;
}

// Does a deep copy of arg and inserts it into target.
// Always places COMPAT_MODES_ARG on the top of the list
void appendArgumentCopy(ArgumentList *target, Argument *arg) {
  // Do a deep copy for argument and value
  Argument *copy = copyArgument(arg);
  appendArgument(target, copy);
}

// Merges two lists into one, ignoring arguments in the second list that already exist in the first list.
// All arguments merged from the second list are a deep copy of arguments in source lists.
// Expects both lists to be initialized.
void mergeArgumentLists(ArgumentList *list1, ArgumentList *list2) {
  Argument *curArg1;
  Argument *curArg2 = list2->first;
  int isDuplicate = 0;

  // Copy arguments from the second list into result
  while (curArg2 != NULL) {
    isDuplicate = 0;
    // Look for duplicate arguments in the first list
    curArg1 = list1->first;
    while (curArg1 != NULL) {
      // If result already contains argument with the same name, skip it
      if (!strcmp(curArg2->arg, curArg1->arg)) {
        isDuplicate = 1;
        // If argument is disabled and has no value
        if (curArg1->isDisabled && (curArg1->value[0] == '\0')) {
          // Replace element in list1 with disabled element from list2
          replaceArgument(curArg1, curArg2);
          curArg1->isDisabled = 1;
        }
        break;
      }
      curArg1 = curArg1->next;
    }
    // If no duplicate was found, insert the argument
    if (!isDuplicate) {
      appendArgumentCopy(list1, curArg2);
    }
    curArg2 = curArg2->next;
  }
}

int isPS2FileCard(const Argument *argument) {
  return (!strcmp(argument->arg, "mc0") || !strcmp(argument->arg, "mc1")) &&
         argument->value && *argument->value && strcmp(argument->value, "no");
}

static int activeFileCards(ArgumentList *arguments) {
  int slots = 0;
  for (Argument *a = arguments->first; a; a = a->next)
    if (!a->isDisabled && isPS2FileCard(a)) slots |= !strcmp(a->arg, "mc0") ? 1 : 2;
  return slots;
}

// Confirm candidates with the same lookup used at launch. A disabled title
// override still takes priority over a file card inherited from global.yaml.
static int checkTitleCards(Target *target, int inherited, Target **conflict) {
  ArgumentList *title = calloc(1, sizeof(*title));
  if (!title) return -ENOMEM;
  int result = getTitleLaunchArguments(title, target);
  if (!result && (activeFileCards(title) ||
                  ((inherited & 1) && !getArgument(title, "mc0")) ||
                  ((inherited & 2) && !getArgument(title, "mc1"))))
    *conflict = target;
  freeArgumentList(title);
  return result;
}

// Most games have no settings file. Enumerate the two config directories
// once instead of opening and searching both directories for every game.
static int checkDeviceCards(TargetList *library, struct DeviceMapEntry *device, Target **conflict) {
  struct DeviceMapEntry *meta = device->metadev ? device->metadev : device;
  ArgumentList *global = calloc(1, sizeof(*global));
  if (!global) return -ENOMEM;
  int result = getGlobalLaunchArguments(global, device);
  int inherited = activeFileCards(global);
  freeArgumentList(global);
  if (result && result != -ENOENT) return result;
  if (inherited) {
    for (Target *t = library->first; t; t = t->next) {
      if (t->platform != TARGET_PS2 || t->device != device) continue;
      result = checkTitleCards(t, inherited, conflict);
      if (result || *conflict) return result;
    }
    return 0;
  }

  for (int base = 0; base < 2; ++base) {
    char path[PATH_MAX + 1];
    const char *root = base ? LEGACY_BASE_CONFIG_PATH : BASE_CONFIG_PATH;
    if (buildConfigFilePathAtBase(path, sizeof(path), meta->mountpoint, root, NULL))
      return -ENAMETOOLONG;
    DIR *dir = opendir(path);
    if (!dir) continue;
    struct dirent *entry;
    result = 0;
    while (!result && !*conflict && (entry = readdir(dir))) {
      const char *name = entry->d_name;
      size_t n = strlen(name);
      if (n > 9 && !strcmp(name + n - 9, ".yaml.bak")) n -= 4;
      if (entry->d_type == DT_DIR || n <= 5 || strncmp(name + n - 5, ".yaml", 5)) continue;
      int checked = 0;
      for (Target *t = library->first; t; t = t->next) {
        if (t->platform != TARGET_PS2 || t->device != device) continue;
        size_t length = strlen(t->name);
        if (length > n - 5 || strncmp(name, t->name, length)) continue;
        if (!checked) {
          result = buildConfigFilePathAtBase(path, sizeof(path), meta->mountpoint, root, name);
          if (result) break;
          ArgumentList *candidate = calloc(1, sizeof(*candidate));
          if (!candidate) { result = -ENOMEM; break; }
          result = loadArgumentList(candidate, meta, path);
          checked = activeFileCards(candidate);
          freeArgumentList(candidate);
          if (result || !checked) break;
        }
        result = checkTitleCards(t, 0, conflict);
        if (result || *conflict) break;
      }
    }
    closedir(dir);
    if (result || *conflict) return result;
  }
  return 0;
}

int findPS2FileCardConflict(TargetList *library, ModeType enabled, Target **conflict) {
  *conflict = NULL;
  if (!library) return 0;
  struct DeviceMapEntry *checked[MAX_DEVICES];
  int count = 0;
  for (Target *t = library->first; t; t = t->next) {
    if (t->platform != TARGET_PS2 || !t->device || !(t->device->mode & enabled)) continue;
    int i = 0;
    while (i < count && checked[i] != t->device) ++i;
    if (i < count) continue;
    if (count == MAX_DEVICES) return -EOVERFLOW;
    checked[count++] = t->device;
    int result = checkDeviceCards(library, t->device, conflict);
    if (result || *conflict) return result;
  }
  return 0;
}

// Retrieves argument from the list
Argument *getArgument(ArgumentList *target, const char *argumentName) {
  Argument *arg = target->first;
  while (arg != NULL) {
    if (!strcmp(arg->arg, argumentName)) {
      return arg;
    }
    arg = arg->next;
  }
  return NULL;
}

// Creates new argument and inserts it into the list
Argument *insertArgument(ArgumentList *target, const char *argumentName, char *value) {
  Argument *arg = newArgument(argumentName, value);
  appendArgument(target, arg);
  return arg;
}

// Loads both global and title launch arguments, returning pointer to a merged list
ArgumentList *loadLaunchArgumentLists(Target *target) {
  int res = 0;
  // Initialize global argument list
  ArgumentList *globalArguments = calloc(sizeof(ArgumentList), 1);
  if ((res = getGlobalLaunchArguments(globalArguments, target->device))) {
  }
  int globalOpl = readGameCorePreference(target);
  if (globalOpl < 0) {
    Argument *core = getArgument(globalArguments, "luna_core");
    globalOpl = core != NULL && !core->isDisabled && core->value != NULL &&
                !strcmp(core->value, "opl");
  }
  // Initialize title list and merge global into it
  ArgumentList *titleArguments = calloc(sizeof(ArgumentList), 1);
  int cheatSettingsAbsent = 0;
  if ((res = readTitleArguments(titleArguments, target, &cheatSettingsAbsent))) {
  }
  int titleLogoOverride = getArgument(titleArguments, "logo") != NULL;
  int titleCoreOverride = getArgument(titleArguments, "luna_core") != NULL;
  ArgumentList *result;
  if (titleArguments->total != 0) {
    // Merge lists
    mergeArgumentLists(titleArguments, globalArguments);
    freeArgumentList(globalArguments);
    result = titleArguments;
  } else {
    // If there are no title arguments, use global arguments directly.
    free(titleArguments);
    result = globalArguments;
  }
  result->cheatSettingsAbsent = cheatSettingsAbsent;
  Argument *logo = getArgument(result, "logo");
  if (titleLogoOverride && logo != NULL)
    logo->isGlobal = 0;
  Argument *core = getArgument(result, "luna_core");
  if (titleCoreOverride && core != NULL)
    core->isGlobal = 0;
  (void)lunaApplyGlobalGameCore(result, globalOpl);
  (void)lunaApplyGlobalPS2Logo(result, loadPS2LogoEnabled(target));
  if (!res && target->platform == TARGET_PS2 && STORAGE_SETTINGS.ps2VirtualCards) {
    for (int slot = 0; slot < 2; ++slot) {
      const char *name = slot ? "mc1" : "mc0";
      char path[LUNA_VMC_PATH];
      if (getArgument(result, name) || storagePS2SharedCardPath(target->device, slot, path, sizeof(path)))
        continue;
      Argument *card = insertArgument(result, name, path);
      if (card) card->isGlobal = 1;
    }
  }
  return result;
}

// Generates 32-bit timestamp from RTC.
// Will wrap around every 64th year
uint32_t getTimestamp() {
  // Initialize libcdvd to get timestamp
  if (sceCdInit(SCECdINoD)) {
    // Read clock
    sceCdCLOCK time;
    sceCdReadClock(&time);
    sceCdInit(SCECdEXIT);

    // Pack date into 32-bit timestamp
    // Y   26 M 22 D  17 H  12 M    6 S    0
    // 111111 1111 11111 11111 111111 111111
    uint32_t sum = ((uint32_t)btoi(time.year)) << 26 |        // Year
                   ((uint32_t)btoi(time.month) & 0xF) << 22 | // Month
                   ((uint32_t)btoi(time.day)) << 17 |         // Day
                   ((uint32_t)btoi(time.hour)) << 12 |        // Hour
                   ((uint32_t)btoi(time.minute)) << 6 |       // Minute
                   (btoi(time.second) & 0x3F);                // Second
    return sum;
  }
  return 0;
}
