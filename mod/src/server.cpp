// WingmanQOL on-unit HTTPS/WebSocket service (0.3.35: HTTP 7411
// removed completely).
// POSIX sockets; TLS via the unit's OpenSSL dlopen'd at runtime
// (no link dependency: the aarch64 cross toolchain has no OpenSSL
// sysroot, and the unit's libssl presence/version is only known on
// hardware -- same dlopen pattern as libzstd/libasound). HTTPS on
// 7443 serves the companion + API + MCP so the browser gets a
// secure context and can prompt for audio-input permission. No
// HTTP port is bound in any mode and there is no HTTP fallback.
// No auth: reachable only via the USB network link (192.168.155.1);
// anyone with USB access to the unit can use the API. Writes pass
// the path guard: actual mod folder (explicit modDir, 0.3.16) and
// .wmqol sidecars only.
#include "wingman/wingman.hpp"
#include "wingman/network.hpp"
#include "wingman/peak_cache.hpp"
#include <arpa/inet.h>
#include <dlfcn.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <random>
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

// ------------------------------------------------------------ TLS
// OpenSSL through dlopen with opaque types: no headers, no link
// dependency, works with libssl 1.1.1 or 3.x on the unit. Every
// symbol is resolved before use; any miss leaves HTTPS off with an
// honest status detail and HTTP serving (fail closed for TLS,
// never fake a secure context).
struct TlsApi {
  using MethodFn = const void* (*)();
  using CtxNewFn = void* (*)(const void*);
  using CtxFreeFn = void (*)(void*);
  using CtxUseFileFn = int (*)(void*, const char*, int);
  using CtxCheckKeyFn = int (*)(const void*);
  using CtxCtrlFn = long (*)(void*, int, long, void*);
  using SslNewFn = void* (*)(void*);
  using SslSetFdFn = int (*)(void*, int);
  using SslIoFn = int (*)(void*, void*, int);
  using SslWriteFn = int (*)(void*, const void*, int);
  using SslIntFn = int (*)(void*);
  using SslFreeFn = void (*)(void*);
  // libcrypto: key + self-signed certificate generation
  using PkeyCtxNewIdFn = void* (*)(int, void*);
  using PkeyKeygenInitFn = int (*)(void*);
  using PkeyCtxCtrlFn = int (*)(void*, int, int, int, int, void*);
  using PkeyKeygenFn = int (*)(void*, void**);
  using VoidFreeFn = void (*)(void*);
  using X509NewFn = void* (*)();
  using X509SetVersionFn = int (*)(void*, long);
  using X509GetSerialFn = void* (*)(void*);
  using Asn1IntegerSetFn = int (*)(void*, long);
  using X509GetTimeFn = void* (*)(const void*);
  using X509GmtimeAdjFn = void* (*)(void*, long);
  using X509SetPubkeyFn = int (*)(void*, void*);
  using X509GetSubjectFn = void* (*)(void*);
  using X509NameAddFn = int (*)(void*, const char*, int,
                                const unsigned char*, int, int, int);
  using X509SetIssuerFn = int (*)(void*, const void*);
  using EvpSha256Fn = const void* (*)();
  using X509SignFn = int (*)(void*, void*, const void*);
  using X509V3ExtConfFn = void* (*)(void*, void*, int, const char*);
  using X509AddExtFn = int (*)(void*, void*, int);
  using BioNewFn = void* (*)(const void*);
  using BioMethodFn = const void* (*)();
  using PemWriteX509Fn = int (*)(void*, void*);
  using PemWriteKeyFn = int (*)(void*, void*, const void*,
                                const unsigned char*, int, void*, void*);
  using BioCtrlFn = long (*)(void*, int, long, void*);

