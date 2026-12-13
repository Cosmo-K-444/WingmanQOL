// WingmanQOL on-unit HTTP/WebSocket service.
// POSIX sockets only, no external dependencies. No auth: reachable
// only via the USB network link (192.168.155.1); anyone with USB
// access to the unit can use the API. Writes pass the path guard:
// WingmanQOL/ folder and .wmqol sidecars only.
#include "wingman/wingman.hpp"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <thread>

namespace fs = std::filesystem;
namespace wingman {
namespace {

std::string httpResponse(int status, const std::string& contentType,
                         const std::string& body,
                         const std::string& extraHeaders = "",
                         long contentLengthOverride = -1) {
  const char* text = status == 200 ? "OK" : status == 400 ? "Bad Request"
                     : status == 403 ? "Forbidden"
                     : status == 404 ? "Not Found" : status == 405 ? "Method Not Allowed"
                                     : "Error";
  return "HTTP/1.1 " + std::to_string(status) + " " + text +
         "\r\nContent-Type: " + contentType +
         "\r\nContent-Length: " +
         std::to_string(contentLengthOverride >= 0
                            ? static_cast<size_t>(contentLengthOverride)
                            : body.size()) +
         "\r\nCache-Control: no-store\r\nConnection: close\r\n" + extraHeaders +
         "\r\n" + body;
}
std::string jsonResponse(int status, const Json& j) {
  return httpResponse(status, "application/json", jsonSerialize(j));
}
Json errorJson(const std::string& message) {
  Json j = Json::makeObject();
  j.set("ok", Json::makeBool(false));
  j.set("error", Json::makeString(message));
  return j;
}
std::string toLower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return std::tolower(c); });
  return s;
}
bool sendAll(int fd, const std::string& data) {
  size_t sent = 0;
  while (sent < data.size()) {
    ssize_t n = ::send(fd, data.data() + sent, data.size() - sent, 0);
    if (n <= 0) return false;
    sent += static_cast<size_t>(n);
  }
  return true;
}
std::string wsTextFrame(const std::string& payload) {
  std::string frame;
  frame += static_cast<char>(0x81);  // FIN + text
  if (payload.size() < 126) {
    frame += static_cast<char>(payload.size());
  } else if (payload.size() < 65536) {
    frame += static_cast<char>(126);
    frame += static_cast<char>((payload.size() >> 8) & 0xff);
    frame += static_cast<char>(payload.size() & 0xff);
  } else {
    frame += static_cast<char>(127);
    for (int i = 7; i >= 0; --i)
      frame += static_cast<char>((payload.size() >> (i * 8)) & 0xff);
  }
  frame += payload;
  return frame;
}
}  // namespace

Service::Service(ServiceConfig config, Logger* logger)
    : config_(std::move(config)), logger_(logger), guard_(config_.cardRoot) {
  // Unit-side MIDI to stock's own input (pads/transport/sequence).
  // WINGMAN_MIDI=off disables; otherwise the ALSA backend reports
  // unavailable honestly when no stock port is found.
  const char* midiEnv = std::getenv("WINGMAN_MIDI");
  if (!midiEnv || std::string(midiEnv) != "off")
    state_.setMidiBackend(makeAlsaMidiBackend(logger_));
  // Restore/persist the user-confirmed stock MIDI settings checklist
  // in WingmanQOL/settings.conf (unknown keys preserved).
  {
    Settings settings;
    std::string path = guard_.modDir() + "/settings.conf";
    settings.load(path);
    state_.setMidiConfirmed(settings.getBool("midi.confirm.portUsb"),
                            settings.getBool("midi.confirm.padMidiIn"),
                            settings.getBool("midi.confirm.syncIn"),
                            settings.getBool("midi.confirm.programChange"));
    state_.onMidiSettingsChanged = [this, path]() {
      bool a, b, c, d;
      state_.midiConfirmed(a, b, c, d);
      Settings out;
      out.load(path);
      out.setBool("midi.confirm.portUsb", a);
      out.setBool("midi.confirm.padMidiIn", b);
      out.setBool("midi.confirm.syncIn", c);
      out.setBool("midi.confirm.programChange", d);
      out.save(path);
    };
  }
}

