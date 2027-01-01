#include "../core/options.h"
#ifdef USE_DLNA

#include "dlna_client.h"
#include <WiFi.h>
#include <WiFiClient.h>
#include <HTTPClient.h>
#include <strings.h>
#include <stdlib.h>
#include <esp_heap_caps.h>

static const IPAddress DLNA_SSDP_ADDRESS(239, 255, 255, 250);
static const uint16_t DLNA_SSDP_PORT = 1900;
static const size_t DLNA_SSDP_BUFFER_SIZE = 1024;
static const size_t DLNA_DESCRIPTION_MAX_SIZE = 8192;

static void trimHeaderValue(char* value) {
  if (!value) return;
  char* start = value;
  while (*start == ' ' || *start == '\t') ++start;
  if (start != value) memmove(value, start, strlen(start) + 1);
  size_t len = strlen(value);
  while (len && (value[len - 1] == ' ' || value[len - 1] == '\t' || value[len - 1] == '\r')) value[--len] = 0;
}

uint8_t DlnaClient::discover(DlnaServer* servers, uint8_t capacity, uint32_t timeoutMs) {
  if (!servers || !capacity) return 0;
  memset(servers, 0, sizeof(DlnaServer) * capacity);

  WiFiUDP udp;
  if (!udp.begin(0)) {
    Serial.println("[DLNA][SSDP] UDP begin failed");
    return 0;
  }

  static const char request[] =
    "M-SEARCH * HTTP/1.1\r\n"
    "HOST: 239.255.255.250:1900\r\n"
    "MAN: \"ssdp:discover\"\r\n"
    "MX: 2\r\n"
    "ST: urn:schemas-upnp-org:device:MediaServer:1\r\n"
    "\r\n";

  if (!udp.beginPacket(DLNA_SSDP_ADDRESS, DLNA_SSDP_PORT)) {
    Serial.println("[DLNA][SSDP] beginPacket failed");
    udp.stop();
    return 0;
  }
  udp.write(reinterpret_cast<const uint8_t*>(request), sizeof(request) - 1);
  if (!udp.endPacket()) {
    Serial.println("[DLNA][SSDP] endPacket failed");
    udp.stop();
    return 0;
  }

  uint8_t found = 0;
  const uint32_t started = millis();
  char response[DLNA_SSDP_BUFFER_SIZE];

  while ((uint32_t)(millis() - started) < timeoutMs) {
    if (udp.parsePacket() <= 0) {
      delay(5);
      continue;
    }

    size_t used = 0;
    while (udp.available() && used < sizeof(response) - 1) response[used++] = (char)udp.read();
    while (udp.available()) udp.read();
    response[used] = 0;
    if (!used || found >= capacity) continue;

    DlnaServer candidate{};
    if (!parseResponse(response, candidate)) continue;

    bool duplicate = false;
    for (uint8_t i = 0; i < found; ++i) {
      if (!strcmp(servers[i].location, candidate.location) ||
          (candidate.usn[0] && !strcmp(servers[i].usn, candidate.usn))) {
        duplicate = true;
        break;
      }
    }
    if (!duplicate) {
      servers[found++] = candidate;
#ifdef DLNA_DEBUG      
      Serial.printf("[DLNA][SSDP] Found: %s (%s)\n", candidate.location, candidate.server);
#endif      
    }
  }

  udp.stop();
#ifdef DLNA_DEBUG      
  Serial.printf("[DLNA][SSDP] Discovery complete: %u server(s)\n", found);
#endif      
  return found;
}

bool DlnaClient::parseResponse(char* response, DlnaServer& server) {
  if (strncmp(response, "HTTP/1.1 200", 12) && strncmp(response, "HTTP/1.0 200", 12)) return false;
  if (!copyHeader(response, "LOCATION", server.location, sizeof(server.location))) return false;
  copyHeader(response, "USN", server.usn, sizeof(server.usn));
  copyHeader(response, "SERVER", server.server, sizeof(server.server));
  copyHeader(response, "ST", server.searchTarget, sizeof(server.searchTarget));
  return true;
}