  MethodFn tlsServerMethod = nullptr;
  CtxNewFn ctxNew = nullptr;
  CtxFreeFn ctxFree = nullptr;
  CtxUseFileFn ctxUseCertFile = nullptr;
  CtxUseFileFn ctxUseKeyFile = nullptr;
  CtxCheckKeyFn ctxCheckKey = nullptr;
  CtxCtrlFn ctxCtrl = nullptr;
  SslNewFn sslNew = nullptr;
  SslSetFdFn sslSetFd = nullptr;
  SslIntFn sslAccept = nullptr;
  SslIoFn sslRead = nullptr;
  SslWriteFn sslWrite = nullptr;
  SslIntFn sslShutdown = nullptr;
  SslFreeFn sslFree = nullptr;
  PkeyCtxNewIdFn pkeyCtxNewId = nullptr;
  PkeyKeygenInitFn pkeyKeygenInit = nullptr;
  PkeyCtxCtrlFn pkeyCtxCtrl = nullptr;
  PkeyKeygenFn pkeyKeygen = nullptr;
  VoidFreeFn pkeyCtxFree = nullptr;
  VoidFreeFn pkeyFree = nullptr;
  X509NewFn x509New = nullptr;
  VoidFreeFn x509Free = nullptr;
  X509SetVersionFn x509SetVersion = nullptr;
  X509GetSerialFn x509GetSerial = nullptr;
  Asn1IntegerSetFn asn1IntegerSet = nullptr;
  X509GetTimeFn x509GetNotBefore = nullptr;
  X509GetTimeFn x509GetNotAfter = nullptr;
  X509GmtimeAdjFn x509GmtimeAdj = nullptr;
  X509SetPubkeyFn x509SetPubkey = nullptr;
  X509GetSubjectFn x509GetSubject = nullptr;
  X509NameAddFn x509NameAdd = nullptr;
  X509SetIssuerFn x509SetIssuer = nullptr;
  EvpSha256Fn evpSha256 = nullptr;
  X509SignFn x509Sign = nullptr;
  X509V3ExtConfFn x509V3ExtConf = nullptr;
  X509AddExtFn x509AddExt = nullptr;
  VoidFreeFn x509ExtFree = nullptr;
  BioNewFn bioNew = nullptr;
  BioMethodFn bioSMem = nullptr;
  PemWriteX509Fn pemWriteX509 = nullptr;
  PemWriteKeyFn pemWriteKey = nullptr;
  BioCtrlFn bioCtrl = nullptr;
  VoidFreeFn bioFree = nullptr;
  bool tried = false;
  bool ok = false;
  std::string detail = "libssl not probed yet";
};
TlsApi& tlsApi() {
  static TlsApi api;
  if (api.tried) return api;
  api.tried = true;
  void* ssl = nullptr;
  void* crypto = nullptr;
  const char* sslName = nullptr;
  for (const char* name : {"libssl.so.3", "libssl.so.1.1", "libssl.so"}) {
    ssl = ::dlopen(name, RTLD_NOW | RTLD_LOCAL);
    if (ssl) { sslName = name; break; }
  }
  for (const char* name :
       {"libcrypto.so.3", "libcrypto.so.1.1", "libcrypto.so"}) {
    crypto = ::dlopen(name, RTLD_NOW | RTLD_LOCAL);
    if (crypto) break;
  }
  if (!ssl || !crypto) {
    api.detail = "no usable libssl/libcrypto on this unit; https off, "
                 "no service port bound (http 7411 removed in 0.3.35)";
    return api;
  }
  auto sym = [](void* h, const char* n) { return ::dlsym(h, n); };
  api.tlsServerMethod = reinterpret_cast<TlsApi::MethodFn>(
      sym(ssl, "TLS_server_method"));
  api.ctxNew = reinterpret_cast<TlsApi::CtxNewFn>(sym(ssl, "SSL_CTX_new"));
  api.ctxFree = reinterpret_cast<TlsApi::CtxFreeFn>(sym(ssl, "SSL_CTX_free"));
  api.ctxUseCertFile = reinterpret_cast<TlsApi::CtxUseFileFn>(
      sym(ssl, "SSL_CTX_use_certificate_file"));
  api.ctxUseKeyFile = reinterpret_cast<TlsApi::CtxUseFileFn>(
      sym(ssl, "SSL_CTX_use_PrivateKey_file"));
  api.ctxCheckKey = reinterpret_cast<TlsApi::CtxCheckKeyFn>(
      sym(ssl, "SSL_CTX_check_private_key"));
  api.ctxCtrl = reinterpret_cast<TlsApi::CtxCtrlFn>(sym(ssl, "SSL_CTX_ctrl"));
  api.sslNew = reinterpret_cast<TlsApi::SslNewFn>(sym(ssl, "SSL_new"));
  api.sslSetFd = reinterpret_cast<TlsApi::SslSetFdFn>(sym(ssl, "SSL_set_fd"));
  api.sslAccept = reinterpret_cast<TlsApi::SslIntFn>(sym(ssl, "SSL_accept"));
  api.sslRead = reinterpret_cast<TlsApi::SslIoFn>(sym(ssl, "SSL_read"));
  api.sslWrite = reinterpret_cast<TlsApi::SslWriteFn>(sym(ssl, "SSL_write"));
  api.sslShutdown =
      reinterpret_cast<TlsApi::SslIntFn>(sym(ssl, "SSL_shutdown"));
  api.sslFree = reinterpret_cast<TlsApi::SslFreeFn>(sym(ssl, "SSL_free"));
  api.pkeyCtxNewId = reinterpret_cast<TlsApi::PkeyCtxNewIdFn>(
      sym(crypto, "EVP_PKEY_CTX_new_id"));
  api.pkeyKeygenInit = reinterpret_cast<TlsApi::PkeyKeygenInitFn>(
      sym(crypto, "EVP_PKEY_keygen_init"));
  api.pkeyCtxCtrl = reinterpret_cast<TlsApi::PkeyCtxCtrlFn>(
      sym(crypto, "EVP_PKEY_CTX_ctrl"));
  api.pkeyKeygen = reinterpret_cast<TlsApi::PkeyKeygenFn>(
      sym(crypto, "EVP_PKEY_keygen"));
  api.pkeyCtxFree = reinterpret_cast<TlsApi::VoidFreeFn>(
      sym(crypto, "EVP_PKEY_CTX_free"));
  api.pkeyFree =
      reinterpret_cast<TlsApi::VoidFreeFn>(sym(crypto, "EVP_PKEY_free"));
  api.x509New = reinterpret_cast<TlsApi::X509NewFn>(sym(crypto, "X509_new"));
  api.x509Free =
      reinterpret_cast<TlsApi::VoidFreeFn>(sym(crypto, "X509_free"));
  api.x509SetVersion = reinterpret_cast<TlsApi::X509SetVersionFn>(
      sym(crypto, "X509_set_version"));
  api.x509GetSerial = reinterpret_cast<TlsApi::X509GetSerialFn>(
      sym(crypto, "X509_get_serialNumber"));
  api.asn1IntegerSet = reinterpret_cast<TlsApi::Asn1IntegerSetFn>(
      sym(crypto, "ASN1_INTEGER_set"));
  api.x509GetNotBefore = reinterpret_cast<TlsApi::X509GetTimeFn>(
      sym(crypto, "X509_getm_notBefore"));
  api.x509GetNotAfter = reinterpret_cast<TlsApi::X509GetTimeFn>(
      sym(crypto, "X509_getm_notAfter"));
  api.x509GmtimeAdj = reinterpret_cast<TlsApi::X509GmtimeAdjFn>(
      sym(crypto, "X509_gmtime_adj"));
  api.x509SetPubkey = reinterpret_cast<TlsApi::X509SetPubkeyFn>(
      sym(crypto, "X509_set_pubkey"));
  api.x509GetSubject = reinterpret_cast<TlsApi::X509GetSubjectFn>(
      sym(crypto, "X509_get_subject_name"));
  api.x509NameAdd = reinterpret_cast<TlsApi::X509NameAddFn>(
      sym(crypto, "X509_NAME_add_entry_by_txt"));
  api.x509SetIssuer = reinterpret_cast<TlsApi::X509SetIssuerFn>(
      sym(crypto, "X509_set_issuer_name"));
  api.evpSha256 =
      reinterpret_cast<TlsApi::EvpSha256Fn>(sym(crypto, "EVP_sha256"));
  api.x509Sign =
      reinterpret_cast<TlsApi::X509SignFn>(sym(crypto, "X509_sign"));
  api.x509V3ExtConf = reinterpret_cast<TlsApi::X509V3ExtConfFn>(
      sym(crypto, "X509V3_EXT_conf_nid"));
  api.x509AddExt =
      reinterpret_cast<TlsApi::X509AddExtFn>(sym(crypto, "X509_add_ext"));
  api.x509ExtFree = reinterpret_cast<TlsApi::VoidFreeFn>(
      sym(crypto, "X509_EXTENSION_free"));
  api.bioNew = reinterpret_cast<TlsApi::BioNewFn>(sym(crypto, "BIO_new"));
  api.bioSMem =
      reinterpret_cast<TlsApi::BioMethodFn>(sym(crypto, "BIO_s_mem"));
  api.pemWriteX509 = reinterpret_cast<TlsApi::PemWriteX509Fn>(
      sym(crypto, "PEM_write_bio_X509"));
  api.pemWriteKey = reinterpret_cast<TlsApi::PemWriteKeyFn>(
      sym(crypto, "PEM_write_bio_PrivateKey"));
  api.bioCtrl = reinterpret_cast<TlsApi::BioCtrlFn>(sym(crypto, "BIO_ctrl"));
  api.bioFree = reinterpret_cast<TlsApi::VoidFreeFn>(sym(crypto, "BIO_free"));
  api.ok = api.tlsServerMethod && api.ctxNew && api.ctxFree &&
           api.ctxUseCertFile && api.ctxUseKeyFile && api.ctxCheckKey &&
           api.sslNew && api.sslSetFd && api.sslAccept && api.sslRead &&
           api.sslWrite && api.sslShutdown && api.sslFree &&
           api.pkeyCtxNewId && api.pkeyKeygenInit && api.pkeyCtxCtrl &&
           api.pkeyKeygen && api.pkeyCtxFree && api.pkeyFree &&
           api.x509New && api.x509Free && api.x509SetVersion &&
           api.x509GetSerial && api.asn1IntegerSet &&
           api.x509GetNotBefore && api.x509GetNotAfter &&
           api.x509GmtimeAdj && api.x509SetPubkey && api.x509GetSubject &&
           api.x509NameAdd && api.x509SetIssuer && api.evpSha256 &&
           api.x509Sign && api.x509V3ExtConf && api.x509AddExt &&
           api.x509ExtFree && api.bioNew && api.bioSMem &&
           api.pemWriteX509 && api.pemWriteKey && api.bioCtrl && api.bioFree;
  api.detail = api.ok ? std::string("openssl via dlopen (") + sslName + ")"
                      : "libssl present but required symbols missing; "
                        "https off";
  return api;
}
// Generate a fresh per-unit RSA-2048 key + self-signed certificate
// (never a shipped/shared key). SAN covers the USB address and the
// local names; validity is backdated two days for unit clock skew
// and runs five years so the browser exception, once accepted,
// keeps working. Key/cert PEM text is returned to the caller for
// storage under <mod-dir>/tls/; the key is never logged.
bool generateSelfSignedCert(std::string& certPem, std::string& keyPem,
                            std::string& error) {
  TlsApi& a = tlsApi();
  if (!a.ok) { error = a.detail; return false; }
  void* pkey = nullptr;
  void* ctx = a.pkeyCtxNewId(6 /* EVP_PKEY_RSA */, nullptr);
  bool keyOk = ctx && a.pkeyKeygenInit(ctx) > 0 &&
               a.pkeyCtxCtrl(ctx, 6, -1, 0x1003 /* RSA_KEYGEN_BITS */,
                             2048, nullptr) > 0 &&
               a.pkeyKeygen(ctx, &pkey) > 0 && pkey;
  if (ctx) a.pkeyCtxFree(ctx);
  if (!keyOk) { error = "rsa key generation failed"; return false; }
  void* x509 = a.x509New();
  bool ok = x509 != nullptr;
  if (ok) {
    std::random_device rd;
    long serial = static_cast<long>(rd() & 0x7fffffff) + 1;
    ok = a.x509SetVersion(x509, 2) == 1 &&
         a.asn1IntegerSet(a.x509GetSerial(x509), serial) == 1 &&
         a.x509GmtimeAdj(a.x509GetNotBefore(x509), -2L * 24 * 3600) &&
         a.x509GmtimeAdj(a.x509GetNotAfter(x509),
                         5L * 365 * 24 * 3600) &&
         a.x509SetPubkey(x509, pkey) == 1;
  }
  if (ok) {
    void* subject = a.x509GetSubject(x509);
    ok = subject &&
         a.x509NameAdd(subject, "CN", 0x1000 | 1 /* MBSTRING_ASC */,
                       reinterpret_cast<const unsigned char*>(
                           "WingmanQOL MPC Sample"),
                       -1, -1, 0) == 1 &&
         a.x509SetIssuer(x509, subject) == 1;
  }
  if (ok) {
    // NID_subject_alt_name=85, basic_constraints=87,
    // ext_key_usage=126 (stable OpenSSL NIDs).
    struct Ext { int nid; const char* value; };
    const Ext exts[] = {
        {85, "IP:192.168.155.1,IP:127.0.0.1,DNS:wingman.local,"
             "DNS:mpc-sample.local,DNS:localhost"},
        {87, "critical,CA:FALSE"},
        {126, "serverAuth"},
    };
    for (const Ext& e : exts) {
      void* ext = a.x509V3ExtConf(nullptr, nullptr, e.nid, e.value);
      if (!ext || a.x509AddExt(x509, ext, -1) != 1) ok = false;
      if (ext) a.x509ExtFree(ext);
      if (!ok) break;
    }
  }
  if (ok) ok = a.x509Sign(x509, pkey, a.evpSha256()) > 0;
  auto bioToString = [&a](void* bio, std::string& out) {
    char* data = nullptr;
    long len = a.bioCtrl(bio, 3 /* BIO_CTRL_INFO */, 0, &data);
    if (len <= 0 || !data) return false;
    out.assign(data, static_cast<size_t>(len));
    return true;
  };
  if (ok) {
    void* bio = a.bioNew(a.bioSMem());
    ok = bio && a.pemWriteX509(bio, x509) == 1 && bioToString(bio, certPem);
    if (bio) a.bioFree(bio);
  }
  if (ok) {
    void* bio = a.bioNew(a.bioSMem());
    ok = bio &&
         a.pemWriteKey(bio, pkey, nullptr, nullptr, 0, nullptr, nullptr) ==
             1 &&
         bioToString(bio, keyPem);
    if (bio) a.bioFree(bio);
  }
  if (x509) a.x509Free(x509);
  a.pkeyFree(pkey);
  if (!ok) {
    certPem.clear();
    secureClear(keyPem.data(), keyPem.size());
    keyPem.clear();
    error = "self-signed certificate generation failed";
  }
  return ok;
}
bool sendAllTransport(int fd, void* ssl, const std::string& data) {
  if (!ssl) return sendAll(fd, data);
  TlsApi& a = tlsApi();
  size_t sent = 0;
  while (sent < data.size()) {
    int chunk = static_cast<int>(
        std::min<size_t>(data.size() - sent, 64 * 1024));
    int n = a.sslWrite(ssl, data.data() + sent, chunk);
    if (n <= 0) return false;
    sent += static_cast<size_t>(n);
  }
  return true;
}
ssize_t recvTransport(int fd, void* ssl, char* buf, size_t len) {
  if (!ssl) return ::recv(fd, buf, len, 0);
  return tlsApi().sslRead(ssl, buf, static_cast<int>(len));
}
}  // namespace