std::string Service::route(const std::string& method, const std::string& path,
                           const std::map<std::string, std::string>& query,
                           const std::map<std::string, std::string>& headers,
                           const std::string& body, bool* upgrade, std::string* wsKey) {
  if (upgrade) *upgrade = false;
  // Companion static page: page/assets only, no data.
  if ((method == "GET" || method == "HEAD") && path.rfind("/api/", 0) != 0) {
    std::string rel = (path == "/" || path.empty()) ? "index.html" : path.substr(1);
    if (rel.find("..") == std::string::npos) {
      auto abs = guard_.resolveRead("WingmanQOL/companion/" + rel);
      std::string data;
      if (abs && readFile(*abs, data)) {
        std::string type = "text/html";
        if (rel.size() > 3 && rel.substr(rel.size()-3) == ".js") type = "text/javascript";
        else if (rel.size() > 4 && rel.substr(rel.size()-4) == ".css") type = "text/css";
        else if (rel.size() > 4 && rel.substr(rel.size()-4) == ".svg") type = "image/svg+xml";
        return httpResponse(200, type, method == "HEAD" ? "" : data);
      }
    }
    return jsonResponse(404, errorJson("companion file not found"));
  }
  if (path == "/api/state" && method == "GET") {
    state_.setConnected(true);
    return jsonResponse(200, state_.toJson());
  }
  if (path == "/api/page" && method == "GET") {
    Json state = state_.toJson();
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("companionPage", *state.find("companionPage"));
    out.set("mpcPage", *state.find("mpcPage"));
    out.set("page", *state.find("page"));
    return jsonResponse(200, out);
  }
  if (path == "/api/page" && method == "POST") {
    Json cmd;
    std::string err;
    if (!jsonParse(body, cmd, &err) || !cmd.isObject())
      return jsonResponse(400, errorJson("bad page JSON: " + err));
    // Origin decides direction: companion sidebar selection, or a
    // page change reported from the unit (companion follows). Both
    // update the shared model; unit-screen sync stays applied:false
    // until the dispatch/input hooks are pinned on hardware.
    std::string origin = cmd.getString("origin", "companion");
    Json command = Json::makeObject();
    command.set("command", Json::makeString(
        origin == "mpc" || origin == "unit" ? "set_mpc_page"
                                            : "set_companion_page"));
    command.set("page", Json::makeString(cmd.getString("page", "")));
    command.set("origin", Json::makeString(origin));
    Json resp = state_.applyCommand(command, logger_);
    broadcastState();  // page change pushed to event subscribers
    return jsonResponse(resp.getBool("ok", false) ? 200 : 400, resp);
  }
  if (path == "/api/mcp/status" && method == "GET") {
    // What the unit can honestly report: this service is reachable.
    // The MCP server runs on the computer, so whether an MCP client
    // is connected there is not determinable from the unit.
    std::string host = "192.168.155.1:7411";
    auto hostIt = headers.find("host");
    if (hostIt != headers.end() && !hostIt->second.empty())
      host = hostIt->second;
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("serviceReachable", Json::makeBool(true));
    out.set("unitAddress", Json::makeString("http://" + host));
    out.set("mcpClientConnected", Json::null());
    out.set("mcpClientStatus", Json::makeString(
        "unknown from unit: the MCP server runs on the computer; "
        "check the client there (Settings page probes the local "
        "MCP HTTP endpoint when available)"));
    {
      std::lock_guard<std::mutex> lock(clientsMutex_);
      out.set("companionEventClients",
              Json::makeNumber(static_cast<double>(wsClients_.size())));
    }
    out.set("installerDownload",
            Json::makeString("/api/mcp-pc/wingman-mcp-pc.zip"));
    Json files = Json::makeArray();
    for (const char* f : {"wingman-mcp-pc.zip", "install-mcp-pc.ps1",
                          "uninstall-mcp-pc.ps1", "README.md"})
      files.arr.push_back(Json::makeString(
          std::string("/api/mcp-pc/") + f));
    out.set("installerFiles", files);
    out.set("note", Json::makeString(
        "Download the zip, unzip it, and run the guided installer "
        "yourself; nothing installs silently."));
    return jsonResponse(200, out);
  }
  if (path.rfind("/api/mcp-pc/", 0) == 0 &&
      (method == "GET" || method == "HEAD")) {
    // MCP-on-PC installer package served by the unit (packaged under
    // WingmanQOL/mcp-pc/ on the card). Basename whitelist only.
    std::string file = path.substr(std::string("/api/mcp-pc/").size());
    static const char* kAllowed[] = {"wingman-mcp-pc.zip",
                                     "install-mcp-pc.ps1",
                                     "uninstall-mcp-pc.ps1", "README.md"};
    bool allowed = false;
    for (const char* f : kAllowed)
      if (file == f) allowed = true;
    if (!allowed)
      return jsonResponse(404, errorJson("installer file not found"));
    auto abs = guard_.resolveRead("WingmanQOL/mcp-pc/" + file);
    std::string data;
    if (!abs || !readFile(*abs, data))
      return jsonResponse(
          404, errorJson("installer package not on this card; "
                         "repackage the card to include it"));
    std::string type = "application/octet-stream";
    if (file.size() > 4 && file.substr(file.size() - 4) == ".zip")
      type = "application/zip";
    else if (file.size() > 3 && file.substr(file.size() - 3) == ".md")
      type = "text/markdown";
    else if (file.size() > 4 && file.substr(file.size() - 4) == ".ps1")
      type = "text/plain";
    return httpResponse(200, type, method == "HEAD" ? "" : data,
                        "Content-Disposition: attachment; filename=\"" +
                            file + "\"\r\n",
                        static_cast<long>(data.size()));
  }
  if (path == "/api/command" && method == "POST") {
    Json cmd;
    std::string err;
    if (!jsonParse(body, cmd, &err) || !cmd.isObject())
      return jsonResponse(400, errorJson("bad command JSON: " + err));
    Json resp = state_.applyCommand(cmd, logger_);
    broadcastState();
    return jsonResponse(resp.getBool("ok", false) ? 200 : 400, resp);
  }
  if (path == "/api/files" && method == "GET") {
    std::string rel = query.count("path") ? query.at("path") : "";
    auto abs = guard_.resolveRead(rel);
    if (!abs) return jsonResponse(403, errorJson("path refused"));
    std::error_code ec;
    if (!fs::exists(*abs)) return jsonResponse(404, errorJson("not found"));
    Json out = Json::makeObject();
    out.set("path", Json::makeString(rel));
    Json entries = Json::makeArray();
    if (fs::is_directory(*abs)) {
      for (auto& e : fs::directory_iterator(*abs, ec)) {
        Json item = Json::makeObject();
        item.set("name", Json::makeString(e.path().filename().string()));
        item.set("directory", Json::makeBool(e.is_directory(ec)));
        item.set("size", Json::makeNumber(
            e.is_regular_file(ec) ? static_cast<double>(e.file_size(ec)) : 0));
        entries.arr.push_back(item);
      }
      std::sort(entries.arr.begin(), entries.arr.end(),
                [](const Json& a, const Json& b) {
                  return a.getString("name") < b.getString("name");
                });
    }
    out.set("entries", entries);
    return jsonResponse(200, out);
  }
  if (path == "/api/files/download" && method == "GET") {
    std::string rel = query.count("path") ? query.at("path") : "";
    auto abs = guard_.resolveRead(rel);
    if (!abs) return jsonResponse(403, errorJson("path refused"));
    std::string data;
    if (!readFile(*abs, data)) return jsonResponse(404, errorJson("not found"));
    return httpResponse(200, "application/octet-stream", data);
  }
  if (path == "/api/files/upload" && method == "POST") {
    std::string rel = query.count("path") ? query.at("path") : "";
    auto abs = guard_.resolveWrite(rel);
    if (!abs)
      return jsonResponse(403, errorJson(
          "write refused: only WingmanQOL/ and .wmqol sidecars are writable"));
    SafetyNet safety(guard_, logger_);
    std::error_code ec;
    if (fs::exists(*abs) && !safety.snapshotBeforeRiskyWrite(*abs, "upload-overwrite"))
      return jsonResponse(500, errorJson("snapshot before overwrite failed; upload aborted"));
    if (!writeFileAtomic(*abs, body))
      return jsonResponse(500, errorJson("write failed"));
    if (logger_) logger_->info("upload wrote " + rel + " (" + std::to_string(body.size()) + " bytes)");
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("path", Json::makeString(rel));
    out.set("bytes", Json::makeNumber(static_cast<double>(body.size())));
    return jsonResponse(200, out);
  }
  if (path == "/api/screenshot" && (method == "GET" || method == "HEAD")) {
    // Placeholder frame until the framebuffer source is pinned with
    // hardware evidence. Clearly labelled, never mistaken for the unit.
    std::string svg =
        "<svg xmlns='http://www.w3.org/2000/svg' width='320' height='240'>"
        "<rect width='320' height='240' fill='#222'/>"
        "<text x='160' y='110' fill='#fff' font-family='sans-serif' "
        "font-size='16' text-anchor='middle'>WingmanQOL placeholder</text>"
        "<text x='160' y='135' fill='#aaa' font-family='sans-serif' "
        "font-size='12' text-anchor='middle'>screen source not pinned yet</text>"
        "</svg>";
    return httpResponse(200, "image/svg+xml", svg,
                        "X-Wingman-Placeholder: true\r\n");
  }
  if (path == "/api/events" && method == "GET") {
    auto keyIt = headers.find("sec-websocket-key");
    if (keyIt == headers.end())
      return jsonResponse(400, errorJson("websocket upgrade required"));
    if (upgrade) *upgrade = true;
    if (wsKey) *wsKey = keyIt->second;
    return "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n"
           "Connection: Upgrade\r\nSec-WebSocket-Accept: " +
           webSocketAcceptKey(keyIt->second) + "\r\n\r\n";
  }
  if (path.rfind("/api/", 0) == 0) return jsonResponse(404, errorJson("unknown route"));
  return jsonResponse(404, errorJson("not found"));
}

