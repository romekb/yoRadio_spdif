#include "ftpserver.h"

#if defined(USE_SD) && SDC_CS != 255 && (!defined(FTP_SERVER_ENABLED) || FTP_SERVER_ENABLED)
#include <algorithm>
#include "esp32-hal-psram.h"
#include "player.h"
#include "config.h"
#include "../audioI2S/spdif.h"
#include "../displays/tools/l10n.h"

SDCardFTPServer ftpServer;

static const char* FTP_SPIFFS_DIRS = "/.__ftpdirs";
static const char* FTP_SPIFFS_DIRS_TMP = "/.__ftpdirs.tmp";

static bool ftpSpiffsDirRecorded(const String &path) {
  if (path == "/") return true;
  File meta = SPIFFS.open(FTP_SPIFFS_DIRS, FILE_READ);
  if (!meta) return false;
  bool found = false;
  while (meta.available()) {
    String item = meta.readStringUntil('\n');
    item.trim();
    if (item == path) { found = true; break; }
  }
  meta.close();
  return found;
}

static bool ftpSpiffsSaveDir(const String &path, bool add) {
  String contents;
  File meta = SPIFFS.open(FTP_SPIFFS_DIRS, FILE_READ);
  if (meta) {
    while (meta.available()) {
      String item = meta.readStringUntil('\n');
      item.trim();
      if (item.length() && item != path) contents += item + "\n";
    }
    meta.close();
  }
  if (add) contents += path + "\n";
  SPIFFS.remove(FTP_SPIFFS_DIRS_TMP);
  File tmp = SPIFFS.open(FTP_SPIFFS_DIRS_TMP, FILE_WRITE);
  if (!tmp) return false;
  if (contents.length() && tmp.print(contents) != contents.length()) {
    tmp.close();
    SPIFFS.remove(FTP_SPIFFS_DIRS_TMP);
    return false;
  }
  tmp.close();
  SPIFFS.remove(FTP_SPIFFS_DIRS);
  if (!SPIFFS.rename(FTP_SPIFFS_DIRS_TMP, FTP_SPIFFS_DIRS)) {
    SPIFFS.remove(FTP_SPIFFS_DIRS_TMP);
    return false;
  }
  return true;
}

static bool ftpSpiffsDirExists(const String &path) {
  if (path == "/" || ftpSpiffsDirRecorded(path)) return true;
  File dir = SPIFFS.open(path, FILE_READ);
  bool result = dir && dir.isDirectory();
  if (dir) dir.close();
  return result;
}

static bool ftpSpiffsRememberParents(String path) {
  int slash = path.lastIndexOf('/');
  while (slash > 0) {
    String parent = path.substring(0, slash);
    if (!ftpSpiffsDirRecorded(parent) && !ftpSpiffsSaveDir(parent, true)) return false;
    path = parent;
    slash = path.lastIndexOf('/');
  }
  return true;
}

static bool ftpSpiffsDirEmpty(const String &path) {
  File dir = SPIFFS.open(path, FILE_READ);
  if (dir && dir.isDirectory()) {
    String name = dir.getNextFileName();
    dir.close();
    if (name.length()) return false;
  } else if (dir) dir.close();
  File meta = SPIFFS.open(FTP_SPIFFS_DIRS, FILE_READ);
  if (!meta) return true;
  bool empty = true;
  while (meta.available()) {
    String item = meta.readStringUntil('\n');
    item.trim();
    if (!item.length() || item == path) continue;
    int slash = item.lastIndexOf('/');
    String parent = slash > 0 ? item.substring(0, slash) : "/";
    if (parent == path) { empty = false; break; }
  }
  meta.close();
  return empty;
}

void SDCardFTPServer::begin() {
  if (!config.store.ftpServer) return;
  // The FTP control service is independent of SD availability. The card is
  // mounted lazily when a client opens a control session.
  if (_started || WiFi.status() != WL_CONNECTED) return;
  if (!_buffer) {
    if (psramInit()) {
      _bufferSize = 8192;
      _buffer = (uint8_t *)ps_calloc(_bufferSize, sizeof(uint8_t));
    }
    if (!_buffer) {
      _bufferSize = 1024;
      _buffer = (uint8_t *)calloc(_bufferSize, sizeof(uint8_t));
    }
    if (!_buffer) {
      _bufferSize = 0;
      Serial.println("##[FTP]# FTP buffer allocation failed");
      return;
    }
  }
  _control.begin();
  _control.setNoDelay(true);
  _started = true;
  Serial.printf("##[FTP]# FTP control listening on port %u, buffer: %u bytes\n", FTP_SERVER_PORT, (unsigned)_bufferSize);
}

