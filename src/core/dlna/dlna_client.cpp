#include "../options.h"
#ifdef USE_DLNA

#include "dlna_client.h"
#include <WiFi.h>
#include <WiFiClient.h>
#include <HTTPClient.h>
#include <strings.h>

static const IPAddress DLNA_SSDP_ADDRESS(239, 255, 255, 250);
static const uint16_t DLNA_SSDP_PORT = 1900;
static const size_t DLNA_SSDP_BUFFER_SIZE = 1200;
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
    udp.stop();
    return 0;
  }
  udp.write(reinterpret_cast<const uint8_t*>(request), sizeof(request) - 1);
  if (!udp.endPacket()) {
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
      Serial.printf("[DLNA][SSDP] Found: %s (%s)\n", candidate.location, candidate.server);
    }
  }

  udp.stop();
  Serial.printf("[DLNA][SSDP] Discovery complete: %u server(s)\n", found);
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
  if (!server.location[0]) return false;

  WiFiClient client;
  HTTPClient http;
  http.setConnectTimeout(3000);
  http.setTimeout(5000);
  if (!http.begin(client, server.location)) return false;

  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    Serial.printf("[DLNA][DESC] HTTP status: %d\n", code);
    http.end();
    return false;
  }

  int contentLength = http.getSize();
  if (contentLength > (int)DLNA_DESCRIPTION_MAX_SIZE) {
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
  if (tooLarge || !xml.length()) return false;
  if (contentLength >= 0 && xml.length() != (size_t)contentLength) {
    Serial.println("[DLNA][DESC] Incomplete device description");
    return false;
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
        Serial.printf("[DLNA][DESC] ContentDirectory: %s\n", controlUrl.c_str());
        return true;
      }
      return false;
    }
    servicePos = serviceEnd + 10;
  }

  Serial.println("[DLNA][DESC] ContentDirectory service not found");
  return false;
}

#endif // USE_DLNA