bool DlnaClient::copyHeader(const char* response, const char* name, char* out, size_t outSize) {
  if (!response || !name || !out || outSize < 2) return false;
  out[0] = 0;
  const size_t nameLen = strlen(name);
  const char* line = strstr(response, "\r\n");
  if (!line) return false;
  line += 2;

  while (*line) {
    const char* end = strstr(line, "\r\n");
    if (!end || end == line) break;
    if ((size_t)(end - line) > nameLen && !strncasecmp(line, name, nameLen) && line[nameLen] == ':') {
      size_t len = (size_t)(end - (line + nameLen + 1));
      if (len >= outSize) len = outSize - 1;
      memcpy(out, line + nameLen + 1, len);
      out[len] = 0;
      trimHeaderValue(out);
      return out[0] != 0;
    }
    line = end + 2;
  }
  return false;
}

String DlnaClient::extractTag(const String& xml, const char* tag, int from) {
  String openTag = String("<") + tag + ">";
  String closeTag = String("</") + tag + ">";
  int start = xml.indexOf(openTag, from);
  if (start < 0) return String();
  start += openTag.length();
  int end = xml.indexOf(closeTag, start);
  if (end < 0) return String();

  String value = xml.substring(start, end);
  value.trim();
  value.replace("&amp;", "&");
  value.replace("&lt;", "<");
  value.replace("&gt;", ">");
  value.replace("&quot;", String((char)34));
  value.replace("&apos;", "'");
  return value;
}

String DlnaClient::resolveUrl(const String& descriptionUrl, const String& urlBase, const String& controlPath) {
  String path = controlPath;
  path.trim();
  if (!path.length()) return String();
  if (path.startsWith("http://") || path.startsWith("https://")) return path;

  int scheme = descriptionUrl.indexOf("://");
  if (scheme < 0) return String();
  int pathStart = descriptionUrl.indexOf('/', scheme + 3);
  String origin = pathStart < 0 ? descriptionUrl : descriptionUrl.substring(0, pathStart);
  if (path.startsWith("/")) return origin + path;

  String base = urlBase;
  if (!base.length()) {
    base = pathStart < 0 ? descriptionUrl + "/" : descriptionUrl.substring(0, descriptionUrl.lastIndexOf('/') + 1);
  } else if (!base.endsWith("/")) {
    int slash = base.lastIndexOf('/');
    int baseScheme = base.indexOf("://");
    if (slash < baseScheme + 3) base += "/";
    else base = base.substring(0, slash + 1);
  }
  return base + path;
}

bool DlnaClient::resolveContentDirectory(const DlnaServer& server, String& controlUrl) {
  controlUrl = "";
  if (!server.location[0]) {
    Serial.println("[DLNA][DESC] empty server LOCATION");
    return false;
  }

  WiFiClient client;
  HTTPClient http;
  http.setConnectTimeout(3000);
  http.setTimeout(5000);
  if (!http.begin(client, server.location)) {
    Serial.println("[DLNA][DESC] HTTP begin failed");
    return false;
  }

  int code = http.GET();
  if (code != HTTP_CODE_OK) {
#ifdef DLNA_DEBUG      
    Serial.printf("[DLNA][DESC] HTTP status: %d\n", code);
#endif
    http.end();
    return false;
  }

  int contentLength = http.getSize();
  if (contentLength > (int)DLNA_DESCRIPTION_MAX_SIZE) {
    Serial.printf("[DLNA][DESC] description too large: %d bytes\n", contentLength);
    http.end();
    return false;
  }

  String xml;
  xml.reserve(contentLength > 0 ? (size_t)contentLength : 2048);
  Stream* stream = http.getStreamPtr();
  uint32_t lastData = millis();
  bool tooLarge = false;

  while (stream && (http.connected() || stream->available())) {
    while (stream->available()) {
      int ch = stream->read();
      if (ch < 0) break;
      if (xml.length() >= DLNA_DESCRIPTION_MAX_SIZE) {
        tooLarge = true;
        break;
      }
      xml += (char)ch;
      lastData = millis();
    }
    if (tooLarge || (uint32_t)(millis() - lastData) > 5000) break;
    if (!stream->available()) delay(1);
  }

  http.end();
  if (tooLarge || !xml.length()) {
    Serial.printf("[DLNA][DESC] empty or oversized response; bytes=%u tooLarge=%u\n",
                  (unsigned)xml.length(), tooLarge ? 1U : 0U);
    return false;
  }
  if (contentLength >= 0 && xml.length() != (size_t)contentLength) {
    Serial.println("[DLNA][DESC] Incomplete device description");
    return false;
  }

  if (server.usn[0]) {
    String expectedUdn(server.usn);
    int separator = expectedUdn.indexOf("::");
    if (separator >= 0) expectedUdn.remove(separator);
    String actualUdn = extractTag(xml, "UDN");
    if (!actualUdn.length() || !expectedUdn.equalsIgnoreCase(actualUdn)) {
      Serial.printf("[DLNA][DESC] UDN mismatch: expected='%s' actual='%s'\n",
                    expectedUdn.c_str(), actualUdn.c_str());
      return false;
    }
  }

  String urlBase = extractTag(xml, "URLBase");
  const String serviceType = "urn:schemas-upnp-org:service:ContentDirectory:1";
  int servicePos = 0;

  while ((servicePos = xml.indexOf("<service>", servicePos)) >= 0) {
    int serviceEnd = xml.indexOf("</service>", servicePos);
    if (serviceEnd < 0) break;
    String service = xml.substring(servicePos, serviceEnd);

    if (extractTag(service, "serviceType") == serviceType) {
      String controlPath = extractTag(service, "controlURL");
      controlUrl = resolveUrl(String(server.location), urlBase, controlPath);
      if (controlUrl.length()) {
#ifdef DLNA_DEBUG      
        Serial.printf("[DLNA][DESC] ContentDirectory: %s\n", controlUrl.c_str());
#endif        
        return true;
      }
      return false;
    }
    servicePos = serviceEnd + 10;
  }

  Serial.println("[DLNA][DESC] ContentDirectory service not found");
  return false;
}