std::string Service::handleRequest(const std::string& raw, bool* upgrade,
                                   std::string* wsKey) {
  size_t headerEnd = raw.find("\r\n\r\n");
  if (headerEnd == std::string::npos)
    return jsonResponse(400, errorJson("malformed request"));
  std::string head = raw.substr(0, headerEnd);
  std::string body = raw.substr(headerEnd + 4);
  size_t lineEnd = head.find("\r\n");
  std::string requestLine = head.substr(0, lineEnd);
  std::string method, target;
  {
    size_t sp1 = requestLine.find(' ');
    size_t sp2 = requestLine.find(' ', sp1 + 1);
    if (sp1 == std::string::npos || sp2 == std::string::npos)
      return jsonResponse(400, errorJson("malformed request line"));
    method = requestLine.substr(0, sp1);
    target = requestLine.substr(sp1 + 1, sp2 - sp1 - 1);
  }
  std::map<std::string, std::string> headers;
  size_t pos = lineEnd + 2;
  while (pos < head.size()) {
    size_t eol = head.find("\r\n", pos);
    std::string line = head.substr(pos, eol == std::string::npos ? std::string::npos : eol - pos);
    size_t colon = line.find(':');
    if (colon != std::string::npos)
      headers[toLower(trim(line.substr(0, colon)))] = trim(line.substr(colon + 1));
    if (eol == std::string::npos) break;
    pos = eol + 2;
  }
  std::string path = target;
  std::map<std::string, std::string> query;
  size_t q = target.find('?');
  if (q != std::string::npos) {
    path = target.substr(0, q);
    query = parseQuery(target.substr(q + 1));
  }
  return route(method, urlDecode(path), query, headers, body, upgrade, wsKey);
}

