// WingmanQOL 0.3.59 network browsing: see network.hpp for the
// licence split (Samba smbclient subprocess; Netatalk Client
// afpcmd as a separate GPL-2.0 helper process, never linked) and
// the password rules (settings file only, never API/logs/argv).
#include "wingman/network.hpp"
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <random>

namespace fs = std::filesystem;
namespace wingman {
namespace network {
namespace {

// ------------------------------------------------------------ small helpers
std::vector<std::string> splitLines(const std::string& text) {
  std::vector<std::string> lines;
  size_t i = 0;
  while (i <= text.size()) {
    size_t j = text.find('\n', i);
    std::string line =
        text.substr(i, j == std::string::npos ? std::string::npos : j - i);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    lines.push_back(line);
    if (j == std::string::npos) break;
    i = j + 1;
  }
  return lines;
}
bool hasControl(const std::string& s) {
  for (unsigned char c : s)
    if (c < 0x20 || c == 0x7f) return true;
  return false;
}
// Days-from-civil (Howard Hinnant's algorithm) -> epoch seconds UTC.
// Remote listings print server-local times with no zone; treating
// them as UTC keeps the value stable and close enough for a
// Modified column. 0 when the date is not plausible.
int64_t epochUtc(int year, int month, int day, int hh, int mm, int ss) {
  if (year < 1970 || year > 2100 || month < 1 || month > 12 || day < 1 ||
      day > 31 || hh < 0 || hh > 23 || mm < 0 || mm > 59 || ss < 0 ||
      ss > 60)
    return 0;
  int y = month <= 2 ? year - 1 : year;
  int era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = static_cast<unsigned>(y - era * 400);
  unsigned mp = static_cast<unsigned>((month + 9) % 12);
  unsigned doy = (153 * mp + 2) / 5 + static_cast<unsigned>(day - 1);
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  int64_t days = static_cast<int64_t>(era) * 146097 +
                 static_cast<int64_t>(doe) - 719468;
  return days * 86400 + hh * 3600 + mm * 60 + ss;
}
int monthNumber(const std::string& mon) {
  static const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                  "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  for (int i = 0; i < 12; ++i)
    if (mon == kMonths[i]) return i + 1;
  return 0;
}
bool parseUint(const std::string& s, uint64_t& out) {
  if (s.empty()) return false;
  uint64_t v = 0;
  for (char c : s) {
    if (c < '0' || c > '9') return false;
    v = v * 10 + static_cast<uint64_t>(c - '0');
  }
  out = v;
  return true;
}
// Normalise a remote path: forward slashes, no leading/trailing
// slash, "." dropped, ".." refused (never browse above the share).
bool normaliseRemotePath(const std::string& path, std::string& out,
                         std::string& error) {
  if (hasControl(path)) {
    error = "path contains control characters";
    return false;
  }
  std::vector<std::string> parts;
  size_t i = 0;
  while (i <= path.size()) {
    size_t j = path.find_first_of("/\\", i);
    std::string part =
        path.substr(i, j == std::string::npos ? std::string::npos : j - i);
    if (part == "..") {
      error = "path refused: .. above the share root";
      return false;
    }
    if (!part.empty() && part != ".") parts.push_back(part);
    if (j == std::string::npos) break;
    i = j + 1;
  }
  out.clear();
  for (size_t k = 0; k < parts.size(); ++k) {
    if (k) out += "/";
    out += parts[k];
  }
  return true;
}
std::string baseName(const std::string& path) {
  size_t slash = path.find_last_of('/');
  return slash == std::string::npos ? path : path.substr(slash + 1);
}
std::string dirName(const std::string& path) {
  size_t slash = path.find_last_of('/');
  return slash == std::string::npos ? "" : path.substr(0, slash);
}

}  // namespace

Json entryJson(const std::string& name, bool directory, uint64_t size,
               int64_t modified) {
  Json item = Json::makeObject();
  item.set("name", Json::makeString(name));
  item.set("directory", Json::makeBool(directory));
  item.set("size", Json::makeNumber(static_cast<double>(size)));
  item.set("modified", Json::makeNumber(static_cast<double>(modified)));
  return item;
}
Json entriesJson(const std::vector<Entry>& entries) {
  Json arr = Json::makeArray();
  for (const Entry& e : entries)
    arr.arr.push_back(entryJson(e.name, e.directory, e.size, e.modified));
  return arr;
}
int64_t fileModifiedEpoch(const std::string& absPath) {
  struct stat st {};
  if (::stat(absPath.c_str(), &st) != 0) return 0;
  return static_cast<int64_t>(st.st_mtime);
}

// ------------------------------------------------------------ saved servers
namespace {
const char* kServerPrefix = "network.server.";
std::string serverKey(const std::string& id, const char* field) {
  return std::string(kServerPrefix) + id + "." + field;
}
bool validServerId(const std::string& id) {
  if (id.empty() || id.size() > 64) return false;
  for (char c : id) {
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_';
    if (!ok) return false;
  }
  return true;
}
bool validateServer(const Server& s, std::string& error) {
  if (s.protocol != "smb" && s.protocol != "afp") {
    error = "protocol must be smb or afp";
    return false;
  }
  if (s.host.empty() || hasControl(s.host) ||
      s.host.find_first_of(" /\\@") != std::string::npos) {
    error = "host is required and must be a hostname or IP address";
    return false;
  }
  for (const std::string* f : {&s.name, &s.share, &s.username, &s.password}) {
    if (hasControl(*f)) {
      error = "server fields must not contain control characters";
      return false;
    }
  }
  if (s.password != trim(s.password)) {
    error = "password must not start or end with a space "
            "(settings file format trims values)";
    return false;
  }
  if (s.share.find_first_of("/\\") != std::string::npos) {
    error = "share/volume must be a single name, not a path";
    return false;
  }
  return true;
}
std::string makeServerId(const Server& s,
                         const std::vector<Server>& existing) {
  std::string base = s.protocol + "-" + s.host;
  for (char& c : base) {
    bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    else if (!ok) c = '-';
  }
  std::random_device rd;
  for (int attempt = 0; attempt < 100; ++attempt) {
    char suffix[16];
    std::snprintf(suffix, sizeof(suffix), "-%08x",
                  static_cast<unsigned>(rd()));
    std::string id = base + suffix;
    bool taken = false;
    for (const Server& e : existing)
      if (e.id == id) taken = true;
    if (!taken) return id;
  }
  return base + "-1";
}
}  // namespace

std::vector<Server> loadServers(const std::string& settingsPath) {
  std::vector<Server> out;
  Settings settings;
  if (!settings.load(settingsPath)) return out;
  std::vector<std::string> ids;
  for (const std::string& key : settings.keys()) {
    if (key.rfind(kServerPrefix, 0) != 0) continue;
    std::string rest = key.substr(std::strlen(kServerPrefix));
    size_t dot = rest.find('.');
    if (dot == std::string::npos) continue;
    std::string id = rest.substr(0, dot);
    if (!validServerId(id)) continue;
    if (std::find(ids.begin(), ids.end(), id) == ids.end())
      ids.push_back(id);
  }
  for (const std::string& id : ids) {
    Server s;
    s.id = id;
    s.protocol = settings.get(serverKey(id, "protocol"));
    s.name = settings.get(serverKey(id, "name"));
    s.host = settings.get(serverKey(id, "host"));
    s.share = settings.get(serverKey(id, "share"));
    s.username = settings.get(serverKey(id, "username"));
    s.password = settings.get(serverKey(id, "password"));
    if (s.protocol != "smb" && s.protocol != "afp") continue;
    if (s.host.empty()) continue;
    if (s.name.empty()) s.name = s.host;
    out.push_back(s);
  }
  return out;
}

Json serversJsonPublic(const std::vector<Server>& servers) {
  Json arr = Json::makeArray();
  for (const Server& s : servers) {
    Json item = Json::makeObject();
    item.set("id", Json::makeString(s.id));
    item.set("protocol", Json::makeString(s.protocol));
    item.set("name", Json::makeString(s.name));
    item.set("host", Json::makeString(s.host));
    item.set("share", Json::makeString(s.share));
    item.set("username", Json::makeString(s.username));
    item.set("hasPassword", Json::makeBool(!s.password.empty()));
    arr.arr.push_back(item);
  }
  Json out = Json::makeObject();
  out.set("ok", Json::makeBool(true));
  out.set("servers", arr);
  return out;
}

bool saveServer(const std::string& settingsPath, Server& server,
                bool passwordProvided, std::string& error) {
  server.protocol = trim(server.protocol);
  server.name = trim(server.name);
  server.host = trim(server.host);
  server.share = trim(server.share);
  server.username = trim(server.username);
  if (server.name.empty()) server.name = server.host;
  if (!validateServer(server, error)) return false;
  std::vector<Server> existing = loadServers(settingsPath);
  // Update in place when the same target is saved again.
  for (const Server& e : existing) {
    if (e.protocol == server.protocol && e.host == server.host &&
        e.share == server.share && e.username == server.username) {
      server.id = e.id;
      if (!passwordProvided) server.password = e.password;
      break;
    }
  }
  if (!validServerId(server.id)) server.id = makeServerId(server, existing);
  Settings settings;
  if (!settings.load(settingsPath)) {
    error = "settings.conf unreadable; server not saved";
    return false;
  }
  settings.set(serverKey(server.id, "protocol"), server.protocol);
  settings.set(serverKey(server.id, "name"), server.name);
  settings.set(serverKey(server.id, "host"), server.host);
  settings.set(serverKey(server.id, "share"), server.share);
  settings.set(serverKey(server.id, "username"), server.username);
  settings.set(serverKey(server.id, "password"), server.password);
  if (!settings.save(settingsPath)) {
    error = "settings.conf write failed; server not saved";
    return false;
  }
  return true;
}

bool deleteServer(const std::string& settingsPath, const std::string& id,
                  std::string& error) {
  if (!validServerId(id)) {
    error = "invalid server id";
    return false;
  }
  Settings settings;
  if (!settings.load(settingsPath)) {
    error = "settings.conf unreadable; server not deleted";
    return false;
  }
  bool found = settings.has(serverKey(id, "protocol"));
  for (const char* field :
       {"protocol", "name", "host", "share", "username", "password"})
    settings.erase(serverKey(id, field));
  if (!found) {
    error = "saved server not found";
    return false;
  }
  if (!settings.save(settingsPath)) {
    error = "settings.conf write failed; server not deleted";
    return false;
  }
  return true;
}

bool findServer(const std::string& settingsPath, const std::string& id,
                Server& out) {
  for (const Server& s : loadServers(settingsPath)) {
    if (s.id == id) {
      out = s;
      return true;
    }
  }
  return false;
}

// ------------------------------------------------------------ parsers
std::vector<Entry> parseSmbShareList(const std::string& text) {
  std::vector<Entry> out;
  bool inTable = false;
  for (const std::string& raw : splitLines(text)) {
    std::string line = trim(raw);
    if (line.empty()) continue;
    // Grepable form (-g): Disk|name|comment
    size_t bar = line.find('|');
    if (bar != std::string::npos) {
      std::string type = line.substr(0, bar);
      size_t bar2 = line.find('|', bar + 1);
      std::string name = line.substr(
          bar + 1, bar2 == std::string::npos ? std::string::npos
                                             : bar2 - bar - 1);
      if (type == "Disk" && !name.empty())
        out.push_back({name, true, 0, 0});
      continue;
    }
    // Plain table: header, dashes, then name / Type / comment.
    if (line.rfind("Sharename", 0) == 0) { inTable = true; continue; }
    if (!inTable) continue;
    if (line[0] == '-') continue;
    if (line.rfind("Server", 0) == 0 || line.rfind("Workgroup", 0) == 0)
      break;
    // Type is a known token; the share name is everything before it
    // (share names may contain spaces).
    for (const char* type : {" Disk ", " IPC ", " Print "}) {
      size_t pos = line.find(type);
      if (pos == std::string::npos) continue;
      if (std::string(type) == " Disk ") {
        std::string name = trim(line.substr(0, pos));
        if (!name.empty()) out.push_back({name, true, 0, 0});
      }
      break;
    }
  }
  return out;
}

std::vector<Entry> parseSmbLs(const std::string& text) {
  std::vector<Entry> out;
  for (const std::string& raw : splitLines(text)) {
    std::string line = trim(raw);
    if (line.empty() || line.find("blocks of size") != std::string::npos)
      continue;
    // Tokenise from the right: name  ATTRS  size  Www Mmm dd hh:mm:ss yyyy
    // The name may contain spaces; attrs may be absent (size only).
    std::vector<std::string> tok;
    std::vector<size_t> tokStart;
    for (size_t i = 0; i < line.size();) {
      while (i < line.size() && line[i] == ' ') ++i;
      if (i >= line.size()) break;
      size_t j = line.find(' ', i);
      tok.push_back(line.substr(i, j == std::string::npos
                                       ? std::string::npos : j - i));
      tokStart.push_back(i);
      i = j == std::string::npos ? line.size() : j;
    }
    if (tok.size() < 7) continue;
    size_t n = tok.size();
    uint64_t year = 0, day = 0, size = 0;
    int month = monthNumber(tok[n - 4]);
    int hh = 0, mm = 0, ss = 0;
    if (!month || !parseUint(tok[n - 1], year) ||
        !parseUint(tok[n - 3], day) ||
        std::sscanf(tok[n - 2].c_str(), "%d:%d:%d", &hh, &mm, &ss) != 3)
      continue;
    // tok[n-6] is size, tok[n-7] may be attributes.
    if (!parseUint(tok[n - 6], size)) continue;
    std::string attrs;
    size_t nameEnd = tokStart[n - 6];
    if (n >= 8) {
      const std::string& cand = tok[n - 7];
      bool attrLike = !cand.empty() &&
          cand.find_first_not_of("DHRSAN") == std::string::npos;
      if (attrLike) {
        attrs = cand;
        nameEnd = tokStart[n - 7];
      }
    }
    std::string name = trim(line.substr(0, nameEnd));
    if (name.empty() || name == "." || name == "..") continue;
    Entry e;
    e.name = name;
    e.directory = attrs.find('D') != std::string::npos;
    e.size = e.directory ? 0 : size;
    e.modified = epochUtc(static_cast<int>(year), month,
                          static_cast<int>(day), hh, mm, ss);
    out.push_back(e);
  }
  return out;
}

std::vector<Entry> parseAfpLs(const std::string& text) {
  std::vector<Entry> out;
  for (const std::string& raw : splitLines(text)) {
    std::string line = trim(raw);
    if (line.empty()) continue;
    // Volume picker (no volume attached): "1. Volume Name" lines.
    // Modelled from the documented picker; unproven on hardware.
    {
      size_t dot = line.find(". ");
      uint64_t num = 0;
      if (dot != std::string::npos && dot <= 3 &&
          parseUint(line.substr(0, dot), num)) {
        std::string name = trim(line.substr(dot + 2));
        if (!name.empty()) out.push_back({name, true, 0, 0});
        continue;
      }
    }
    // -rw-r--r--   6148 2025-07-11 14:09 name with spaces
    if (line.size() < 12 || (line[0] != '-' && line[0] != 'd')) continue;
    std::string perms = line.substr(0, 10);
    if (perms.find_first_not_of("-drwxsStT") != std::string::npos) continue;
    size_t i = 10;
    auto nextToken = [&]() -> std::string {
      while (i < line.size() && line[i] == ' ') ++i;
      size_t j = line.find(' ', i);
      std::string t = line.substr(i, j == std::string::npos
                                         ? std::string::npos : j - i);
      i = j == std::string::npos ? line.size() : j;
      return t;
    };
    uint64_t size = 0;
    if (!parseUint(nextToken(), size)) continue;
    std::string date = nextToken();
    std::string time = nextToken();
    while (i < line.size() && line[i] == ' ') ++i;
    std::string name = line.substr(i);
    int year = 0, month = 0, day = 0, hh = 0, mm = 0;
    if (std::sscanf(date.c_str(), "%d-%d-%d", &year, &month, &day) != 3)
      continue;
    std::sscanf(time.c_str(), "%d:%d", &hh, &mm);
    if (name.empty() || name == "." || name == "..") continue;
    Entry e;
    e.name = name;
    e.directory = line[0] == 'd';
    e.size = e.directory ? 0 : size;
    e.modified = epochUtc(year, month, day, hh, mm, 0);
    out.push_back(e);
  }
  return out;
}

// ------------------------------------------------------------ mDNS discovery
namespace {
uint16_t read16(const std::string& p, size_t off) {
  return static_cast<uint16_t>(
      (static_cast<unsigned char>(p[off]) << 8) |
      static_cast<unsigned char>(p[off + 1]));
}
// Read a (possibly compressed) DNS name. Returns bytes consumed at
// `off`, or 0 on malformed input. Labels are joined with '.';
// escaped dots inside a label become '\.' so instance names with
// dots survive; DNS-SD \032-style escapes are decoded in the first
// label by unescapeInstance().
size_t readDnsName(const std::string& p, size_t off, std::string& name,
                   int depth = 0) {
  name.clear();
  if (depth > 8) return 0;
  size_t pos = off;
  size_t consumed = 0;
  while (true) {
    if (pos >= p.size()) return 0;
    unsigned char len = static_cast<unsigned char>(p[pos]);
    if (len == 0) {
      if (!consumed) consumed = pos - off + 1;
      return consumed;
    }
    if ((len & 0xc0) == 0xc0) {
      if (pos + 1 >= p.size()) return 0;
      size_t target = ((len & 0x3f) << 8) |
                      static_cast<unsigned char>(p[pos + 1]);
      std::string rest;
      if (!readDnsName(p, target, rest, depth + 1)) return 0;
      if (!name.empty() && !rest.empty()) name += ".";
      name += rest;
      if (!consumed) consumed = pos - off + 2;
      return consumed;
    }
    if (len & 0xc0) return 0;
    if (pos + 1 + len > p.size()) return 0;
    std::string label = p.substr(pos + 1, len);
    for (char c : label) {
      if (c == '.') name += "\\.";
      else name += c;
    }
    name += ".";
    pos += 1 + len;
  }
}
std::string firstLabel(const std::string& name) {
  std::string out;
  for (size_t i = 0; i < name.size(); ++i) {
    if (name[i] == '\\' && i + 1 < name.size() && name[i + 1] == '.') {
      out += '.';
      ++i;
    } else if (name[i] == '.') {
      break;
    } else {
      out += name[i];
    }
  }
  // DNS-SD escapes: \032 is a space, \\ a backslash, \. a dot.
  std::string decoded;
  for (size_t i = 0; i < out.size(); ++i) {
    if (out[i] == '\\' && i + 3 < out.size() &&
        out[i + 1] >= '0' && out[i + 1] <= '9' &&
        out[i + 2] >= '0' && out[i + 2] <= '9' &&
        out[i + 3] >= '0' && out[i + 3] <= '9') {
      int v = (out[i + 1] - '0') * 100 + (out[i + 2] - '0') * 10 +
              (out[i + 3] - '0');
      decoded += static_cast<char>(v);
      i += 3;
    } else if (out[i] == '\\' && i + 1 < out.size()) {
      decoded += out[i + 1];
      ++i;
    } else {
      decoded += out[i];
    }
  }
  return decoded;
}
std::string serviceName(const std::string& protocol) {
  return protocol == "afp" ? "_afpovertcp._tcp.local" : "_smb._tcp.local";
}
}  // namespace

std::string buildMdnsQuery(const std::string& name, uint16_t type) {
  std::string q;
  q.append(2, '\0');              // id 0 (mDNS)
  q.append(2, '\0');              // flags: query
  q += static_cast<char>(0); q += static_cast<char>(1);  // qdcount
  q.append(6, '\0');              // an/ns/ar counts
  size_t i = 0;
  while (i < name.size()) {
    size_t dot = name.find('.', i);
    std::string label =
        name.substr(i, dot == std::string::npos ? std::string::npos
                                                : dot - i);
    if (!label.empty()) {
      q += static_cast<char>(label.size());
      q += label;
    }
    if (dot == std::string::npos) break;
    i = dot + 1;
  }
  q += '\0';
  q += static_cast<char>(type >> 8);
  q += static_cast<char>(type & 0xff);
  q += static_cast<char>(0x80);   // unicast-response bit + class IN
  q += static_cast<char>(1);
  return q;
}

void parseMdnsPacket(const std::string& packet, const std::string& protocol,
                     std::vector<Discovered>& out) {
  if (packet.size() < 12) return;
  uint16_t flags = read16(packet, 2);
  if (!(flags & 0x8000)) return;  // responses only
  uint16_t qd = read16(packet, 4);
  uint16_t total = static_cast<uint16_t>(read16(packet, 6) +
                                         read16(packet, 8) +
                                         read16(packet, 10));
  size_t pos = 12;
  std::string name;
  for (uint16_t i = 0; i < qd; ++i) {
    size_t used = readDnsName(packet, pos, name);
    if (!used || pos + used + 4 > packet.size()) return;
    pos += used + 4;
  }
  struct Rec { std::string name; uint16_t type; std::string target;
               int port; std::string address; };
  std::vector<Rec> recs;
  for (uint16_t i = 0; i < total; ++i) {
    size_t used = readDnsName(packet, pos, name);
    if (!used || pos + used + 10 > packet.size()) return;
    pos += used;
    uint16_t type = read16(packet, pos);
    uint16_t rdlen = read16(packet, pos + 8);
    size_t rdata = pos + 10;
    if (rdata + rdlen > packet.size()) return;
    Rec rec{name, type, "", 0, ""};
    if (type == 12) {  // PTR
      readDnsName(packet, rdata, rec.target);
    } else if (type == 33 && rdlen >= 7) {  // SRV
      rec.port = read16(packet, rdata + 4);
      readDnsName(packet, rdata + 6, rec.target);
    } else if (type == 1 && rdlen == 4) {  // A
      char buf[16];
      std::snprintf(buf, sizeof(buf), "%u.%u.%u.%u",
                    static_cast<unsigned char>(packet[rdata]),
                    static_cast<unsigned char>(packet[rdata + 1]),
                    static_cast<unsigned char>(packet[rdata + 2]),
                    static_cast<unsigned char>(packet[rdata + 3]));
      rec.address = buf;
    }
    recs.push_back(rec);
    pos = rdata + rdlen;
  }
  std::string svc = serviceName(protocol);
  auto findOrAdd = [&](const std::string& instance) -> Discovered& {
    std::string label = firstLabel(instance);
    for (Discovered& d : out)
      if (d.protocol == protocol && d.name == label) return d;
    out.push_back({label, "", protocol, 0});
    return out.back();
  };
  for (const Rec& r : recs) {
    if (r.type == 12 && r.name == svc + "." && !r.target.empty())
      findOrAdd(r.target);
  }
  for (const Rec& r : recs) {
    if (r.type != 33) continue;
    // SRV owner is <instance>._smb._tcp.local.
    if (r.name.size() <= svc.size() + 1 ||
        r.name.compare(r.name.size() - svc.size() - 1, svc.size() + 1,
                       svc + ".") != 0)
      continue;
    Discovered& d = findOrAdd(r.name);
    if (!r.target.empty()) d.host = r.target;  // may end with '.'
    if (r.port) d.port = r.port;
  }
  for (const Rec& r : recs) {
    if (r.type != 1 || r.address.empty()) continue;
    for (Discovered& d : out) {
      if (d.protocol == protocol && d.host == r.name)
        d.host = r.address;
    }
  }
  for (Discovered& d : out) {
    if (!d.host.empty() && d.host.back() == '.') d.host.pop_back();
  }
}

std::vector<Discovered> discover(const std::string& protocol,
                                 int timeoutMs) {
  std::vector<Discovered> out;
  if (protocol != "smb" && protocol != "afp") return out;
  int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
  if (fd < 0) return out;
  int ttl = 255;
  ::setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl));
  sockaddr_in dest{};
  dest.sin_family = AF_INET;
  dest.sin_port = htons(5353);
  dest.sin_addr.s_addr = inet_addr("224.0.0.251");
  auto sendQuery = [&](const std::string& name, uint16_t type) {
    std::string q = buildMdnsQuery(name, type);
    ::sendto(fd, q.data(), q.size(), 0,
             reinterpret_cast<sockaddr*>(&dest), sizeof(dest));
  };
  auto collect = [&](int ms) {
    auto deadline = std::chrono::steady_clock::now() +
                    std::chrono::milliseconds(ms);
    while (true) {
      auto now = std::chrono::steady_clock::now();
      if (now >= deadline) break;
      int wait = static_cast<int>(
          std::chrono::duration_cast<std::chrono::milliseconds>(
              deadline - now).count());
      pollfd pfd{fd, POLLIN, 0};
      if (::poll(&pfd, 1, wait) <= 0) break;
      char buf[4096];
      ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
      if (n > 0)
        parseMdnsPacket(std::string(buf, static_cast<size_t>(n)),
                        protocol, out);
    }
  };
  // Phase 1: PTR for the service. Phase 2 (only when instances
  // answered without a usable host): SRV per instance, then A per
  // SRV target. Total stays within timeoutMs (~2 s by default).
  int phase1 = timeoutMs * 3 / 5;
  sendQuery(serviceName(protocol), 12);
  collect(phase1);
  bool needSrv = false;
  for (const Discovered& d : out)
    if (d.host.empty()) needSrv = true;
  if (needSrv) {
    for (const Discovered& d : out) {
      if (d.host.empty())
        sendQuery(d.name + "." + serviceName(protocol), 33);
    }
    collect(timeoutMs / 5);
  }
  bool needA = false;
  for (const Discovered& d : out)
    if (!d.host.empty() &&
        d.host.find_first_not_of("0123456789.") != std::string::npos)
      needA = true;
  if (needA) {
    for (const Discovered& d : out) {
      if (!d.host.empty() &&
          d.host.find_first_not_of("0123456789.") != std::string::npos)
        sendQuery(d.host, 1);
    }
    collect(timeoutMs - phase1 - (needSrv ? timeoutMs / 5 : 0));
  }
  ::close(fd);
  // Only report servers with a host to connect to; a bare instance
  // name with no SRV/A answer is not actionable.
  std::vector<Discovered> usable;
  for (const Discovered& d : out)
    if (!d.host.empty()) usable.push_back(d);
  std::sort(usable.begin(), usable.end(),
            [](const Discovered& a, const Discovered& b) {
              return a.name < b.name;
            });
  return usable;
}