static String dlnaXmlEscape(const String& input) {
  String out;
  out.reserve(input.length() + 16);
  for (size_t i = 0; i < input.length(); ++i) {
    switch (input[i]) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      case '\'': out += "&apos;"; break;
      default: out += input[i]; break;
    }
  }
  return out;
}

static void dlnaDecodeEntities(String& value) {
  // Decode ampersand last to avoid decoding nested entities twice.
  value.replace("&lt;", "<");
  value.replace("&gt;", ">");
  value.replace("&quot;", String((char)34));
  value.replace("&apos;", "'");
  value.replace("&#39;", "'");
  value.replace("&amp;", "&");
}

static String dlnaElementText(const String& xml, const char* localName, int from, int limit) {
  String wanted = String(":") + localName;
  int p = from;
  while ((p = xml.indexOf('<', p)) >= 0 && p < limit) {
    int nameStart = p + 1;
    if (nameStart < xml.length() && xml[nameStart] == '/') { p = nameStart + 1; continue; }
    int nameEnd = nameStart;
    while (nameEnd < xml.length() && (isalnum((uint8_t)xml[nameEnd]) || xml[nameEnd] == ':' || xml[nameEnd] == '_' || xml[nameEnd] == '-')) ++nameEnd;
    String qname = xml.substring(nameStart, nameEnd);
    bool match = qname == localName || (qname.endsWith(wanted));
    if (match) {
      int openEnd = xml.indexOf('>', nameEnd);
      if (openEnd < 0 || openEnd >= limit) return String();
      String closeTag = String("</") + qname + ">";
      int close = xml.indexOf(closeTag, openEnd + 1);
      if (close < 0 || close > limit) return String();
      String value = xml.substring(openEnd + 1, close);
      value.trim();
      dlnaDecodeEntities(value);
      return value;
    }
    p = nameEnd > p ? nameEnd : p + 1;
  }
  return String();
}

static String dlnaAttribute(const String& xml, int tagStart, int tagEnd, const char* name) {
  String key = String(name) + "=";
  int p = xml.indexOf(key, tagStart);
  if (p < 0 || p >= tagEnd) return String();
  p += key.length();
  if (p >= tagEnd || (xml[p] != '"' && xml[p] != '\'')) return String();
  char quote = xml[p++];
  int end = xml.indexOf(quote, p);
  if (end < 0 || end > tagEnd) return String();
  String value = xml.substring(p, end);
  dlnaDecodeEntities(value);
  return value;
}

static bool dlnaCopy(char* dst, size_t dstSize, const String& src) {
  if (!dst || dstSize == 0 || !src.length() || src.length() >= dstSize) return false;
  memcpy(dst, src.c_str(), src.length() + 1);
  return true;
}