void Service::broadcastState() {
  Json event = Json::makeObject();
  event.set("type", Json::makeString("state"));
  event.set("state", state_.toJson());
  std::string frame = wsTextFrame(jsonSerialize(event));
  std::lock_guard<std::mutex> lock(clientsMutex_);
  std::vector<int> alive;
  for (int fd : wsClients_) {
    if (sendAll(fd, frame)) alive.push_back(fd);
    else ::close(fd);
  }
  wsClients_ = alive;
}

bool Service::start() {
  listenFd_ = ::socket(AF_INET, SOCK_STREAM, 0);
  if (listenFd_ < 0) return false;
  int yes = 1;
  ::setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(static_cast<uint16_t>(config_.port));
  if (::inet_pton(AF_INET, config_.bindAddress.c_str(), &addr.sin_addr) != 1) {
    ::close(listenFd_); listenFd_ = -1; return false;
  }
  if (::bind(listenFd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
      ::listen(listenFd_, 16) != 0) {
    ::close(listenFd_); listenFd_ = -1; return false;
  }
  sockaddr_in bound{};
  socklen_t len = sizeof(bound);
  ::getsockname(listenFd_, reinterpret_cast<sockaddr*>(&bound), &len);
  boundPort_ = ntohs(bound.sin_port);
  running_ = true;
  auto* t = new std::thread([this] { serveLoop(); });
  threadImpl_ = t;
  if (logger_)
    logger_->info("service listening on " + config_.bindAddress + ":" +
                  std::to_string(boundPort_));
  return true;
}

void Service::serveLoop() {
  while (running_) {
    int fd = ::accept(listenFd_, nullptr, nullptr);
    if (fd < 0) break;
    std::thread([this, fd] {
      std::string raw;
      char buf[16384];
      size_t contentLength = 0;
      bool headersDone = false;
      while (true) {
        ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) break;
        raw.append(buf, static_cast<size_t>(n));
        if (!headersDone) {
          size_t he = raw.find("\r\n\r\n");
          if (he != std::string::npos) {
            headersDone = true;
            std::string head = toLower(raw.substr(0, he));
            size_t cl = head.find("content-length:");
            if (cl != std::string::npos)
              contentLength = static_cast<size_t>(std::stoul(head.substr(cl + 15)));
            if (raw.size() - (he + 4) >= contentLength) break;
          }
        } else {
          size_t he = raw.find("\r\n\r\n");
          if (raw.size() - (he + 4) >= contentLength) break;
        }
        if (raw.size() > 64 * 1024 * 1024) break;  // upload ceiling
      }
      bool upgrade = false;
      std::string wsKey;
      std::string response = handleRequest(raw, &upgrade, &wsKey);
      sendAll(fd, response);
      if (upgrade) {
        {
          std::lock_guard<std::mutex> lock(clientsMutex_);
          wsClients_.push_back(fd);
        }
        state_.setConnected(true);
        broadcastState();
        // Hold the socket: answer pings, drop on close/error.
        char frame[4096];
        while (running_) {
          ssize_t n = ::recv(fd, frame, sizeof(frame), 0);
          if (n <= 0) break;
          unsigned opcode = static_cast<unsigned char>(frame[0]) & 0x0f;
          if (opcode == 0x8) break;          // close
          if (opcode == 0x9) {               // ping -> pong
            std::string pong;
            pong += static_cast<char>(0x8a);
            pong += static_cast<char>(0);
            if (!sendAll(fd, pong)) break;
          }
        }
        std::lock_guard<std::mutex> lock(clientsMutex_);
        wsClients_.erase(std::remove(wsClients_.begin(), wsClients_.end(), fd),
                         wsClients_.end());
      }
      ::close(fd);
    }).detach();
  }
}

void Service::stop() {
  if (!running_.exchange(false)) return;
  if (listenFd_ >= 0) { ::shutdown(listenFd_, SHUT_RDWR); ::close(listenFd_); listenFd_ = -1; }
  {
    std::lock_guard<std::mutex> lock(clientsMutex_);
    for (int fd : wsClients_) ::close(fd);
    wsClients_.clear();
  }
  if (threadImpl_) {
    auto* t = static_cast<std::thread*>(threadImpl_);
    t->join();
    delete t;
    threadImpl_ = nullptr;
  }
}

}  // namespace wingman