void SDCardFTPServer::stop() {
  if (_spdifPausedForFTP) spdif_set_ftp_mode(false);
  _spdifPausedForFTP = false;
  _spdifPausePending = false;
  closeTransfer(false);
  if (_client) _client.stop();
  _control.stop();
  _passive.stop();
  _mountPending = false;
  _started = false;
  if (_buffer) {
    free(_buffer);
    _buffer = nullptr;
    _bufferSize = 0;
  }
}

void SDCardFTPServer::reply(uint16_t code, const String &message) {
  if (_client && _client.connected()) {
    _client.printf("%u %s\r\n", code, message.c_str());
  }
}

bool SDCardFTPServer::resolvePath(const String &input, FS* &fs, String &localPath, bool &virtualRoot) {
  String path = normalizePath(input);
  virtualRoot = false;
  if (!(config.store._reserved & FTP_SPIFFS_FLAG)) {
    fs = &sdman;
    localPath = path;
    return true;
  }
  if (path == "/") {
    fs = nullptr;
    localPath = "/";
    virtualRoot = true;
    return true;
  }
  if (path == "/[ SD_CARD ]" || path.startsWith("/[ SD_CARD ]/") ||
      path == "/SD_CARD" || path.startsWith("/SD_CARD/")) {
    fs = &sdman;
    localPath = path.startsWith("/[ SD_CARD ]") ? path.substring(12) : path.substring(8);
    if (!localPath.length()) localPath = "/";
    return true;
  }
  if (path == "/[ SPIFFS ]" || path.startsWith("/[ SPIFFS ]/") ||
      path == "/SPIFFS" || path.startsWith("/SPIFFS/")) {
    fs = &SPIFFS;
    localPath = path.startsWith("/[ SPIFFS ]") ? path.substring(11) : path.substring(7);
    if (!localPath.length()) localPath = "/";
    if (localPath.length() > 1 && localPath.endsWith("/")) localPath.remove(localPath.length() - 1);
    if (localPath == FTP_SPIFFS_DIRS || localPath == FTP_SPIFFS_DIRS_TMP) return false;
    return true;
  }
  return false;
}

String SDCardFTPServer::normalizePath(const String &input) {
  String path = input;
  path.trim();
  if (path.length() == 0) path = _cwd;
  if (!path.startsWith("/")) path = _cwd + ( _cwd.endsWith("/") ? "" : "/" ) + path;

  String result = "/";
  int start = 1;
  while (start <= path.length()) {
    int end = path.indexOf('/', start);
    if (end < 0) end = path.length();
    String part = path.substring(start, end);
    if (part == "..") {
      int slash = result.lastIndexOf('/');
      result = slash > 0 ? result.substring(0, slash) : "/";
    } else if (part.length() && part != ".") {
      if (!result.endsWith("/")) result += "/";
      result += part;
    }
    start = end + 1;
  }
  if (result.length() > 1 && input.endsWith("/")) result += "/";
  return result;
}

void SDCardFTPServer::closeTransfer(bool success) {
  const bool wasUpload = _transfer == UPLOADING;
  const bool completedUpload = success && wasUpload;
  const bool completedSdUpload = completedUpload && _transferFS == &sdman;
  if (_file) {
    if (_transfer == UPLOADING) _file.flush();
    _file.close();
  }
  if (_directory) _directory.close();
  if (_data) _data.stop();
  _transfer = IDLE;
  _transferFS = nullptr;
  _virtualRootListing = false;
  _spiffsMetaSent = false;
  _showVirtualParent = false;
  _virtualParentSent = false;
  _pasv = false;
  if (completedSdUpload) {
    _indexDirty = true;
//    _indexChangeAt = millis();
  }
  _indexChangeAt = millis();
  if (success) reply(226, "Transfer complete");
  else if (_client && _client.connected()) reply(426, "Transfer aborted");
}