static bool dlnaAudioMime(const String& mime) {
  String m = mime;
  m.toLowerCase();
  return m.startsWith("audio/") ||
         m == "application/ogg" ||
         m == "application/x-flac";
}

static int dlnaResourceScore(const String& protocolInfo, const String& url) {
  String p = protocolInfo;
  p.toLowerCase();
  String u = url;
  u.toLowerCase();

  int first = p.indexOf(':');
  int second = first >= 0 ? p.indexOf(':', first + 1) : -1;
  int third = second >= 0 ? p.indexOf(':', second + 1) : -1;
  String mime = second >= 0 ? p.substring(second + 1, third >= 0 ? third : p.length()) : "";
  mime.trim();

  if (p.indexOf("http-get") < 0 && !u.startsWith("http://") && !u.startsWith("https://")) return -1;
  if (mime == "audio/mpeg" || u.endsWith(".mp3")) return 100;
  if (mime == "audio/aac" || mime == "audio/aacp" || mime == "audio/x-aac" ||
      mime == "audio/mp4" || mime == "audio/x-m4a" || mime == "audio/vnd.dlna.adts" ||
      u.endsWith(".aac") || u.endsWith(".m4a")) return 90;
  if (mime == "audio/flac" || mime == "audio/x-flac" || u.endsWith(".flac")) return 85;
  if (mime == "audio/ogg" || mime == "application/ogg" || u.endsWith(".ogg") || u.endsWith(".oga")) return 80;
  return dlnaAudioMime(mime) ? 50 : -1;
}