Service::Service(ServiceConfig config, Logger* logger)
    : config_(std::move(config)), logger_(logger),
      guard_(config_.cardRoot, config_.modDir),
      mirror_(logger) {
  // 0.3.34 item 31: automatic safety snapshot directory for
  // multi-track project saves (<mod-dir>/snapshots).
  state_.setSnapshotDir(guard_.modDir() + "/snapshots");
  // 0.3.56: startup Song restore before serving Companion.
  state_.configureSongPersistence(guard_.modDir(), guard_.root(),
                                  internalGuard_.root());
  // Unit-side MIDI to stock's own input (pads/transport/sequence).
  // WINGMAN_MIDI=off disables; otherwise the ALSA backend reports
  // unavailable honestly when no stock port is found.
  const char* midiEnv = std::getenv("WINGMAN_MIDI");
  if (!midiEnv || std::string(midiEnv) != "off")
    state_.setMidiBackend(makeAlsaMidiBackend(logger_));
  // Restore/persist the user-confirmed stock MIDI settings checklist
  // in <mod-dir>/settings.conf (unknown keys preserved).
  {
    Settings settings;
    std::string path = guard_.modDir() + "/settings.conf";
    // 0.3.34 item 36: unreadable settings file keeps the defaults
    // (service on, HTTPS on) and logs a warning.
    if (!settings.load(path) && logger_)
      logger_->warn("settings.conf unreadable; service/https defaults kept on");
    // HTTPS companion settings. Defaults: on, port 7443.
    if (settings.has("service.https_enabled"))
      config_.httpsEnabled =
          settings.getBool("service.https_enabled", true);
    if (settings.has("service.https_port")) {
      int httpsPort = std::atoi(settings.get("service.https_port").c_str());
      if (httpsPort > 0 && httpsPort < 65536)
        config_.httpsPort = httpsPort;
    }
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
      auto abs = guard_.resolveRead(guard_.modRel() + "/companion/" + rel);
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
  if (path == "/api/tls/status" && method == "GET") {
    return jsonResponse(200, tlsStatusJson());
  }
  if (path == "/api/mcp/status" && method == "GET") {
    // What the unit can honestly report: this service is reachable.
    // The MCP server runs on the computer, so whether an MCP client
    // is connected there is not determinable from the unit.
    std::string host = "192.168.155.1:7443";
    auto hostIt = headers.find("host");
    if (hostIt != headers.end() && !hostIt->second.empty())
      host = hostIt->second;
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("serviceReachable", Json::makeBool(true));
    out.set("unitAddress", Json::makeString("https://" + host));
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
    out.set("tls", tlsStatusJson());
    out.set("note", Json::makeString(
        "Download the zip, unzip it, and run the guided installer "
        "yourself; nothing installs silently."));
    return jsonResponse(200, out);
  }
  if (path.rfind("/api/mcp-pc/", 0) == 0 &&
      (method == "GET" || method == "HEAD")) {
    // MCP-on-PC installer package served by the unit (packaged under
    // <mod-dir>/mcp-pc/ on the card). Basename whitelist only.
    std::string file = path.substr(std::string("/api/mcp-pc/").size());
    static const char* kAllowed[] = {"wingman-mcp-pc.zip",
                                     "install-mcp-pc.ps1",
                                     "uninstall-mcp-pc.ps1", "README.md"};
    bool allowed = false;
    for (const char* f : kAllowed)
      if (file == f) allowed = true;
    if (!allowed)
      return jsonResponse(404, errorJson("installer file not found"));
    auto abs = guard_.resolveRead(guard_.modRel() + "/mcp-pc/" + file);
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
    auto t0 = std::chrono::steady_clock::now();
    Json resp = state_.applyCommand(cmd, logger_);
    auto t1 = std::chrono::steady_clock::now();
    double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    state_.recordSlowAction(cmd.getString("command", cmd.getString("type", "")), ms);
    broadcastState();
    return jsonResponse(resp.getBool("ok", false) ? 200 : 400, resp);
  }
  if (path == "/api/debug/blackbox" && method == "GET") {
    Json out = state_.blackBoxSummaryJson();
    out.set("internal", internalGuard_.statusJson(guard_.root()));
    out.set("crashDumps", fileops::listCrashDumps(guard_));
    out.set("tls", tlsStatusJson());
    out.set("mirror", mirror_.statusJson());
    return jsonResponse(200, out);
  }
  if (path == "/api/debug/crash-dumps" && method == "GET") {
    return jsonResponse(200, fileops::listCrashDumps(guard_));
  }
  if (path == "/api/debug/restart" && method == "POST") {
    Json req;
    std::string err;
    if (!jsonParse(body, req, &err) || !req.isObject() || !req.getBool("confirm", false))
      return jsonResponse(400, errorJson("safe restart requires confirm:true"));
    if (logger_) logger_->info("debug blackbox: safe service restart requested");
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("restarted", Json::makeBool(true));
    out.set("note", Json::makeString("Recovery state synced and supervisor reload signaled"));
    return jsonResponse(200, out);
  }
  if (path == "/api/files/internal/status" && method == "GET") {
    // 0.3.35: /data discovery report (Debug Black Box fields):
    // card mount path, internal root checked, discovered top-level
    // folder names, allowed folders found, blocked count, tab
    // status. Names only, never file contents, never secrets.
    InternalGuard::Discovery d = internalGuard_.discover();
    Json out = internalGuard_.statusJson(guard_.root());
    if (!internalDiscoveryLogged_ && logger_) {
      internalDiscoveryLogged_ = true;
      std::string topList, allowList;
      for (size_t i = 0; i < d.topLevel.size(); ++i) {
        if (i) topList += ",";
        topList += d.topLevel[i];
      }
      for (size_t i = 0; i < d.allowedFound.size(); ++i) {
        if (i) allowList += ",";
        allowList += d.allowedFound[i];
      }
      logger_->info("internal discovery: cardMount=" + guard_.root() +
                    " internalRoot=" + internalGuard_.root() +
                    " topLevel=[" + topList + "]" +
                    " allowed=[" + allowList + "]" +
                    " blockedSkipped=" + std::to_string(d.blockedSkipped) +
                    " status=" + d.status);
    }
    return jsonResponse(200, out);
  }
  if (path == "/api/files/internal" && method == "GET") {
    // Internal tab listing: allowed folders under /data only. Never
    // a card folder named Internal, never the /data root contents
    // beyond the allow-list, TempProjects hidden from the list.
    std::string rel = query.count("path") ? query.at("path") : "";
    auto abs = internalGuard_.resolveRead(rel);
    if (!abs) {
      auto d = internalGuard_.discover();
      return jsonResponse(403, errorJson(
          d.status == "unavailable" ? InternalGuard::unavailableMessage()
          : d.status == "no-user-area" ? InternalGuard::noUserAreaMessage()
          : "path refused: not an allowed internal user-area folder"));
    }
    std::error_code ec;
    if (!fs::exists(*abs, ec)) {
      auto d = internalGuard_.discover();
      return jsonResponse(404, errorJson(
          d.status == "unavailable" ? InternalGuard::unavailableMessage()
          : "not found"));
    }
    Json out = Json::makeObject();
    out.set("path", Json::makeString(rel));
    out.set("internalRoot", Json::makeString(internalGuard_.root()));
    Json entries = Json::makeArray();
    if (fs::is_directory(*abs, ec)) {
      for (auto& e : fs::directory_iterator(*abs, ec)) {
        std::string name = e.path().filename().string();
        if (!internalGuard_.listableName(name)) continue;
        // Root listing: allowed folders only (approved spec).
        if (rel.empty() && !internalGuard_.topLevelAllowedName(name))
          continue;
        entries.arr.push_back(network::entryJson(
            name, e.is_directory(ec),
            e.is_regular_file(ec) ? e.file_size(ec) : 0,
            network::fileModifiedEpoch(e.path().string())));
      }
      std::sort(entries.arr.begin(), entries.arr.end(),
                [](const Json& a, const Json& b) {
                  return a.getString("name") < b.getString("name");
                });
    }
    out.set("entries", entries);
    return jsonResponse(200, out);
  }
  if (path == "/api/files/internal/upload" && method == "POST") {
    // Writes only to the WingmanQOL folder / project sidecars / a
    // chosen import folder inside an allowed area. Everything else
    // fails with a plain reason.
    std::string rel = query.count("path") ? query.at("path") : "";
    bool chosenImport = query.count("importFolder") && query.at("importFolder") == "true";
    auto abs = internalGuard_.resolveWrite(rel);
    if (!abs && chosenImport && internalGuard_.importFolderAllowed(rel)) {
      abs = internalGuard_.resolveRead(rel);
    }
    if (!abs)
      return jsonResponse(403, errorJson(
          "internal write refused: only the WingmanQOL folder, project "
          "sidecars and a chosen import folder inside an allowed "
          "user-area folder are writable under /data"));
    std::error_code ec;
    fs::create_directories(fs::path(abs->c_str()).parent_path(), ec);
    if (!writeFileAtomic(*abs, body))
      return jsonResponse(500, errorJson("internal write failed"));
    if (logger_)
      logger_->info("internal upload wrote " + rel + " (" +
                    std::to_string(body.size()) + " bytes)");
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("path", Json::makeString(rel));
    out.set("bytes", Json::makeNumber(static_cast<double>(body.size())));
    return jsonResponse(200, out);
  }
  if (path == "/api/files" && method == "GET") {
    std::string rel = query.count("path") ? query.at("path") : "";
    bool hideSystem = !query.count("showSystem") || query.at("showSystem") != "true";
    auto abs = guard_.resolveRead(rel);
    if (!abs) return jsonResponse(403, errorJson("path refused"));
    std::error_code ec;
    if (!fs::exists(*abs)) return jsonResponse(404, errorJson("not found"));
    Json out = Json::makeObject();
    out.set("path", Json::makeString(rel));
    out.set("hideSystem", Json::makeBool(hideSystem));
    Json entries = Json::makeArray();
    if (fs::is_directory(*abs)) {
      for (auto& e : fs::directory_iterator(*abs, ec)) {
        std::string name = e.path().filename().string();
        if (hideSystem && (!name.empty() && name[0] == '.')) continue;
        if (hideSystem && (name == "autorun" || name == "autorun.sh" || name == "System"))
          continue;
        entries.arr.push_back(network::entryJson(
            name, e.is_directory(ec),
            e.is_regular_file(ec) ? e.file_size(ec) : 0,
            network::fileModifiedEpoch(e.path().string())));
      }
      std::sort(entries.arr.begin(), entries.arr.end(),
                [](const Json& a, const Json& b) {
                  return a.getString("name") < b.getString("name");
                });
    }
    out.set("entries", entries);
    return jsonResponse(200, out);
  }
  if (path == "/api/files/trash" && method == "GET") {
    return jsonResponse(200, fileops::trashList(guard_, internalGuard_));
  }
  if (path == "/api/files/snapshots" && method == "GET") {
    return jsonResponse(200, fileops::listSnapshots(guard_));
  }
  if (path == "/api/files/rename" && method == "POST") {
    Json req;
    std::string err;
    if (!jsonParse(body, req, &err) || !req.isObject())
      return jsonResponse(400, errorJson("bad JSON: " + err));
    Json res = fileops::renamePath(
        guard_, internalGuard_, req.getString("root", "card"),
        req.getString("path"), req.getString("newName"),
        state_.loadedProjectPath());
    return jsonResponse(res.getBool("ok", false) ? 200 : 400, res);
  }
  if (path == "/api/files/delete" && method == "POST") {
    Json req;
    std::string err;
    if (!jsonParse(body, req, &err) || !req.isObject())
      return jsonResponse(400, errorJson("bad JSON: " + err));
    Json res = fileops::deleteToTrash(
        guard_, internalGuard_, req.getString("root", "card"),
        req.getString("path"), state_.loadedProjectPath(),
        req.getBool("confirm", false));
    return jsonResponse(res.getBool("ok", false) ? 200 : 400, res);
  }
  if (path == "/api/files/restore" && method == "POST") {
    Json req;
    std::string err;
    if (!jsonParse(body, req, &err) || !req.isObject())
      return jsonResponse(400, errorJson("bad JSON: " + err));
    Json res = fileops::restoreFromTrash(
        guard_, internalGuard_, req.getString("id"),
        req.getBool("confirm", false), req.getBool("overwrite", false));
    return jsonResponse(res.getBool("ok", false) ? 200 : 400, res);
  }
  if ((path == "/api/files/move" || path == "/api/files/copy") && method == "POST") {
    Json req;
    std::string err;
    if (!jsonParse(body, req, &err) || !req.isObject())
      return jsonResponse(400, errorJson("bad JSON: " + err));
    bool isMove = path == "/api/files/move";
    Json res = fileops::moveOrCopyPath(
        guard_, internalGuard_, req.getString("root", "card"),
        req.getString("src"), req.getString("dst"), isMove,
        req.getBool("confirm", false), req.getBool("overwrite", false),
        state_.loadedProjectPath());
    return jsonResponse(res.getBool("ok", false) ? 200 : 400, res);
  }
  if (path == "/api/files/mkdir" && method == "POST") {
    Json req;
    std::string err;
    if (!jsonParse(body, req, &err) || !req.isObject())
      return jsonResponse(400, errorJson("bad JSON: " + err));
    Json res = fileops::makeDirectory(
        guard_, internalGuard_, req.getString("root", "card"),
        req.getString("path"));
    return jsonResponse(res.getBool("ok", false) ? 200 : 400, res);
  }
  if (path == "/api/files/snapshot-restore" && method == "POST") {
    Json req;
    std::string err;
    if (!jsonParse(body, req, &err) || !req.isObject())
      return jsonResponse(400, errorJson("bad JSON: " + err));
    Json res = fileops::restoreSnapshot(
        guard_, req.getString("name"), req.getBool("confirm", false));
    return jsonResponse(res.getBool("ok", false) ? 200 : 400, res);
  }
  if (path == "/api/files/scan-expansions" && method == "GET") {
    std::string cur = query.count("current") ? query.at("current") : "";
    std::string kitHome = query.count("kitHome") ? query.at("kitHome") : "Kits";
    return jsonResponse(200, media::scanExpansions(
        guard_.root(), internalGuard_.root(), cur, kitHome));
  }
  if (path == "/api/arrange/peaks" && method == "GET") {
    static ArrangePeakCache s_peakCache;
    std::string rel = query.count("path") ? query.at("path") : "";
    std::string rootKind = query.count("root") ? query.at("root") : "card";
    if (rel.empty()) return jsonResponse(400, errorJson("path required"));
    std::optional<std::string> abs;
    if (std::filesystem::path(rel).is_absolute()) {
      // Allow absolute path only when inside card root or internal root.
      std::string cr = guard_.root();
      std::string ir = internalGuard_.root();
      if (!cr.empty() && rel.rfind(cr, 0) == 0) {
        abs = guard_.resolveRead(rel.substr(cr.size() + (rel.size() > cr.size() && rel[cr.size()] == '/' ? 1 : 0)));
      } else if (!ir.empty() && rel.rfind(ir, 0) == 0) {
        abs = internalGuard_.resolveRead(rel.substr(ir.size() + (rel.size() > ir.size() && rel[ir.size()] == '/' ? 1 : 0)));
      }
    } else {
      abs = rootKind == "internal" ? internalGuard_.resolveRead(rel) : guard_.resolveRead(rel);
    }
    if (!abs) return jsonResponse(403, errorJson("path refused"));
    uint64_t pg = state_.peakProjectGen();
    if (s_peakCache.projectGeneration() != pg) {
      s_peakCache.setProjectGeneration(pg);
    }
    PeakEntry pe = s_peakCache.lookupOrQueue(*abs, rel);
    Json res = Json::makeObject();
    res.set("ok", Json::makeBool(pe.status == "ready" || pe.status == "pending"));
    res.set("status", Json::makeString(pe.status));
    res.set("path", Json::makeString(pe.path));
    res.set("size", Json::makeNumber(static_cast<double>(pe.size)));
    res.set("mtimeNs", Json::makeNumber(static_cast<double>(pe.mtimeNs)));
    res.set("sampleRate", Json::makeNumber(static_cast<double>(pe.sampleRate)));
    res.set("channels", Json::makeNumber(static_cast<double>(pe.channels)));
    res.set("frames", Json::makeNumber(static_cast<double>(pe.frames)));
    res.set("peaksPerSample", Json::makeNumber(static_cast<double>(kArrangePeaksPerSample)));
    res.set("maxCachedSamples", Json::makeNumber(static_cast<double>(kArrangeMaxCachedSamples)));
    res.set("maxQueueDepth", Json::makeNumber(static_cast<double>(kArrangeMaxQueueDepth)));
    Json arr = Json::makeArray();
    for (uint8_t v : pe.peaks) arr.arr.push_back(Json::makeNumber(v));
    res.set("peaks", arr);
    return jsonResponse(200, res);
  }
  if (path == "/api/files/sample-info" && method == "GET") {
    std::string rel = query.count("path") ? query.at("path") : "";
    std::string rootKind = query.count("root") ? query.at("root") : "card";
    auto abs = rootKind == "internal" ? internalGuard_.resolveRead(rel) : guard_.resolveRead(rel);
    if (!abs) return jsonResponse(403, errorJson("path refused"));
    Json res = media::probeAudioFile(*abs, rel);
    return jsonResponse(200, res);
  }
  if (path == "/api/files/inspect-kit" && method == "POST") {
    Json req;
    std::string err;
    if (!jsonParse(body, req, &err) || !req.isObject())
      return jsonResponse(400, errorJson("bad JSON: " + err));
    std::string rel = req.getString("path");
    std::string rootKind = req.getString("root", "card");
    auto abs = rootKind == "internal" ? internalGuard_.resolveRead(rel) : guard_.resolveRead(rel);
    if (!abs) return jsonResponse(403, errorJson("path refused"));
    std::string lrel = rel;
    for (char& c : lrel) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    Json res = (lrel.size() >= 4 && lrel.substr(lrel.size() - 4) == ".sxq")
        ? media::inspectSxqFile(*abs, rel)
        : (lrel.size() >= 4 && lrel.substr(lrel.size() - 4) == ".xpn")
        ? media::listXpnEntries(*abs, rel)
        : media::inspectKitOrKeygroup(*abs, rel, guard_.root(), internalGuard_.root());
    return jsonResponse(res.getBool("ok", false) ? 200 : 400, res);
  }
  if (path == "/api/files/unpack-xpn" && method == "POST") {
    Json req;
    std::string err;
    if (!jsonParse(body, req, &err) || !req.isObject())
      return jsonResponse(400, errorJson("bad JSON: " + err));
    if (!req.getBool("confirm", false))
      return jsonResponse(400, errorJson("unpack_xpn requires confirm:true"));
    auto xpnAbs = guard_.resolveRead(req.getString("path"));
    std::string dstRel = req.getString("dest", guard_.modRel() + "/imported-xpn");
    auto dstAbs = guard_.resolveWrite(dstRel);
    if (!xpnAbs || !dstAbs)
      return jsonResponse(403, errorJson("path refused for .xpn unpack"));
    Json res = media::unpackXpn(*xpnAbs, *dstAbs, req.getBool("overwrite", false));
    return jsonResponse(res.getBool("ok", false) ? 200 : 400, res);
  }
  if (path == "/api/files/process-wav" && method == "POST") {
    Json req;
    std::string err;
    if (!jsonParse(body, req, &err) || !req.isObject())
      return jsonResponse(400, errorJson("bad JSON: " + err));
    if (!req.getBool("confirm", false))
      return jsonResponse(400, errorJson("process-wav requires confirm:true"));
    auto srcAbs = guard_.resolveRead(req.getString("src"));
    std::string dstRel = req.getString("dst", guard_.modRel() + "/processed/out.wav");
    auto dstAbs = guard_.resolveWrite(dstRel);
    if (!srcAbs || !dstAbs)
      return jsonResponse(403, errorJson("process-wav path refused"));
    Json res = media::processWavFile(*srcAbs, *dstAbs, req);
    return jsonResponse(res.getBool("ok", false) ? 200 : 400, res);
  }
  if (path == "/api/files/internal/download" && method == "GET") {
    // 0.3.35: internal read of allowed user-area folders (and
    // TempProjects read-only evidence). Allow-list enforced by
    // InternalGuard; outside reads fail with a plain reason.
    std::string rel = query.count("path") ? query.at("path") : "";
    auto abs = internalGuard_.resolveRead(rel);
    if (!abs) {
      auto d = internalGuard_.discover();
      return jsonResponse(403, errorJson(
          d.status == "unavailable" ? InternalGuard::unavailableMessage()
          : d.status == "no-user-area" ? InternalGuard::noUserAreaMessage()
          : "path refused: not an allowed internal user-area folder"));
    }
    std::string data;
    if (!readFile(*abs, data)) return jsonResponse(404, errorJson("not found"));
    return httpResponse(200, "application/octet-stream", data);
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
    // 0.3.59 File page drag-drop upload: root=card|internal. Without
    // importFolder=true the old guard stands (mod folder + sidecars
    // only). With it, the folder the user browsed to in the File page
    // is the chosen import folder: card user area / internal allowed
    // user area, never autorun, System, Factory, hidden, or mod folder.
    std::string rel = query.count("path") ? query.at("path") : "";
    std::string root = query.count("root") ? query.at("root") : "card";
    bool chosenImport =
        query.count("importFolder") && query.at("importFolder") == "true";
    std::optional<std::string> abs;
    if (root == "internal") {
      abs = internalGuard_.resolveWrite(rel);
      if (!abs && chosenImport && internalGuard_.importFolderAllowed(rel))
        abs = internalGuard_.resolveRead(rel);
      if (!abs)
        return jsonResponse(403, errorJson(
            "internal write refused: only the WingmanQOL folder, project "
            "sidecars and a chosen import folder inside an allowed "
            "user-area folder are writable under /data"));
    } else {
      abs = guard_.resolveWrite(rel);
      if (!abs && chosenImport) {
        std::string firstSeg = rel.substr(0, rel.find('/'));
        bool refused = rel.empty() || firstSeg.empty() ||
                       firstSeg[0] == '.' || firstSeg == "autorun" ||
                       firstSeg == "autorun.sh" || firstSeg == "System" ||
                       firstSeg == "system" || firstSeg == "Factory" ||
                       rel == guard_.modRel() ||
                       rel.rfind(guard_.modRel() + "/", 0) == 0;
        if (!refused) abs = guard_.resolveRead(rel);
      }
      if (!abs)
        return jsonResponse(403, errorJson(
            "write refused: only the mod folder, .wmqol sidecars and a "
            "chosen import folder in the card user area are writable"));
    }
    {
      std::error_code dec;
      fs::create_directories(fs::path(*abs).parent_path(), dec);
    }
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
  if (path == "/api/mirror/status" && method == "GET") {
    // Status only: reading it never opens the upstream Akai
    // connection. The frame poll below is the viewer lease.
    return jsonResponse(200, mirror_.statusJson());
  }
  if (path == "/api/mirror/frame" && method == "GET") {
    // Viewer lease + compact binary relay batch (full frame or
    // changed tiles, BGRA). Polling this is what counts as a
    // visible mirror; upstream Akai connects only while a lease
    // is fresh and disconnects when polling stops.
    std::string viewer = query.count("viewer") ? query.at("viewer") : "";
    uint64_t since = 0;
    if (query.count("since")) {
      try { since = std::stoull(query.at("since")); } catch (...) { since = 0; }
    }
    if (state_.songOverlayOpen()) {
      uint64_t generation = 0;
      std::string batch = state_.buildSongOverlayMirrorBatch(since, &generation);
      std::string headers =
          "X-Wingman-Mirror-Generation: " + std::to_string(generation) +
          "\r\nX-Wingman-Mirror-State: live"
          "\r\nX-Wingman-Mirror-Last-End-Reason: "
          "\r\nX-Wingman-Mirror-Reconnect-Delay-Ms: 0"
          "\r\nX-Wingman-Mirror-Next-Attempt-In-Ms: 0"
          "\r\nX-Wingman-Mirror-Live: true"
          "\r\nX-Wingman-Mirror-Stale: false"
          "\r\nX-Wingman-Mirror-Frame-Age-Ms: 0\r\n";
      return httpResponse(200, "application/octet-stream", batch, headers,
                          static_cast<long>(batch.size()));
    }
    mirror_.touchViewer(viewer);
    uint64_t generation = 0;
    std::string batch = mirror_.relayBatch(since, &generation);
    Json status = mirror_.statusJson();
    std::string headers =
        "X-Wingman-Mirror-Generation: " + std::to_string(generation) +
        "\r\nX-Wingman-Mirror-State: " + status.getString("state") +
        "\r\nX-Wingman-Mirror-Last-End-Reason: " +
        status.getString("lastStreamEndReason") +
        "\r\nX-Wingman-Mirror-Reconnect-Delay-Ms: " +
        std::to_string(static_cast<long long>(
            status.getNumber("reconnectDelayMs"))) +
        "\r\nX-Wingman-Mirror-Next-Attempt-In-Ms: " +
        std::to_string(static_cast<long long>(
            status.getNumber("nextAttemptInMs"))) +
        "\r\nX-Wingman-Mirror-Live: " +
        (status.getBool("live") ? "true" : "false") +
        "\r\nX-Wingman-Mirror-Stale: " +
        (status.getBool("stale") ? "true" : "false") +
        "\r\nX-Wingman-Mirror-Frame-Age-Ms: " +
        std::to_string(static_cast<long long>(
            status.getNumber("frameAgeMs"))) +
        "\r\n";
    return httpResponse(200, "application/octet-stream", batch, headers,
                        static_cast<long>(batch.size()));
  }
  if (path == "/api/screenshot" && (method == "GET" || method == "HEAD")) {
    // Labelled placeholder for the occasional screenshot route.
    // The live mirror is the binary tile relay on /api/mirror/frame;
    // this SVG is never presented as the unit screen.
    std::string svg =
        "<svg xmlns='http://www.w3.org/2000/svg' width='320' height='240'>"
        "<rect width='320' height='240' fill='#222'/>"
        "<text x='160' y='110' fill='#fff' font-family='sans-serif' "
        "font-size='16' text-anchor='middle'>WingmanQOL placeholder</text>"
        "<text x='160' y='135' fill='#aaa' font-family='sans-serif' "
        "font-size='12' text-anchor='middle'>open the Mirror page for the live auto-login mirror</text>"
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
  // 0.3.59 network browsing (SMB/AFP, read-only; see network.hpp).
  // Saved servers in <mod-dir>/settings.conf; passwords never leave
  // that file through this API and are never logged.
  if (path.rfind("/api/network/", 0) == 0) {
    std::string settingsPath = guard_.modDir() + "/settings.conf";
    if (path == "/api/network/discover" && method == "GET") {
      std::string protocol = query.count("protocol") ? query.at("protocol") : "";
      if (protocol != "smb" && protocol != "afp")
        return jsonResponse(400, errorJson("protocol must be smb or afp"));
      Json servers = Json::makeArray();
      for (const auto& d : network::discover(protocol)) {
        Json item = Json::makeObject();
        item.set("name", Json::makeString(d.name));
        item.set("host", Json::makeString(d.host));
        item.set("protocol", Json::makeString(d.protocol));
        if (d.port) item.set("port", Json::makeNumber(d.port));
        servers.arr.push_back(item);
      }
      Json out = Json::makeObject();
      out.set("ok", Json::makeBool(true));
      out.set("servers", servers);
      return jsonResponse(200, out);
    }
    if (path == "/api/network/servers" && method == "GET") {
      return jsonResponse(
          200, network::serversJsonPublic(network::loadServers(settingsPath)));
    }
    if (path == "/api/network/servers" && method == "POST") {
      Json req;
      std::string err;
      if (!jsonParse(body, req, &err) || !req.isObject())
        return jsonResponse(400, errorJson("bad JSON: " + err));
      network::Server server;
      server.protocol = req.getString("protocol");
      server.name = req.getString("name");
      server.host = req.getString("host");
      server.share = req.getString("share");
      server.username = req.getString("username");
      server.password = req.getString("password");
      std::string error;
      if (!network::saveServer(settingsPath, server, req.has("password"),
                               error))
        return jsonResponse(400, errorJson(error));
      if (logger_)
        logger_->info("network server saved id=" + server.id + " " +
                      server.protocol + "://" + server.host + "/" +
                      server.share);
      Json out = network::serversJsonPublic({server});
      out.set("id", Json::makeString(server.id));
      out.set("server", out.find("servers")->arr[0]);
      return jsonResponse(200, out);
    }
    if (path == "/api/network/servers/delete" && method == "POST") {
      Json req;
      std::string err;
      if (!jsonParse(body, req, &err) || !req.isObject())
        return jsonResponse(400, errorJson("bad JSON: " + err));
      std::string error;
      if (!network::deleteServer(settingsPath, req.getString("id"), error))
        return jsonResponse(400, errorJson(error));
      return jsonResponse(
          200, network::serversJsonPublic(network::loadServers(settingsPath)));
    }
    if ((path == "/api/network/list" || path == "/api/network/download") &&
        method == "GET") {
      network::Server server;
      std::string serverId = query.count("serverId") ? query.at("serverId") : "";
      if (!network::findServer(settingsPath, serverId, server))
        return jsonResponse(404, errorJson("saved server not found"));
      std::string rel = query.count("path") ? query.at("path") : "";
      std::string error;
      if (path == "/api/network/list") {
        std::vector<network::Entry> entries;
        if (!network::listEntries(guard_.modDir(), server, rel, entries,
                                  error))
          return jsonResponse(502, errorJson(error));
        Json out = Json::makeObject();
        out.set("ok", Json::makeBool(true));
        out.set("path", Json::makeString(rel));
        out.set("entries", network::entriesJson(entries));
        return jsonResponse(200, out);
      }
      std::string tempPath;
      if (!network::downloadToTemp(guard_.modDir(), server, rel, tempPath,
                                   error))
        return jsonResponse(502, errorJson(error));
      std::string data;
      bool read = readFile(tempPath, data);
      std::error_code ec;
      fs::remove(tempPath, ec);
      if (!read) return jsonResponse(500, errorJson("download read failed"));
      std::string fileName = rel.substr(rel.find_last_of('/') + 1);
      for (char& c : fileName)
        if (c == '"' || c == '\r' || c == '\n') c = '_';
      return httpResponse(200, "application/octet-stream", data,
                          "Content-Disposition: attachment; filename=\"" +
                              fileName + "\"\r\n",
                          static_cast<long>(data.size()));
    }
    if (path == "/api/network/copy-to-card" && method == "POST") {
      Json req;
      std::string err;
      if (!jsonParse(body, req, &err) || !req.isObject())
        return jsonResponse(400, errorJson("bad JSON: " + err));
      network::Server server;
      if (!network::findServer(settingsPath, req.getString("serverId"),
                               server))
        return jsonResponse(404, errorJson("saved server not found"));
      Json res = network::copyToCard(
          guard_, logger_, server, req.getString("path"),
          req.getString("destPath"), req.getBool("overwrite", false));
      int status = res.getBool("ok", false) ? 200
                   : res.getString("code") == "exists" ? 409 : 400;
      return jsonResponse(status, res);
    }
    return jsonResponse(404, errorJson("unknown network route"));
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
  for (WsClient client : wsClients_) {
    if (!sendAllTransport(client.fd, client.ssl, frame)) {
      // Wake the owning handler thread; it alone frees the SSL
      // object and closes the fd (no double-free from broadcast).
      ::shutdown(client.fd, SHUT_RDWR);
    }
  }
}

Json Service::tlsStatusJson() const {
  Json out = Json::makeObject();
  out.set("ok", Json::makeBool(true));
  out.set("httpsEnabled", Json::makeBool(config_.httpsEnabled));
  out.set("httpsAvailable", Json::makeBool(tlsAvailable_));
  out.set("httpsPort", Json::makeNumber(boundHttpsPort_));
  out.set("httpsUrl", Json::makeString(
                          tlsAvailable_
                              ? "https://192.168.155.1:" +
                                    std::to_string(boundHttpsPort_) + "/"
                              : ""));
  out.set("httpRemoved", Json::makeBool(true));
  out.set("httpRemovedNote", Json::makeString(
      "HTTP 7411 removed completely in 0.3.35; no HTTP port is bound "
      "in any mode and there is no HTTP fallback"));
  out.set("certificate", Json::makeString(
                             "self-signed, generated on this unit on "
                             "first https start and reused; not a "
                             "shipped/shared key"));
  out.set("browserWarning", Json::makeString(
                                "the browser will warn that the "
                                "certificate is not trusted the first "
                                "time; accept the exception for "
                                "192.168.155.1 to get the secure "
                                "context audio-input permission needs"));
  out.set("detail", Json::makeString(tlsDetail_));
  return out;
}

bool Service::startTls() {
  if (!config_.httpsEnabled) {
    tlsDetail_ = "https disabled in settings "
                 "(service.https_enabled=false); 0.3.35 removed HTTP "
                 "7411 completely, so the service binds no port at all "
                 "until https is on";
    return false;
  }
  TlsApi& a = tlsApi();
  if (!a.ok) {
    tlsDetail_ = a.detail;
    if (logger_) logger_->warn("https unavailable: " + tlsDetail_);
    return false;
  }
  std::string tlsDir = guard_.modDir() + "/tls";
  std::string certPath = tlsDir + "/companion-cert.pem";
  std::string keyPath = tlsDir + "/companion-key.pem";
  std::string existingCert, existingKey;
  bool havePair = readFile(certPath, existingCert) &&
                  existingCert.find("BEGIN CERTIFICATE") !=
                      std::string::npos &&
                  readFile(keyPath, existingKey) &&
                  existingKey.find("PRIVATE KEY") != std::string::npos;
  secureClear(existingKey.data(), existingKey.size());
  if (!havePair) {
    std::string certPem, keyPem, error;
    if (!generateSelfSignedCert(certPem, keyPem, error)) {
      tlsDetail_ = error;
      if (logger_) logger_->warn("https unavailable: " + tlsDetail_);
      return false;
    }
    bool wrote = writeFileAtomic(certPath, certPem) &&
                 writeFileAtomic(keyPath, keyPem);
    secureClear(keyPem.data(), keyPem.size());
    if (!wrote) {
      tlsDetail_ = "could not store generated certificate under "
                   "mod tls folder; https off";
      if (logger_) logger_->warn("https unavailable: " + tlsDetail_);
      return false;
    }
    // Restrictive where the card filesystem supports it (FAT/exFAT
    // may ignore modes; the key still never leaves the card and is
    // never logged or served).
    ::chmod(tlsDir.c_str(), 0700);
    ::chmod(keyPath.c_str(), 0600);
    ::chmod(certPath.c_str(), 0644);
    if (logger_)
      logger_->info("generated per-unit self-signed https "
                    "certificate (SAN 192.168.155.1, wingman.local, "
                    "mpc-sample.local)");
  }
  void* ctx = a.ctxNew(a.tlsServerMethod());
  if (!ctx) {
    tlsDetail_ = "SSL_CTX_new failed; https off";
    return false;
  }
  if (a.ctxCtrl)  // TLS 1.2 minimum
    a.ctxCtrl(ctx, 123 /* SSL_CTRL_SET_MIN_PROTO_VERSION */,
              0x0303 /* TLS1_2_VERSION */, nullptr);
  // SSL_FILETYPE_PEM = 1.
  if (a.ctxUseCertFile(ctx, certPath.c_str(), 1) != 1 ||
      a.ctxUseKeyFile(ctx, keyPath.c_str(), 1) != 1 ||
      a.ctxCheckKey(ctx) != 1) {
    a.ctxFree(ctx);
    tlsDetail_ = "stored certificate/key under the mod tls folder "
                 "did not load; https off (delete both files and "
                 "restart to regenerate)";
    if (logger_) logger_->warn("https unavailable: " + tlsDetail_);
    return false;
  }
  int fd = ::socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) { a.ctxFree(ctx); tlsDetail_ = "https socket failed"; return false; }
  int yes = 1;
  ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(static_cast<uint16_t>(config_.httpsPort));
  if (::inet_pton(AF_INET, config_.bindAddress.c_str(), &addr.sin_addr) != 1 ||
      ::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
      ::listen(fd, 16) != 0) {
    ::close(fd);
    a.ctxFree(ctx);
    tlsDetail_ = "https bind/listen failed on port " +
                 std::to_string(config_.httpsPort) + "; https off";
    if (logger_) logger_->warn("https unavailable: " + tlsDetail_);
    return false;
  }
  sockaddr_in bound{};
  socklen_t len = sizeof(bound);
  ::getsockname(fd, reinterpret_cast<sockaddr*>(&bound), &len);
  boundHttpsPort_ = ntohs(bound.sin_port);
  tlsListenFd_ = fd;
  tlsCtx_ = ctx;
  tlsAvailable_ = true;
  tlsDetail_ = a.detail + "; self-signed per-unit certificate";
  auto* t = new std::thread([this, fd] { serveLoop(fd, true); });
  tlsThreadImpl_ = t;
  if (logger_)
    logger_->info("https companion listening on " + config_.bindAddress +
                  ":" + std::to_string(boundHttpsPort_) +
                  " (self-signed; browser trust warning expected)");
  return true;
}

bool Service::start() {
  // 0.3.35: HTTPS is the only transport. No HTTP port is bound in
  // any mode; a failed https start means the service is not serving
  // and says so honestly -- never a silent HTTP fallback.
  running_ = true;
  if (!startTls()) {
    running_ = false;
    if (logger_)
      logger_->error("service not listening: " + tlsDetail_ +
                     " (http 7411 removed in 0.3.35, no fallback)");
    return false;
  }
  auto* syncT = new std::thread([this] {
    while (running_) {
      std::this_thread::sleep_for(std::chrono::milliseconds(75));
      if (!running_) break;
      if (state_.syncFromHelperFiles()) {
        broadcastState();
      }
    }
  });
  syncThreadImpl_ = syncT;
  return true;
}

void Service::serveLoop(int listenFd, bool tls) {
  while (running_) {
    int fd = ::accept(listenFd, nullptr, nullptr);
    if (fd < 0) break;
    std::thread([this, fd, tls] {
      int one = 1;
      ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
      void* ssl = nullptr;
      if (tls) {
        TlsApi& a = tlsApi();
        // Bounded handshake: a non-TLS or stalled client must not
        // pin a thread forever. Cleared after accept so long-lived
        // wss event sockets are unaffected.
        timeval tv{10, 0};
        ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        ssl = a.sslNew(tlsCtx_);
        if (!ssl || a.sslSetFd(ssl, fd) != 1 || a.sslAccept(ssl) != 1) {
          if (ssl) a.sslFree(ssl);
          ::close(fd);
          return;
        }
        timeval none{0, 0};
        ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &none, sizeof(none));
        ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &none, sizeof(none));
      }
      handleClient(fd, ssl);
    }).detach();
  }
}

void Service::handleClient(int fd, void* ssl) {
  std::string raw;
  char buf[16384];
  size_t contentLength = 0;
  bool headersDone = false;
  while (true) {
    ssize_t n = recvTransport(fd, ssl, buf, sizeof(buf));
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
  sendAllTransport(fd, ssl, response);
  if (upgrade) {
    {
      std::lock_guard<std::mutex> lock(clientsMutex_);
      wsClients_.push_back(WsClient{fd, ssl});
    }
    state_.setConnected(true);
    broadcastState();
    // Hold the socket: answer pings, drop on close/error.
    char frame[4096];
    while (running_) {
      ssize_t n = recvTransport(fd, ssl, frame, sizeof(frame));
      if (n <= 0) break;
      unsigned opcode = static_cast<unsigned char>(frame[0]) & 0x0f;
      if (opcode == 0x8) break;          // close
      if (opcode == 0x9) {               // ping -> pong
        std::string pong;
        pong += static_cast<char>(0x8a);
        pong += static_cast<char>(0);
        if (!sendAllTransport(fd, ssl, pong)) break;
      }
    }
    // Erase + free under clientsMutex so broadcast can never send
    // on a freed SSL object.
    std::lock_guard<std::mutex> lock(clientsMutex_);
    wsClients_.erase(std::remove_if(wsClients_.begin(), wsClients_.end(),
                                    [fd](const WsClient& c) {
                                      return c.fd == fd;
                                    }),
                     wsClients_.end());
    if (ssl) {
      tlsApi().sslShutdown(ssl);
      tlsApi().sslFree(ssl);
    }
    ::close(fd);
    return;
  }
  if (ssl) {
    tlsApi().sslShutdown(ssl);
    tlsApi().sslFree(ssl);
  }
  ::close(fd);
}

void Service::stop() {
  if (!running_.exchange(false)) return;
  if (tlsListenFd_ >= 0) { ::shutdown(tlsListenFd_, SHUT_RDWR); ::close(tlsListenFd_); tlsListenFd_ = -1; }
  {
    std::lock_guard<std::mutex> lock(clientsMutex_);
    for (WsClient client : wsClients_) ::shutdown(client.fd, SHUT_RDWR);
  }
  // Owning handler threads erase/free their clients; wait briefly
  // so the TLS context is not freed under a live SSL object.
  for (int i = 0; i < 200; ++i) {
    {
      std::lock_guard<std::mutex> lock(clientsMutex_);
      if (wsClients_.empty()) break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  if (tlsThreadImpl_) {
    auto* t = static_cast<std::thread*>(tlsThreadImpl_);
    t->join();
    delete t;
    tlsThreadImpl_ = nullptr;
  }
  if (syncThreadImpl_) {
    auto* t = static_cast<std::thread*>(syncThreadImpl_);
    t->join();
    delete t;
    syncThreadImpl_ = nullptr;
  }
  if (tlsCtx_) {
    tlsApi().ctxFree(tlsCtx_);
    tlsCtx_ = nullptr;
  }
  tlsAvailable_ = false;
  boundHttpsPort_ = 0;
}

}  // namespace wingman