// ------------------------------------------------------------ subprocess
namespace {
struct ProcResult {
  bool started = false;
  bool timedOut = false;
  int exitCode = -1;
  std::string out;
  std::string err;
};
// Run argv directly (no shell). stdinData is written then closed.
// Output capped; on timeout the child is killed. The caller must
// never put a password in argv.
ProcResult runProcess(const std::vector<std::string>& argv,
                      const std::string& stdinData,
                      const std::string& cwd, int timeoutSec,
                      const std::string& modDir = "") {
  ProcResult result;
  int outPipe[2], errPipe[2], inPipe[2];
  if (::pipe(outPipe) || ::pipe(errPipe) || ::pipe(inPipe)) return result;
  pid_t pid = ::fork();
  if (pid < 0) return result;
  if (pid == 0) {
    ::dup2(inPipe[0], 0);
    ::dup2(outPipe[1], 1);
    ::dup2(errPipe[1], 2);
    for (int f : {outPipe[0], outPipe[1], errPipe[0], errPipe[1],
                  inPipe[0], inPipe[1]})
      ::close(f);
    if (!cwd.empty() && ::chdir(cwd.c_str()) != 0) _exit(126);
    if (!modDir.empty()) {
      std::string libDir = modDir + "/bin/lib";
      std::error_code ec;
      if (fs::is_directory(libDir, ec)) {
        const char* prev = ::getenv("LD_LIBRARY_PATH");
        std::string next = (prev && *prev) ? (libDir + ":" + prev) : libDir;
        ::setenv("LD_LIBRARY_PATH", next.c_str(), 1);
      }
    }
    std::vector<char*> args;
    for (const std::string& a : argv)
      args.push_back(const_cast<char*>(a.c_str()));
    args.push_back(nullptr);
    ::execv(args[0], args.data());
    _exit(127);
  }
  result.started = true;
  ::close(outPipe[1]);
  ::close(errPipe[1]);
  ::close(inPipe[0]);
  // Feed stdin (password prompt + commands; always small).
  {
    size_t done = 0;
    while (done < stdinData.size()) {
      ssize_t n = ::write(inPipe[1], stdinData.data() + done,
                          stdinData.size() - done);
      if (n <= 0) break;
      done += static_cast<size_t>(n);
    }
    ::close(inPipe[1]);
  }
  auto deadline = std::chrono::steady_clock::now() +
                  std::chrono::seconds(timeoutSec);
  int fds[2] = {outPipe[0], errPipe[0]};
  bool openFd[2] = {true, true};
  while (openFd[0] || openFd[1]) {
    auto now = std::chrono::steady_clock::now();
    if (now >= deadline) {
      result.timedOut = true;
      ::kill(pid, SIGKILL);
      break;
    }
    int wait = static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - now).count());
    pollfd pfds[2] = {{fds[0], POLLIN, 0}, {fds[1], POLLIN, 0}};
    if (!openFd[0]) pfds[0].fd = -1;
    if (!openFd[1]) pfds[1].fd = -1;
    int ready = ::poll(pfds, 2, wait);
    if (ready < 0 && errno == EINTR) continue;
    if (ready <= 0) continue;
    for (int k = 0; k < 2; ++k) {
      if (!openFd[k] || !(pfds[k].revents & (POLLIN | POLLHUP | POLLERR)))
        continue;
      char buf[8192];
      ssize_t n = ::read(fds[k], buf, sizeof(buf));
      if (n <= 0) {
        ::close(fds[k]);
        openFd[k] = false;
      } else {
        std::string& sink = k == 0 ? result.out : result.err;
        if (sink.size() < 4 * 1024 * 1024)
          sink.append(buf, static_cast<size_t>(n));
      }
    }
  }
  for (int k = 0; k < 2; ++k)
    if (openFd[k]) ::close(fds[k]);
  int status = 0;
  while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  if (WIFEXITED(status)) result.exitCode = WEXITSTATUS(status);
  return result;
}