void SDCardFTPServer::acceptData() {
  if (!_pasv || _data) return;
  WiFiClient incoming = _passive.accept();
  if (incoming) {
    _data = incoming;
    _data.setNoDelay(true);
    _passive.stop();
    _pasv = false;
  }
}

void SDCardFTPServer::startTransfer(Transfer transfer, const String &path, bool append) {
  if (!_loggedIn) { reply(530, "Please login"); return; }
  if (!_pasv) { reply(425, "Use PASV first"); return; }
  FS* fs = nullptr;
  String localPath;
  bool virtualRoot = false;
  if (!resolvePath(path, fs, localPath, virtualRoot)) { reply(550, "Invalid path"); return; }
  if (!virtualRoot && fs == &sdman && !sdman.ready) { reply(550, "No media"); return; }
  if (virtualRoot && transfer != LISTING) { reply(550, "Invalid path"); return; }

  _pendingPath = localPath;
  _transferFS = fs;
  _virtualRootListing = virtualRoot;
  _spiffsListPath = localPath;
  _spiffsSeen = "|";
  _spiffsMetaSent = false;
  _showVirtualParent = (config.store._reserved & FTP_SPIFFS_FLAG) && !virtualRoot && localPath == "/";
  _virtualParentSent = false;
  _transfer = transfer;
  reply(150, "Opening data connection");
  acceptData();

  if (transfer == LISTING) {
    config.setTitle("[ F T P ]");
    if (virtualRoot) return;
    if (fs == &SPIFFS) {
      if (!ftpSpiffsDirExists(localPath)) { closeTransfer(false); reply(550, "Not a directory"); return; }
      _directory = SPIFFS.open(localPath, FILE_READ);
      if (_directory && !_directory.isDirectory()) { closeTransfer(false); reply(550, "Not a directory"); }
    } else {
      _directory = fs->open(localPath, FILE_READ);
      if (!_directory || !_directory.isDirectory()) { closeTransfer(false); reply(550, "Not a directory"); }
    }
  } else if (transfer == DOWNLOADING) {
    _file = fs->open(localPath, FILE_READ);
    if (!_file || _file.isDirectory()) { closeTransfer(false); reply(550, "File unavailable"); }
  } else if (transfer == UPLOADING) {
    _file = fs->open(localPath, append ? FILE_APPEND : FILE_WRITE);
    if (!_file || _file.isDirectory()) { closeTransfer(false); reply(550, "Cannot create file"); }
  }
}
void SDCardFTPServer::sendListEntry(File &entry) {
  if (!_data || !entry) return;
  String name = entry.name();
  if (name.length() == 0) return;
  _data.printf("%s 1 ftp ftp %10u Jan  1 00:00 %s\r\n",
               entry.isDirectory() ? "drwxr-xr-x" : "-rw-r--r--",
               (unsigned)entry.size(), name.c_str());
}