// Normalize legacy Windows-1250 filenames returned as invalid UTF-8 by some servers.
// Standards-compliant UTF-8 titles are preserved byte-for-byte.
// Normalize Windows-1250 titles. Some servers first misinterpret CP1250
// bytes as ISO-8859-1 and then emit valid UTF-8 (e.g. 0xB3 -> U+00B3).
// Detect that signature and reverse the Latin-1 step before CP1250 conversion.
static void dlnaNormalizeTitleEncoding(String& value) {
  static const uint16_t cp1250[128] = {
    0x20AC,0xFFFD,0x201A,0xFFFD,0x201E,0x2026,0x2020,0x2021,
    0xFFFD,0x2030,0x0160,0x2039,0x015A,0x0164,0x017D,0x0179,
    0xFFFD,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,
    0xFFFD,0x2122,0x0161,0x203A,0x015B,0x0165,0x017E,0x017A,
    0x00A0,0x02C7,0x02D8,0x0141,0x00A4,0x0104,0x00A6,0x00A7,
    0x00A8,0x00A9,0x015E,0x00AB,0x00AC,0x00AD,0x00AE,0x017B,
    0x00B0,0x00B1,0x02DB,0x0142,0x00B4,0x00B5,0x00B6,0x00B7,
    0x00B8,0x0105,0x015F,0x00BB,0x013D,0x02DD,0x013E,0x017C,
    0x0154,0x00C1,0x00C2,0x0102,0x00C4,0x0139,0x0106,0x00C7,
    0x010C,0x00C9,0x0118,0x00CB,0x011A,0x00CD,0x00CE,0x010E,
    0x0110,0x0143,0x0147,0x00D3,0x00D4,0x0150,0x00D6,0x00D7,
    0x0158,0x016E,0x00DA,0x0170,0x00DC,0x00DD,0x0162,0x00DF,
    0x0155,0x00E1,0x00E2,0x0103,0x00E4,0x013A,0x0107,0x00E7,
    0x010D,0x00E9,0x0119,0x00EB,0x011B,0x00ED,0x00EE,0x010F,
    0x0111,0x0144,0x0148,0x00F3,0x00F4,0x0151,0x00F6,0x00F7,
    0x0159,0x016F,0x00FA,0x0171,0x00FC,0x00FD,0x0163,0x02D9
  };

  const uint8_t* bytes = (const uint8_t*)value.c_str();
  const size_t length = value.length();
  size_t pos = 0;
  bool validUtf8 = true;
  bool latin1Cp1250Signature = false;

  // First pass: validate UTF-8 and detect the legacy Latin-1/CP1250 signature.
  // Decode in place; do not keep a codepoint array on the worker task's stack.
  while (pos < length) {
    uint8_t c = bytes[pos];
    uint32_t code = 0;
    size_t n = 0;
    if (c < 0x80) { code = c; n = 1; }
    else if (c >= 0xC2 && c <= 0xDF) { code = c & 0x1F; n = 2; }
    else if (c >= 0xE0 && c <= 0xEF) { code = c & 0x0F; n = 3; }
    else if (c >= 0xF0 && c <= 0xF4) { code = c & 0x07; n = 4; }
    else { validUtf8 = false; break; }

    if (pos + n > length) { validUtf8 = false; break; }
    for (size_t j = 1; j < n; ++j) {
      if (bytes[pos + j] < 0x80 || bytes[pos + j] > 0xBF) {
        validUtf8 = false;
        break;
      }
      code = (code << 6) | (bytes[pos + j] & 0x3F);
    }
    if (!validUtf8 || (n == 3 && ((c == 0xE0 && bytes[pos + 1] < 0xA0) ||
        (c == 0xED && bytes[pos + 1] >= 0xA0))) ||
        (n == 4 && ((c == 0xF0 && bytes[pos + 1] < 0x90) ||
        (c == 0xF4 && bytes[pos + 1] >= 0x90)))) {
      validUtf8 = false;
      break;
    }

    if (code >= 0x80 && code <= 0xFF && cp1250[code - 0x80] != code)
      latin1Cp1250Signature = true;
    pos += n;
  }

  String converted;
  converted.reserve(length * 2);
  if (validUtf8) {
    // Second pass: convert validated UTF-8, applying CP1250 correction if needed.
    pos = 0;
    while (pos < length) {
      uint8_t c = bytes[pos];
      uint32_t code = 0;
      size_t n = 0;
      if (c < 0x80) { code = c; n = 1; }
      else if (c < 0xE0) { code = c & 0x1F; n = 2; }
      else if (c < 0xF0) { code = c & 0x0F; n = 3; }
      else { code = c & 0x07; n = 4; }
      for (size_t j = 1; j < n; ++j)
        code = (code << 6) | (bytes[pos + j] & 0x3F);
      pos += n;

      if (latin1Cp1250Signature && code >= 0x80 && code <= 0xFF)
        code = cp1250[code - 0x80];
      if (code < 0x80) converted += (char)code;
      else if (code < 0x800) {
        converted += (char)(0xC0 | (code >> 6));
        converted += (char)(0x80 | (code & 0x3F));
      } else if (code < 0x10000) {
        converted += (char)(0xE0 | (code >> 12));
        converted += (char)(0x80 | ((code >> 6) & 0x3F));
        converted += (char)(0x80 | (code & 0x3F));
      } else {
        converted += (char)(0xF0 | (code >> 18));
        converted += (char)(0x80 | ((code >> 12) & 0x3F));
        converted += (char)(0x80 | ((code >> 6) & 0x3F));
        converted += (char)(0x80 | (code & 0x3F));
      }
    }
  } else {
    // Raw non-UTF-8 response: treat its bytes as Windows-1250.
    for (size_t i = 0; i < length; ++i) {
      uint32_t code = bytes[i] < 0x80 ? bytes[i] : cp1250[bytes[i] - 0x80];
      if (code < 0x80) converted += (char)code;
      else if (code < 0x800) {
        converted += (char)(0xC0 | (code >> 6));
        converted += (char)(0x80 | (code & 0x3F));
      } else {
        converted += (char)(0xE0 | (code >> 12));
        converted += (char)(0x80 | ((code >> 6) & 0x3F));
        converted += (char)(0x80 | (code & 0x3F));
      }
    }
  }
  value = converted;
}