// Helper lookup: env override, <mod-dir>/bin/, system dirs, PATH.
std::string findBinary(const std::string& modDir, const std::string& name,
                       const char* envVar) {
  auto executable = [](const std::string& p) {
    return !p.empty() && ::access(p.c_str(), X_OK) == 0;
  };
  const char* env = std::getenv(envVar);
  if (env && *env) return executable(env) ? env : "";
  std::vector<std::string> candidates = {
      modDir + "/bin/" + name, "/usr/bin/" + name,
      "/usr/local/bin/" + name, "/bin/" + name};
  const char* pathEnv = std::getenv("PATH");
  if (pathEnv) {
    std::string path = pathEnv;
    size_t i = 0;
    while (i <= path.size()) {
      size_t j = path.find(':', i);
      std::string dir =
          path.substr(i, j == std::string::npos ? std::string::npos
                                                : j - i);
      if (!dir.empty()) candidates.push_back(dir + "/" + name);
      if (j == std::string::npos) break;
      i = j + 1;
    }
  }
  for (const std::string& c : candidates)
    if (executable(c)) return c;
  return "";
}

std::string firstErrorLine(const ProcResult& r, const std::string& fallback) {
  for (const std::string& text : {r.err, r.out}) {
    for (const std::string& raw : splitLines(text)) {
      std::string line = trim(raw);
      if (line.empty()) continue;
      std::string lower = line;
      for (char& c : lower)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      if (lower.find("error") != std::string::npos ||
          lower.find("failed") != std::string::npos ||
          lower.find("denied") != std::string::npos ||
          lower.find("nt_status") != std::string::npos ||
          lower.find("unable") != std::string::npos)
        return line.substr(0, 300);
    }
  }
  return fallback;
}

