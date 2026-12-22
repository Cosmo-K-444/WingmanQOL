// WingmanQOL 0.3.59: network file browsing (SMB + AFP), read-only.
//
// Saved servers live in the card settings file
// (<mod-dir>/settings.conf) as network.server.<id>.* keys. The
// password exists only there: it is never returned by any API,
// never logged, and never placed in a subprocess argument list.
//
// SMB runs the Samba `smbclient` program as a subprocess (no
// libsmbclient headers/library in the VM or the aarch64 cross
// toolchain, and none is linked). Credentials go in a temporary
// auth file (mode 0600, deleted after every run). When no
// smbclient binary is packaged on the unit, calls fail with the
// plain error "smbclient binary not packaged" -- never fake data.
//
// AFP runs the Netatalk Client `afpcmd` program as a separate
// subprocess. Netatalk Client is GPL-2.0; WingmanQOL is planned
// GPL-3.0. GPL-2.0-only code must not be linked into a GPL-3.0
// program, so afpcmd stays a separate helper process that this
// service only execs and reads text from (mere aggregation /
// separate program), and no Netatalk code is copied or linked.
// The password is fed on afpcmd's stdin password prompt, never in
// the AFP URL argument. When no afpcmd binary is packaged, calls
// fail with "afpcmd binary not packaged".
//
// Both helpers are looked up in <mod-dir>/bin/, then /usr/bin and
// /usr/local/bin, then PATH. WINGMAN_SMBCLIENT / WINGMAN_AFPCMD
// environment variables override the path (host tests use fakes).
//
// Discovery is a minimal mDNS/DNS-SD query (_smb._tcp /
// _afpovertcp._tcp) over UDP multicast 224.0.0.251:5353 with the
// unicast-response bit, bounded to about 2 seconds. Manual server
// entry always works whether discovery finds anything or not.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "wingman/wingman.hpp"

namespace wingman {
namespace network {

struct Server {
  std::string id;
  std::string protocol;  // "smb" | "afp"
  std::string name;
  std::string host;
  std::string share;     // SMB share / AFP volume; empty = list shares
  std::string username;  // empty = guest
  std::string password;  // settings file only; never serialised out
};

struct Entry {
  std::string name;
  bool directory = false;
  uint64_t size = 0;
  int64_t modified = 0;  // epoch seconds; 0 = unknown
};

struct Discovered {
  std::string name;
  std::string host;
  std::string protocol;
  int port = 0;
};

// Shared entry shape for card/internal/network listings.
Json entryJson(const std::string& name, bool directory, uint64_t size,
               int64_t modified);
Json entriesJson(const std::vector<Entry>& entries);
// Local file modified time as epoch seconds (0 when unreadable).
int64_t fileModifiedEpoch(const std::string& absPath);

// ---- saved servers (settings file) ----
// Empty/missing settings file = no saved servers.
std::vector<Server> loadServers(const std::string& settingsPath);
// Public shape: {servers:[{id,protocol,name,host,share,username,
// hasPassword}]}. Never contains a password.
Json serversJsonPublic(const std::vector<Server>& servers);
// Validate + save. Assigns an id when empty; a POST matching an
// existing protocol+host+share+username updates that server and
// keeps its id. When passwordProvided is false an existing
// password is kept; when true the given password replaces it
// (empty clears). On success server holds the stored record.
bool saveServer(const std::string& settingsPath, Server& server,
                bool passwordProvided, std::string& error);
bool deleteServer(const std::string& settingsPath, const std::string& id,
                  std::string& error);
bool findServer(const std::string& settingsPath, const std::string& id,
                Server& out);

// ---- pure parsers (host-tested) ----
// smbclient -g -L output ("Disk|name|comment") and the plain
// Sharename/Type/Comment table. Disk shares only, as directories.
std::vector<Entry> parseSmbShareList(const std::string& text);
// smbclient `ls` output lines: name, DOS attributes, size, date.
std::vector<Entry> parseSmbLs(const std::string& text);
// afpcmd `ls` output lines: "-rw-r--r-- size YYYY-MM-DD HH:MM name"
// (and the numbered volume picker when no volume is attached).
std::vector<Entry> parseAfpLs(const std::string& text);
// One mDNS response packet -> discovered servers for protocol.
// Handles PTR/SRV/A with name compression; ignores other types.
void parseMdnsPacket(const std::string& packet, const std::string& protocol,
                     std::vector<Discovered>& out);
// mDNS query packet for a DNS name + record type (PTR=12, SRV=33,
// A=1), unicast-response bit set.
std::string buildMdnsQuery(const std::string& name, uint16_t type);

// ---- live operations (subprocess / UDP; bounded timeouts) ----
// About 2 s total. Empty result is a normal outcome (no servers
// answered); manual entry is unaffected.
std::vector<Discovered> discover(const std::string& protocol,
                                 int timeoutMs = 2000);
// List one folder (path "" = share root, or share list when the
// saved server has no share/volume). Read-only. Subprocess
// timeout 20 s.
bool listEntries(const std::string& modDir, const Server& server,
                 const std::string& path, std::vector<Entry>& out,
                 std::string& error);
// Download one file to a fresh temp file under <mod-dir>/
// network-tmp/. Caller owns localPathOut and must delete it.
// Subprocess timeout 180 s.
bool downloadToTemp(const std::string& modDir, const Server& server,
                    const std::string& path, std::string& localPathOut,
                    std::string& error);
// Copy one remote file onto the card. Read-only on the server;
// the destination must be inside the card root and outside
// autorun/system/hidden/mod-folder paths. Existing destination
// with overwrite=false fails before contacting the server with
// error "exists: ..." (code "exists" in the JSON). Overwrite
// snapshots the old file first (SafetyNet) and aborts if the
// snapshot fails.
Json copyToCard(const PathGuard& guard, Logger* logger,
                const Server& server, const std::string& path,
                const std::string& destRel, bool overwrite);

}  // namespace network
}  // namespace wingman