static bool dlnaParseEntry(const String& didl, int entryStart, int entryEnd, bool isContainer, DlnaEntry& entry) {
  String id = dlnaAttribute(didl, entryStart, entryEnd, "id");
  String title = dlnaElementText(didl, "title", entryStart, entryEnd);
  dlnaNormalizeTitleEncoding(title);
  if (!dlnaCopy(entry.id, sizeof(entry.id), id) ||
      !dlnaCopy(entry.title, isContainer ? sizeof(entry.title) - 2 : sizeof(entry.title), title)) return false;

  if (isContainer) {
    const size_t titleLength = strlen(entry.title);
    memmove(entry.title + 1, entry.title, titleLength + 1);
    entry.title[0] = '[';
    entry.title[titleLength + 1] = ']';
    entry.title[titleLength + 2] = '\0';
  }

  entry.isContainer = isContainer;
  entry.url[0] = 0;
  entry.mime[0] = 0;
  entry.size = 0;

  if (isContainer) return true;

  int bestScore = -1;
  int p = entryStart;
  while ((p = didl.indexOf("<res", p)) >= 0 && p < entryEnd) {
    int tagEnd = didl.indexOf('>', p);
    if (tagEnd < 0 || tagEnd >= entryEnd) break;
    int close = didl.indexOf("</res>", tagEnd + 1);
    if (close < 0 || close >= entryEnd) break;
    String url = didl.substring(tagEnd + 1, close);
    url.trim();
    dlnaDecodeEntities(url);
    String protocol = dlnaAttribute(didl, p, tagEnd, "protocolInfo");
    int score = dlnaResourceScore(protocol, url);
    if (score > bestScore && url.length() && url.length() < sizeof(entry.url)) {
      String mime = protocol.substring(protocol.lastIndexOf(':') + 1);
      int semi = mime.indexOf(';');
      if (semi >= 0) mime.remove(semi);
      if (dlnaCopy(entry.url, sizeof(entry.url), url)) {
        if (mime.length() < sizeof(entry.mime)) dlnaCopy(entry.mime, sizeof(entry.mime), mime);
        String resourceSize = dlnaAttribute(didl, p, tagEnd, "size");
        entry.size = resourceSize.length() ? (uint32_t)strtoul(resourceSize.c_str(), nullptr, 10) : 0;
        bestScore = score;
      }
    }
    p = close + 6;
  }
  // Keep unsupported items in the Browse index. The playlist uses the
  // server's object order; playback rejects entries without a usable URL.
  return true;
}

DlnaBrowsePage* DlnaClient::createBrowsePage() {
  DlnaBrowsePage* page = (DlnaBrowsePage*)heap_caps_calloc(1, sizeof(DlnaBrowsePage), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!page) page = (DlnaBrowsePage*)calloc(1, sizeof(DlnaBrowsePage));
  return page;
}

void DlnaClient::freeBrowsePage(DlnaBrowsePage* page) {
  if (page) free(page);
}