// ------------------------------------------------------------ SMB
// Temporary smbclient auth file: mode 0600 under the mod folder,
// deleted on destruction. Username may be DOMAIN\user.
struct SmbAuthFile {
  std::string path;
  ~SmbAuthFile() {
    if (!path.empty()) ::unlink(path.c_str());
  }
};
bool makeSmbAuthFile(const std::string& modDir, const Server& server,
                     SmbAuthFile& auth, std::string& error) {
  std::error_code ec;
  fs::create_directories(modDir, ec);
  std::string pattern = modDir + "/.network-auth-XXXXXX";
  std::vector<char> buf(pattern.begin(), pattern.end());
  buf.push_back('\0');
  int fd = ::mkstemp(buf.data());
  if (fd < 0) {
    error = "could not create temporary SMB auth file";
    return false;
  }
  ::fchmod(fd, 0600);
  auth.path = buf.data();
  std::string user = server.username;
  std::string domain;
  size_t slash = user.find('\\');
  if (slash != std::string::npos) {
    domain = user.substr(0, slash);
    user = user.substr(slash + 1);
  }
  std::string body = "username = " + user + "\npassword = " +
                     server.password + "\n";
  if (!domain.empty()) body += "domain = " + domain + "\n";
  size_t done = 0;
  bool ok = true;
  while (done < body.size()) {
    ssize_t n = ::write(fd, body.data() + done, body.size() - done);
    if (n <= 0) { ok = false; break; }
    done += static_cast<size_t>(n);
  }
  ::close(fd);
  if (!ok) error = "could not write temporary SMB auth file";
  return ok;
}
// Quote one argument inside an smbclient -c command string.
std::string smbQuote(const std::string& s) {
  std::string out = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  return out + "\"";
}
ProcResult runSmbclient(const std::string& modDir, const Server& server,
                        const std::vector<std::string>& leadingArgs,
                        const std::vector<std::string>& extraArgs,
                        int timeoutSec, std::string& error) {
  std::string binary = findBinary(modDir, "smbclient", "WINGMAN_SMBCLIENT");
  if (binary.empty()) {
    error = "smbclient binary not packaged";
    return ProcResult{};
  }
  SmbAuthFile auth;
  std::vector<std::string> argv = {binary};
  argv.insert(argv.end(), leadingArgs.begin(), leadingArgs.end());
  if (server.username.empty()) {
    argv.push_back("-N");  // guest / anonymous
  } else {
    if (!makeSmbAuthFile(modDir, server, auth, error))
      return ProcResult{};
    argv.push_back("-A");
    argv.push_back(auth.path);
  }
  argv.insert(argv.end(), extraArgs.begin(), extraArgs.end());
  ProcResult r = runProcess(argv, "", "", timeoutSec, modDir);
  if (r.timedOut)
    error = "smbclient timed out after " + std::to_string(timeoutSec) + "s";
  return r;  // auth file deleted here, before any caller logging
}
bool smbList(const std::string& modDir, const Server& server,
             const std::string& path, std::vector<Entry>& out,
             std::string& error) {
  if (server.share.empty()) {
    // -L takes the host as its argument; auth flags follow.
    ProcResult r = runSmbclient(modDir, server,
                                {"-L", "//" + server.host, "-g"}, {},
                                20, error);
    if (!error.empty()) return false;
    out = parseSmbShareList(r.out);
    if (out.empty() && r.exitCode != 0) {
      error = firstErrorLine(r, "smbclient could not list shares on " +
                                    server.host);
      return false;
    }
    return true;
  }
  std::string command = "ls";
  if (!path.empty()) command = "cd " + smbQuote(path) + "; ls";
  ProcResult r = runSmbclient(
      modDir, server, {"//" + server.host + "/" + server.share},
      {"-c", command}, 20, error);
  if (!error.empty()) return false;
  out = parseSmbLs(r.out);
  if (r.exitCode != 0) {
    error = firstErrorLine(r, "smbclient could not list " + server.share +
                                  (path.empty() ? "" : "/" + path));
    return false;
  }
  return true;
}
bool smbDownload(const std::string& modDir, const Server& server,
                 const std::string& path, const std::string& localPath,
                 std::string& error) {
  if (server.share.empty()) {
    error = "no SMB share selected for this server";
    return false;
  }
  std::string command =
      "get " + smbQuote(path) + " " + smbQuote(localPath);
  ProcResult r = runSmbclient(
      modDir, server, {"//" + server.host + "/" + server.share},
      {"-c", command}, 180, error);
  if (!error.empty()) return false;
  std::error_code ec;
  if (r.exitCode != 0 || !fs::is_regular_file(localPath, ec)) {
    error = firstErrorLine(r, "smbclient could not download " + path);
    return false;
  }
  return true;
}