void SDCardFTPServer::listStep() {
  if (!_data) { closeTransfer(false); return; }
  if (_showVirtualParent && !_virtualParentSent) {
    _data.print("drwxr-xr-x 1 ftp ftp          0 Jan  1 00:00 ..\r\n");
    _virtualParentSent = true;
  }
  if (_virtualRootListing) {
    _data.print("drwxr-xr-x 1 ftp ftp          0 Jan  1 00:00 [ SD_CARD ]\r\n");
    _data.print("drwxr-xr-x 1 ftp ftp          0 Jan  1 00:00 [ SPIFFS ]\r\n");
    closeTransfer(true);
    return;
  }
  // Send emulated empty directories once the passive data socket is ready.
  if (_transferFS == &SPIFFS && !_spiffsMetaSent) {
    File meta = SPIFFS.open(FTP_SPIFFS_DIRS, FILE_READ);
    if (meta) {
      while (meta.available()) {
        String item = meta.readStringUntil('\n');
        item.trim();
        if (!item.length() || item == _spiffsListPath) continue;
        int slash = item.lastIndexOf('/');
        String parent = slash > 0 ? item.substring(0, slash) : "/";
        if (parent != _spiffsListPath) continue;
        String child = item.substring(slash + 1);
        if (!child.length()) continue;
        _spiffsSeen += child + "|";
        _data.printf("drwxr-xr-x 1 ftp ftp %10u Jan  1 00:00 %s\r\n", 0U, child.c_str());
      }
      meta.close();
    }
    _spiffsMetaSent = true;
  }
  // An empty SPIFFS directory may exist only in the FTP metadata.
  if (!_directory) { closeTransfer(true); return; }
  for (uint8_t n = 0; n < 4; ++n) {
    bool isDir = false;
    String name = _directory.getNextFileName(&isDir);
    if (name.isEmpty()) { closeTransfer(true); return; }
    if (_transferFS == &SPIFFS) {
      String prefix = _spiffsListPath;
      if (prefix != "/" && name.startsWith(prefix)) name = name.substring(prefix.length());
      while (name.startsWith("/")) name.remove(0, 1);
      if (!name.length()) continue;
      int slash = name.indexOf('/');
      String child = slash >= 0 ? name.substring(0, slash) : name;
      if (child == ".__ftpdirs" || child == ".__ftpdirs.tmp") continue;
      String token = "|" + child + "|";
      if (_spiffsSeen.indexOf(token) >= 0) continue;
      _spiffsSeen += child + "|";
      bool directory = slash >= 0 || isDir;
      if (directory) {
        _data.printf("drwxr-xr-x 1 ftp ftp %10u Jan  1 00:00 %s\r\n", 0U, child.c_str());
      } else {
        String full = _spiffsListPath == "/" ? "/" + child : _spiffsListPath + "/" + child;
        File entry = SPIFFS.open(full, FILE_READ);
        if (entry) {
          _data.printf("-rw-r--r-- 1 ftp ftp %10u Jan  1 00:00 %s\r\n", (unsigned)entry.size(), child.c_str());
          entry.close();
        }
      }
    } else {
      String full = name;
      File entry = _transferFS->open(full, FILE_READ);
      if (entry) {
        _data.printf("%s 1 ftp ftp %10u Jan  1 00:00 %s\r\n",
                     isDir ? "drwxr-xr-x" : "-rw-r--r--",
                     (unsigned)entry.size(),
                     full.substring(full.lastIndexOf('/') + 1).c_str());
        entry.close();
      }
    }
  }
}
void SDCardFTPServer::transferStep() {
  if (_transfer == IDLE) return;
  // Wait until Player has processed PR_STOP before accessing the SD card.
  if (_resumeAfterFTP && player.status() != STOPPED) return;
  acceptData();

  // A passive connection may arrive after the 150 response. Wait while PASV
  // is armed; once a data socket was accepted, treat a closed socket as EOF.
  if (_transfer == UPLOADING) {
    if (!_data && _data.available() == 0) {
      if (!_pasv) closeTransfer(true);
      return;
    }
    // Drain several 2 KiB blocks per main-loop pass. This removes the
    // previous 512-byte-per-pass throughput ceiling while keeping a bound
    // on the time spent away from the audio decoder.
    for (uint8_t n = 0; n < 16; ++n) {
      int available = _data.available();
      if (available <= 0) break;
      size_t count = (size_t)available;
      if (count > _bufferSize) count = _bufferSize;
      int got = _data.read(_buffer, count);
      if (got > 0) {
        size_t saved = _file.write(_buffer, (size_t)got);
        if (saved != (size_t)got) {
          closeTransfer(false);
          return;
        }
      }
      if (got <= 0) break;
    }
    if (!_data.connected() && _data.available() == 0) closeTransfer(true);
    return;
  }

  if (!_data || !_data.connected()) {
    if (!_pasv) closeTransfer(false);
    return;
  }

  if (_transfer == LISTING) {
    listStep();
    return;
  }
  if (!_file) { closeTransfer(false); return; }

  if (_transfer == DOWNLOADING) {
    // Send up to 8 KiB per pass, yielding back to the radio loop regularly.
    for (uint8_t n = 0; n < 16; ++n) {
      size_t count = _file.read(_buffer, _bufferSize);
      if (!count) {
        closeTransfer(true);
        return;
      }
      size_t sent = _data.write(_buffer, count);
      if (sent != count) { closeTransfer(false); return; }
    }
  }
}