bool DlnaClient::browse(const String& controlUrl, const String& objectId,
                        uint32_t startingIndex, DlnaBrowsePage* page) {
  if (!page || !controlUrl.length() || !objectId.length()) {
    Serial.printf("[DLNA][BROWSE] invalid arguments: page=%u controlURL=%u objectId='%s'\n",
                  page ? 1U : 0U, controlUrl.length() ? 1U : 0U, objectId.c_str());
    return false;
  }
  memset(page, 0, sizeof(DlnaBrowsePage));
  page->startingIndex = startingIndex;

  static const size_t SOAP_MAX_SIZE = 128 * 1024;
  String soap;
  soap.reserve(512 + objectId.length() * 6);
  soap += "<?xml version=\"1.0\" encoding=\"utf-8\"?>";
  soap += "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body>";
  soap += "<u:Browse xmlns:u=\"urn:schemas-upnp-org:service:ContentDirectory:1\"><ObjectID>";
  soap += dlnaXmlEscape(objectId);
  soap += "</ObjectID><BrowseFlag>BrowseDirectChildren</BrowseFlag><Filter>*</Filter><StartingIndex>";
  soap += String(startingIndex);
  soap += "</StartingIndex><RequestedCount>" + String(DLNA_PAGE_SIZE) + "</RequestedCount><SortCriteria></SortCriteria></u:Browse></s:Body></s:Envelope>";

  WiFiClient client;
  HTTPClient http;
  http.setConnectTimeout(4000);
  http.setTimeout(8000);
  if (!http.begin(client, controlUrl)) {
    Serial.println("[DLNA][BROWSE] HTTP begin failed");
    return false;
  }
  http.addHeader("Content-Type", "text/xml; charset=\"utf-8\"");
  http.addHeader("SOAPACTION", "\"urn:schemas-upnp-org:service:ContentDirectory:1#Browse\"");

  int code = http.POST((uint8_t*)soap.c_str(), soap.length());
  if (code != HTTP_CODE_OK) {
#ifdef DLNA_DEBUG      
    Serial.printf("[DLNA][BROWSE] HTTP status: %d\n", code);
#endif    
    http.end();
    return false;
  }

  int contentLength = http.getSize();
  if (contentLength > (int)SOAP_MAX_SIZE) {
    http.end();
    Serial.printf("[DLNA][BROWSE] SOAP response too large: %d bytes\n", contentLength);
    return false;
  }

  char* response = (char*)heap_caps_malloc(SOAP_MAX_SIZE + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!response) response = (char*)malloc(SOAP_MAX_SIZE + 1);
  if (!response) {
    http.end();
    Serial.println("[DLNA][BROWSE] Response buffer allocation failed");
    return false;
  }

  size_t used = 0;
  NetworkClient* stream = http.getStreamPtr();
  uint32_t lastData = millis();
  bool tooLarge = false;
  while (stream && (http.connected() || stream->available()) &&
         (contentLength < 0 || used < (size_t)contentLength)) {
    int available = stream->available();
    if (available > 0) {
      if (used >= SOAP_MAX_SIZE) { tooLarge = true; break; }

      size_t toRead = (size_t)available;
      size_t remaining = SOAP_MAX_SIZE - used;
      if (toRead > remaining) toRead = remaining;
      if (contentLength >= 0) {
        remaining = (size_t)contentLength - used;
        if (toRead > remaining) toRead = remaining;
      }

      int bytesRead = stream->read((uint8_t*)response + used, toRead);
      if (bytesRead > 0) {
        used += (size_t)bytesRead;
        lastData = millis();
      }
    }
    if (tooLarge || (uint32_t)(millis() - lastData) > 8000) break;
    if (!stream->available()) delay(1);
  }
  http.end();
  response[used] = 0;
  if (tooLarge || !used || (contentLength >= 0 && used != (size_t)contentLength)) {
    if (contentLength >= 0 && used != (size_t)contentLength)
      Serial.println("[DLNA][BROWSE] Incomplete SOAP response");
    free(response);
    return false;
  }

  const char* nrStart = strstr(response, "<NumberReturned>");
  const char* totalStart = strstr(response, "<TotalMatches>");
  if (nrStart) page->numberReturned = strtoul(nrStart + 16, nullptr, 10);
  if (totalStart) page->totalMatches = strtoul(totalStart + 14, nullptr, 10);

  const char* resultStart = strstr(response, "<Result>");
  const char* resultEnd = resultStart ? strstr(resultStart + 8, "</Result>") : nullptr;
  if (!resultStart || !resultEnd || resultEnd < resultStart + 8) {
    Serial.printf("[DLNA][BROWSE] missing/invalid Result XML; NumberReturned=%lu TotalMatches=%lu bytes=%u\n",
                  (unsigned long)page->numberReturned, (unsigned long)page->totalMatches, (unsigned)used);
    free(response);
    return page->numberReturned == 0;
  }

  String didl;
  size_t didlLength = (size_t)(resultEnd - (resultStart + 8));
  didl.reserve(didlLength + 1);
  didl.concat(resultStart + 8, didlLength);
  free(response);
  dlnaDecodeEntities(didl);

  int pos = 0;
  while (page->count < DLNA_PAGE_SIZE) {
    int c = didl.indexOf("<container", pos);
    int i = didl.indexOf("<item", pos);
    bool isContainer = c >= 0 && (i < 0 || c < i);
    int start = isContainer ? c : i;
    if (start < 0) break;

    const char* closeName = isContainer ? "</container>" : "</item>";
    int end = didl.indexOf(closeName, start);
    if (end < 0) break;
    int after = end + strlen(closeName);

    DlnaEntry candidate{};
    if (dlnaParseEntry(didl, start, after, isContainer, candidate)) {
      page->entries[page->count++] = candidate;
    }
    pos = after;
  }

  if (page->numberReturned && page->count == 0) {
    Serial.printf("[DLNA][BROWSE] Server returned %lu objects but none were usable\n",
                  (unsigned long)page->numberReturned);
  } else {
#ifdef DLNA_DEBUG      
    Serial.printf("[DLNA][BROWSE] %lu/%lu entries from %lu (parsed %u)\n",
                  (unsigned long)page->numberReturned,
                  (unsigned long)page->totalMatches,
                  (unsigned long)startingIndex,
                  page->count);
#endif                  
  }
  return true;
}

#endif // USE_DLNA