// ------------------------------------------------------------ AFP
// Netatalk Client afpcmd, separate GPL-2.0 helper process (see
// network.hpp). Interactive FTP-like client driven over stdin:
// the password answers its hidden prompt on stdin and is never in
// argv or the URL. Commands: cd / ls / get / quit.
std::string afpUrlEncode(const std::string& s) {
  std::string out;
  for (unsigned char c : s) {
    bool keep = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == '-' || c == '.' ||
                c == '_' || c == '~';
    if (keep) {
      out += static_cast<char>(c);
    } else {
      char buf[4];
      std::snprintf(buf, sizeof(buf), "%%%02X", c);
      out += buf;
    }
  }
  return out;
}
ProcResult runAfpcmd(const std::string& modDir, const Server& server,
                     const std::string& commands, const std::string& cwd,
                     int timeoutSec, std::string& error) {
  std::string binary = findBinary(modDir, "afpcmd", "WINGMAN_AFPCMD");
  if (binary.empty()) {
    error = "afpcmd binary not packaged";
    return ProcResult{};
  }
  std::string url = "afp://";
  if (!server.username.empty())
    url += afpUrlEncode(server.username) + "@";
  url += server.host;
  if (!server.share.empty()) url += "/" + afpUrlEncode(server.share);
  std::string stdinData;
  if (!server.username.empty()) stdinData += server.password + "\n";
  stdinData += commands;
  ProcResult r = runProcess({binary, url}, stdinData, cwd, timeoutSec, modDir);
  if (r.timedOut)
    error = "afpcmd timed out after " + std::to_string(timeoutSec) + "s";
  return r;
}
bool afpList(const std::string& modDir, const Server& server,
             const std::string& path, std::vector<Entry>& out,
             std::string& error) {
  std::string commands;
  if (!path.empty()) commands += "cd " + path + "\n";
  commands += "ls\nq\nquit\n";
  ProcResult r = runAfpcmd(modDir, server, commands, "", 20, error);
  if (!error.empty()) return false;
  out = parseAfpLs(r.out);
  if (out.empty() && r.exitCode != 0) {
    error = firstErrorLine(r, "afpcmd could not list " +
                                  (server.share.empty()
                                       ? std::string("volumes")
                                       : server.share) +
                                  (path.empty() ? "" : "/" + path));
    return false;
  }
  return true;
}
bool afpDownload(const std::string& modDir, const Server& server,
                 const std::string& path, const std::string& localPath,
                 std::string& error) {
  if (server.share.empty()) {
    error = "no AFP volume selected for this server";
    return false;
  }
  // get drops the file in the working directory under its own
  // name; run inside the temp folder, then rename to localPath.
  std::string tempDir = dirName(localPath);
  std::string commands;
  std::string dir = dirName(path);
  if (!dir.empty()) commands += "cd " + dir + "\n";
  commands += "get " + baseName(path) + "\nquit\n";
  ProcResult r = runAfpcmd(modDir, server, commands, tempDir, 180, error);
  if (!error.empty()) return false;
  std::string fetched = tempDir + "/" + baseName(path);
  std::error_code ec;
  if (!fs::is_regular_file(fetched, ec)) {
    error = firstErrorLine(r, "afpcmd could not download " + path);
    return false;
  }
  if (fetched != localPath) {
    fs::rename(fetched, localPath, ec);
    if (ec) {
      error = "downloaded file could not be moved into place";
      return false;
    }
  }
  return true;
}