void SDCardFTPServer::command(String line) {
  line.trim();
  if (!line.length()) return;
  int split = line.indexOf(' ');
  String verb = split < 0 ? line : line.substring(0, split);
  String arg = split < 0 ? "" : line.substring(split + 1);
  verb.toUpperCase();
  arg.trim();
  _lastActivity = millis();

  if (verb == "USER") {
    _userAccepted = (arg == FTP_USER);
    _loggedIn = false;
    reply(_userAccepted ? 331 : 530, _userAccepted ? "Password required" : "Invalid username");
  } else if (verb == "PASS") {
    _loggedIn = (_userAccepted && arg == FTP_PASSWORD);
    reply(_loggedIn ? 230 : 530, _loggedIn ? "Login successful" : "Login incorrect");
  } else if (verb == "QUIT") {
    reply(221, "Goodbye");
    closeTransfer(false);
    _client.stop();
    config.setTitle(LANG::const_PlStopped);
    if (_spdifPausedForFTP) {
      spdif_set_ftp_mode(false);
      Serial.println("##[FTP]# SPDIF output resumed");
    }
  } else if (verb == "SYST") reply(215, "UNIX Type: L8");
  else if (verb == "FEAT") {
    _client.print("211-Features\r\n PASV\r\n SIZE\r\n UTF8\r\n211 End\r\n");
  } else if (verb == "TYPE") reply(200, "Type set");
  else if (verb == "NOOP") reply(200, "OK");
  else if (verb == "PWD" || verb == "XPWD") reply(257, "\"" + _cwd + "\"");
  else if (!_loggedIn) reply(530, "Please login");
  else if (verb == "CWD" || verb == "XCWD") {
    FS* fs = nullptr;
    String localPath;
    bool virtualRoot = false;
    if (!resolvePath(arg, fs, localPath, virtualRoot)) { reply(550, "Directory unavailable"); return; }
    bool valid = virtualRoot;
    if (!virtualRoot && fs == &sdman && !sdman.ready) { reply(550, "No media"); return; }
    if (!virtualRoot && fs == &SPIFFS) valid = ftpSpiffsDirExists(localPath);
    else if (!virtualRoot && fs) {
      File dir = fs->open(localPath, FILE_READ);
      valid = dir && dir.isDirectory();
      if (dir) dir.close();
    }
    if (valid) { _cwd = normalizePath(arg); reply(250, "Directory changed"); }
    else reply(550, "Directory unavailable");
  } else if (verb == "CDUP") {
    _cwd = normalizePath("..");
    reply(250, "Directory changed");
  } else if (verb == "PASV") {
    if (_data) _data.stop();
    _passive.stop();
    _passive.begin();
    _passive.setNoDelay(true);
    _pasv = true;
    IPAddress ip = WiFi.localIP();
    reply(227, "Entering Passive Mode (" + String(ip[0]) + "," + String(ip[1]) + "," +
                 String(ip[2]) + "," + String(ip[3]) + "," +
                 String(FTP_PASSIVE_PORT / 256) + "," + String(FTP_PASSIVE_PORT % 256) + ")");
  } else if (verb == "LIST" || verb == "NLST") startTransfer(LISTING, arg);
  else if (verb == "RETR") startTransfer(DOWNLOADING, arg);
  else if (verb == "STOR") startTransfer(UPLOADING, arg, false);
  else if (verb == "APPE") startTransfer(UPLOADING, arg, true);
  else if (verb == "MKD" || verb == "XMKD") {
    FS* fs = nullptr; String path; bool root = false;
    if (!resolvePath(arg, fs, path, root) || root) { reply(550, "Directory create"); return; }
    if (fs == &sdman) {
      reply(!sdman.ready ? 550 : (sdman.mkdir(path) ? 257 : 550), "Directory create");
    } else {
      String parent = path.substring(0, path.lastIndexOf('/'));
      if (!parent.length()) parent = "/";
      bool parentOK = ftpSpiffsDirExists(parent);
      File existing = SPIFFS.open(path, FILE_READ);
      bool isExistingFile = existing && !existing.isDirectory();
      if (existing) existing.close();
      bool canCreate = parentOK && !ftpSpiffsDirExists(path) && !isExistingFile;
      bool parentStored = !canCreate || parent == "/" || ftpSpiffsDirRecorded(parent) || ftpSpiffsSaveDir(parent, true);
      bool created = canCreate && parentStored && ftpSpiffsSaveDir(path, true);
      reply(created ? 257 : 550, "Directory create");
    }
  } else if (verb == "RMD" || verb == "XRMD") {
    FS* fs = nullptr; String path; bool root = false;
    if (!resolvePath(arg, fs, path, root) || root || path == "/") { reply(550, "Directory remove"); return; }
    if (fs == &sdman) reply(!sdman.ready ? 550 : (sdman.rmdir(path) ? 250 : 550), "Directory remove");
    else reply(ftpSpiffsDirExists(path) && ftpSpiffsDirEmpty(path) && ftpSpiffsSaveDir(path, false) ? 250 : 550, "Directory remove");
  } else if (verb == "DELE") {
    FS* fs = nullptr; String path; bool root = false;
    if (!resolvePath(arg, fs, path, root) || root || (fs == &sdman && !sdman.ready)) { reply(550, "File delete"); return; }
    bool removed = false;
    if (fs == &sdman) {
      removed = sdman.remove(path);
      if (removed) { _indexDirty = true; _indexChangeAt = millis(); }
    } else {
      File target = fs->open(path, FILE_READ);
      bool isFile = target && !target.isDirectory();
      if (target) target.close();
      removed = isFile && ftpSpiffsRememberParents(path) && fs->remove(path);
    }
    reply(removed ? 250 : 550, "File delete");
  } else if (verb == "RNFR") {
    FS* fs = nullptr; String path; bool root = false;
    bool valid = resolvePath(arg, fs, path, root) && !root && !(fs == &sdman && !sdman.ready);
    if (valid && fs == &sdman) valid = sdman.exists(path);
    else if (valid) {
      File target = fs->open(path, FILE_READ);
      valid = target && !target.isDirectory();
      if (target) target.close();
    }
    _renameFrom = valid ? normalizePath(arg) : "";
    reply(valid ? 350 : 550, "Send RNTO");
  } else if (verb == "RNTO") {
    FS* fromFS = nullptr; FS* toFS = nullptr; String fromPath, toPath; bool fromRoot = false, toRoot = false;
    bool validFrom = _renameFrom.length() && resolvePath(_renameFrom, fromFS, fromPath, fromRoot);
    bool validTo = resolvePath(arg, toFS, toPath, toRoot);
    bool canRename = validFrom && validTo && !fromRoot && !toRoot && fromFS == toFS &&
                     !(fromFS == &sdman && !sdman.ready);
    if (canRename && fromFS == &SPIFFS) canRename = ftpSpiffsRememberParents(fromPath);
    bool renamed = canRename && fromFS->rename(fromPath, toPath);
    if (renamed && fromFS == &sdman) { _indexDirty = true; _indexChangeAt = millis(); }
    reply(renamed ? 250 : 550, "Rename");
    _renameFrom = "";
  } else if (verb == "SIZE") {
    FS* fs = nullptr; String path; bool root = false;
    if (!resolvePath(arg, fs, path, root) || root || (fs == &sdman && !sdman.ready)) { reply(550, "File unavailable"); return; }
    File f = fs->open(path, FILE_READ);
    if (f && (fs == &sdman || !f.isDirectory())) { reply(213, String((unsigned long)f.size())); f.close(); }
    else { if (f) f.close(); reply(550, "File unavailable"); }
  } else if (verb == "ABOR") {
    closeTransfer(false);
    reply(226, "Abort successful");
  } else reply(502, "Command not implemented");
}