std::string makeTempDownloadPath(const std::string& modDir) {
  std::string dir = modDir + "/network-tmp";
  std::error_code ec;
  fs::create_directories(dir, ec);
  std::random_device rd;
  char name[64];
  std::snprintf(name, sizeof(name), "/download-%08x%08x.part",
                static_cast<unsigned>(rd()),
                static_cast<unsigned>(rd()));
  return dir + name;
}
}  // namespace

bool listEntries(const std::string& modDir, const Server& server,
                 const std::string& path, std::vector<Entry>& out,
                 std::string& error) {
  std::string rel;
  if (!normaliseRemotePath(path, rel, error)) return false;
  bool ok = server.protocol == "afp"
                ? afpList(modDir, server, rel, out, error)
                : smbList(modDir, server, rel, out, error);
  if (ok) {
    std::sort(out.begin(), out.end(),
              [](const Entry& a, const Entry& b) {
                if (a.directory != b.directory) return a.directory;
                return a.name < b.name;
              });
  }
  return ok;
}

bool downloadToTemp(const std::string& modDir, const Server& server,
                    const std::string& path, std::string& localPathOut,
                    std::string& error) {
  std::string rel;
  if (!normaliseRemotePath(path, rel, error)) return false;
  if (rel.empty()) {
    error = "path is required";
    return false;
  }
  localPathOut = makeTempDownloadPath(modDir);
  bool ok = server.protocol == "afp"
                ? afpDownload(modDir, server, rel, localPathOut, error)
                : smbDownload(modDir, server, rel, localPathOut, error);
  if (!ok) {
    std::error_code ec;
    fs::remove(localPathOut, ec);
    localPathOut.clear();
  }
  return ok;
}