void SDCardFTPServer::resumePlaybackStep() {
  // Retry playback resume even after FTP has been disabled at runtime.
  if (_resumeAfterFTP && _resumeStation == 0) {
    _resumeAfterFTP = false;
    Serial.println("##[FTP]# Cannot resume playback: saved station is 0");
  }
  if (_resumeAfterFTP && (!_client || !_client.connected()) && _resumeStation > 0) {
    if (player.status() == PLAYING) {
      _resumeAfterFTP = false;
      _resumeCommandSent = false;
      Serial.println("##[FTP]# Playback resumed");
    } else if (!_resumeCommandSent || millis() - _resumeCommandAt >= 2500) {
      if (_resumeAttempts < 3) {
        player.sendCommand({PR_PLAY, (int)_resumeStation});
        _resumeCommandSent = true;
        _resumeCommandAt = millis();
        ++_resumeAttempts;
        Serial.printf("##[FTP]# Resume request %u for station %u\n", _resumeAttempts, _resumeStation);
      } else {
        _resumeAfterFTP = false;
        Serial.println("##[FTP]# Playback resume failed after 3 attempts");
      }
    }
  }
}

void SDCardFTPServer::loop() {
  if (!config.store.ftpServer) {
    if (_started) stop();
    if (WiFi.status() == WL_CONNECTED) resumePlaybackStep();
    return;
  }
  if (!_started) {
    begin();
    return;
  }
  if (WiFi.status() != WL_CONNECTED) {
    stop();
    return;
  }
  if (_client && !_client.connected()) {
    closeTransfer(false);
    _mountPending = false;
    _client.stop();
    _loggedIn = false;
    if (_spdifPausedForFTP) {
      spdif_set_ftp_mode(false);
      Serial.println("##[FTP]# SPDIF output resumed");
    }
    _spdifPausedForFTP = false;
    _spdifPausePending = false;
    if (_resumeAfterFTP) {
      _resumeCommandSent = false;
      _resumeAttempts = 0;
      Serial.printf("##[FTP]# FTP disconnected; scheduling playback resume at station %u\n", _resumeStation);
    }
  }
  if ((!_client || !_client.connected()) && !_resumeAfterFTP) {
    _client = _control.accept();
    if (_client) {
      _client.setNoDelay(true);
      _loggedIn = false;
      _userAccepted = false;
      _resumeAttempts = 0;
      _resumeCommandSent = false;
      _cwd = "/";
      _line = "";
      _mountPending = !sdman.ready;
      _spdifPausePending = true;
      // Give FTP exclusive access to the SD card and CPU while connected.
      // Remember playback only if it was active before this FTP session.
      _resumeAfterFTP = player.status() == PLAYING;
      if (_resumeAfterFTP) {
        _resumeStation = config.lastStation();
        player.sendCommand({PR_STOP, 0});
        Serial.println("##[FTP]# Playback paused for FTP transfer");
      }
      reply(220, (config.store._reserved & FTP_SPIFFS_FLAG) ? "yoRadio FTP ready" : "yoRadio SD FTP ready");
    }
  }

  // Do not pause the SPDIF consumer until the player has fully stopped:
  // otherwise a decoder could fill the PCM queue and block before PR_STOP.
  if (_spdifPausePending && player.status() == STOPPED) {
    spdif_set_ftp_mode(true);
    _spdifPausePending = false;
    _spdifPausedForFTP = true;
    Serial.println("##[FTP]# SPDIF output paused for FTP session");
  }
  // Mount only once per new FTP session, and only after playback has stopped.
  // This keeps SD initialization out of the audio path and avoids retry loops.
  if (_mountPending) {
    if (player.status() != STOPPED) return;
    _mountPending = false;
    if (sdman.start()) {
      Serial.println("##[FTP]# SD card mounted for FTP session");
    } else {
      Serial.println("##[FTP]# No SD media available for this FTP session");
    }
  }

  if (_client && _client.connected()) {
    uint8_t budget = 128;
    while (_client.available() && budget--) {
      char c = (char)_client.read();
      if (c == '\n') {
        command(_line);
        _line = "";
      } else if (c != '\r' && _line.length() < 512) _line += c;
    }
    config.screensaverTicks=SCREENSAVERSTARTUPDELAY;
    config.screensaverPlayingTicks=SCREENSAVERSTARTUPDELAY;    
  }
  transferStep();

  // yoRadio reads the SD playlist from PLAYLIST_SD_PATH / INDEX_SD_PATH.
  resumePlaybackStep();

  // Debounce playlist rebuilding: wait until file operations have been idle
  // for FTP_INDEX_IDLE_MS, so uploading a directory triggers one scan.
  if (_indexDirty && _transfer == IDLE && sdman.ready &&
      millis() - _indexChangeAt >= FTP_INDEX_IDLE_MS) {
    _indexDirty = false;
    Serial.println("##[FTP]# Rebuilding SD audio playlist index");
    sdman.indexSDPlaylist();
    Serial.println("##[FTP]# SD audio playlist index updated");
  }
}
#endif