Json copyToCard(const PathGuard& guard, Logger* logger,
                const Server& server, const std::string& path,
                const std::string& destRel, bool overwrite) {
  auto fail = [](const std::string& message, const std::string& code = "") {
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString(message));
    if (!code.empty()) out.set("code", Json::makeString(code));
    return out;
  };
  std::string rel;
  std::string error;
  if (!normaliseRemotePath(path, rel, error) || rel.empty())
    return fail(error.empty() ? "path is required" : error);
  auto normDest = guard.normaliseRelative(destRel);
  if (!normDest || normDest->empty())
    return fail("destination refused: not a card-relative path");
  const std::string& dest = *normDest;
  std::string firstSeg = dest.substr(0, dest.find('/'));
  if (firstSeg == "autorun" || firstSeg == "autorun.sh" ||
      firstSeg == "System" || firstSeg == "system" ||
      firstSeg == "Factory" || (!firstSeg.empty() && firstSeg[0] == '.'))
    return fail("destination refused: autorun/system/hidden paths are "
                "protected");
  if (dest == guard.modRel() ||
      dest.rfind(guard.modRel() + "/", 0) == 0)
    return fail("destination refused: the WingmanQOL mod folder is "
                "protected");
  auto destAbs = guard.resolveRead(dest);
  if (!destAbs)
    return fail("destination refused: outside the card root");
  std::error_code ec;
  if (fs::is_directory(*destAbs, ec))
    return fail("destination is a folder; give a file path");
  bool exists = fs::exists(*destAbs, ec);
  if (exists && !overwrite)
    return fail("exists: destination already exists; confirm overwrite",
                "exists");
  std::string tempPath;
  if (!downloadToTemp(guard.modDir(), server, rel, tempPath, error))
    return fail(error);
  if (exists) {
    SafetyNet safety(guard, logger);
    if (!safety.snapshotBeforeRiskyWrite(*destAbs, "network-copy-overwrite")) {
      fs::remove(tempPath, ec);
      return fail("snapshot before overwrite failed; copy aborted");
    }
  }
  fs::create_directories(fs::path(*destAbs).parent_path(), ec);
  fs::rename(tempPath, *destAbs, ec);
  if (ec) {
    // Cross-device or racing destination: copy bytes instead.
    ec.clear();
    fs::copy_file(tempPath, *destAbs,
                  fs::copy_options::overwrite_existing, ec);
    fs::remove(tempPath, ec);
    if (ec) return fail("copy to card failed: " + ec.message());
  }
  if (logger)
    logger->info("network copy " + server.protocol + "://" + server.host +
                 "/" + server.share + "/" + rel + " -> " + dest);
  Json out = Json::makeObject();
  out.set("ok", Json::makeBool(true));
  out.set("path", Json::makeString(dest));
  out.set("bytes", Json::makeNumber(
                       static_cast<double>(fs::file_size(*destAbs, ec))));
  out.set("modified", Json::makeNumber(
                          static_cast<double>(fileModifiedEpoch(*destAbs))));
  return out;
}

}  // namespace network
}  // namespace wingman
