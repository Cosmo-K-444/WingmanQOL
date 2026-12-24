// Unit-side MIDI out via ALSA sequencer (dlopen libasound.so.2).
//
// Why: hardware evidence 13 Dec 2026 pinned legitimate stock
// control through stock's own MIDI input (pads ch1 notes 36-51,
// Start/Clock/Stop transport, Program Change = Sequence), given
// stock settings MIDI Port USB + Pad MIDI In On + Sync In MIDI
// Clock + Receive Program Change Sequence. From the unit itself,
// the sequencer route is the front door: create our own seq client
// port and send events directly to stock's input port. No stock
// addresses, no consuming stock's raw devices.
//
// libasound is dlopen'd so the cross build needs no ALSA headers or
// link dependency; on a host without libasound/seq the backend
// reports unavailable and commands stay applied:false (fail closed).
#include "wingman/wingman.hpp"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <dlfcn.h>
#include <mutex>

namespace wingman {
namespace {

// ALSA sequencer ABI (stable kernel/libasound interface).
struct SeqAddr { uint8_t client; uint8_t port; };
struct SeqEvent {
  uint8_t type; uint8_t flags; uint8_t tag; uint8_t queue;
  uint32_t time[2];
  SeqAddr source; SeqAddr dest;
  union {
    struct { uint8_t channel; uint8_t note; uint8_t velocity; uint8_t offVelocity; uint32_t duration; } note;
    struct { uint8_t channel; uint8_t unused[3]; uint32_t param; int32_t value; } control;
    struct { uint8_t queue; uint8_t unused[3]; uint32_t d32[2]; } queueCtl;
    uint8_t raw8[12];
  } data;
};
static_assert(sizeof(SeqEvent) == 28, "snd_seq_event_t ABI size");

enum : uint8_t {
  kEvNoteOn = 6, kEvNoteOff = 7, kEvController = 10, kEvPgmChange = 11,
  kEvStart = 30, kEvContinue = 31, kEvStop = 32, kEvSongPos = 35, kEvClock = 36,
};
constexpr uint8_t kQueueDirect = 253;  // SND_SEQ_QUEUE_DIRECT
constexpr unsigned kPortCapWrite = 1 << 1;
constexpr unsigned kPortCapSubsWrite = 1 << 6;
constexpr unsigned kPortCapRead = 1 << 0;
constexpr unsigned kPortCapSubsRead = 1 << 5;

std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return std::tolower(c); });
  return s;
}
bool contains(const std::string& hay, const char* needle) {
  return lower(hay).find(needle) != std::string::npos;
}

struct Alsa {
  void* lib = nullptr;
  void* seq = nullptr;
  int myPort = -1;
  int myClient = -1;
  std::string error;
  // function table
  int (*open)(void**, const char*, int, int) = nullptr;
  int (*close)(void*) = nullptr;
  int (*setClientName)(void*, const char*) = nullptr;
  int (*clientId)(void*) = nullptr;
  int (*createSimplePort)(void*, const char*, unsigned, unsigned) = nullptr;
  int (*eventOutputDirect)(void*, SeqEvent*) = nullptr;
  size_t (*clientInfoSizeof)() = nullptr;
  void (*clientInfoSetClient)(void*, int) = nullptr;
  int (*clientInfoGetClient)(const void*) = nullptr;
  const char* (*clientInfoGetName)(const void*) = nullptr;
  int (*queryNextClient)(void*, void*) = nullptr;
  size_t (*portInfoSizeof)() = nullptr;
  void (*portInfoSetClient)(void*, int) = nullptr;
  void (*portInfoSetPort)(void*, int) = nullptr;
  int (*portInfoGetPort)(const void*) = nullptr;
  const char* (*portInfoGetName)(const void*) = nullptr;
  unsigned (*portInfoGetCapability)(const void*) = nullptr;
  int (*queryNextPort)(void*, void*) = nullptr;

  template <typename T> bool sym(T& out, const char* name) {
    out = reinterpret_cast<T>(dlsym(lib, name));
    return out != nullptr;
  }
  bool load(std::string& err) {
    lib = dlopen("libasound.so.2", RTLD_NOW);
    if (!lib) lib = dlopen("libasound.so", RTLD_NOW);
    if (!lib) { err = "libasound not found"; return false; }
    bool ok = sym(open, "snd_seq_open") && sym(close, "snd_seq_close") &&
      sym(setClientName, "snd_seq_set_client_name") &&
      sym(clientId, "snd_seq_client_id") &&
      sym(createSimplePort, "snd_seq_create_simple_port") &&
      sym(eventOutputDirect, "snd_seq_event_output_direct") &&
      sym(clientInfoSizeof, "snd_seq_client_info_sizeof") &&
      sym(clientInfoSetClient, "snd_seq_client_info_set_client") &&
      sym(clientInfoGetClient, "snd_seq_client_info_get_client") &&
      sym(clientInfoGetName, "snd_seq_client_info_get_name") &&
      sym(queryNextClient, "snd_seq_query_next_client") &&
      sym(portInfoSizeof, "snd_seq_port_info_sizeof") &&
      sym(portInfoSetClient, "snd_seq_port_info_set_client") &&
      sym(portInfoSetPort, "snd_seq_port_info_set_port") &&
      sym(portInfoGetPort, "snd_seq_port_info_get_port") &&
      sym(portInfoGetName, "snd_seq_port_info_get_name") &&
      sym(portInfoGetCapability, "snd_seq_port_info_get_capability") &&
      sym(queryNextPort, "snd_seq_query_next_port");
    if (!ok) err = "libasound missing sequencer symbols";
    return ok;
  }
  bool ensureOpen(std::string& err) {
    if (seq) return true;
    if (!lib && !load(err)) return false;
    // SND_SEQ_OPEN_OUTPUT = 1, nonblock = 1
    if (open(&seq, "default", 1, 1) < 0 || !seq) {
      err = "snd_seq_open failed (no /dev/snd/seq?)";
      seq = nullptr;
      return false;
    }
    setClientName(seq, "WingmanQOL");
    myClient = clientId(seq);
    myPort = createSimplePort(seq, "WingmanQOL Out",
                              kPortCapRead | kPortCapSubsRead, 1 << 20);
    if (myPort < 0) { err = "could not create sequencer port"; return false; }
    return true;
  }
};

struct Candidate {
  int client = -1; int port = -1;
  std::string clientName; std::string portName;
  int score = 0;
};

class AlsaMidiBackend : public MidiBackend {
 public:
  explicit AlsaMidiBackend(Logger* logger) : logger_(logger) {}
  ~AlsaMidiBackend() override {
    if (alsa_.seq && alsa_.close) alsa_.close(alsa_.seq);
    if (alsa_.lib) dlclose(alsa_.lib);
  }
  std::string name() const override { return "alsa-seq"; }

  // Discover stock's input port. Evidence: stock is a user client
  // (>=128) with In ports subscribed from External/USB MIDI. Score
  // candidates; never send to hardware/system/our own ports.
  bool discover(Candidate& best, std::vector<Candidate>& all,
                std::string& err) {
    std::lock_guard<std::mutex> lock(mutex_);
    return discoverUnlocked(best, all, err);
  }
  std::string debug_;
  bool discoverUnlocked(Candidate& best, std::vector<Candidate>& all,
                        std::string& err) {
    all.clear(); debug_.clear();
    if (!alsa_.ensureOpen(err)) return false;
    std::vector<char> cinfo(alsa_.clientInfoSizeof());
    alsa_.clientInfoSetClient(cinfo.data(), -1);
    while (alsa_.queryNextClient(alsa_.seq, cinfo.data()) >= 0) {
      int cid = alsa_.clientInfoGetClient(cinfo.data());
      const char* cname = alsa_.clientInfoGetName(cinfo.data());
      std::string clientName = cname ? cname : "";
      debug_ += " client" + std::to_string(cid) + ":" + clientName + ";";
      if (cid >= 128 && cid != alsa_.myClient) {
        std::vector<char> pinfo(alsa_.portInfoSizeof());
        alsa_.portInfoSetClient(pinfo.data(), cid);
        alsa_.portInfoSetPort(pinfo.data(), -1);
        while (alsa_.queryNextPort(alsa_.seq, pinfo.data()) >= 0) {
          unsigned cap = alsa_.portInfoGetCapability(pinfo.data());
          debug_ += " port" + std::to_string(alsa_.portInfoGetPort(pinfo.data())) + "cap" + std::to_string(cap) + ";";
          // Stock legacy input ports expose WRITE only (cap=2 on
          // unit, -we- in /proc); accept WRITE or SUBS_WRITE.
          if (!(cap & (kPortCapWrite | kPortCapSubsWrite))) continue;
          const char* pname = alsa_.portInfoGetName(pinfo.data());
          Candidate c;
          c.client = cid;
          c.port = alsa_.portInfoGetPort(pinfo.data());
          c.clientName = clientName;
          c.portName = pname ? pname : "";
          if (contains(clientName, "mpc")) c.score += 4;
          if (contains(c.portName, "in")) c.score += 2;
          if (contains(c.portName, "f_midi")) c.score += 3;  // USB route
          if (contains(c.portName, "external")) c.score += 1;
          if (contains(clientName, "wingman")) c.score -= 100;
          all.push_back(c);
        }
      }
    }
    if (all.empty()) { err = "no stock sequencer input port found"; (void)debug_; return false; }
    std::sort(all.begin(), all.end(),
              [](const Candidate& a, const Candidate& b) {
                if (a.score != b.score) return a.score > b.score;
                if (a.client != b.client) return a.client < b.client;
                return a.port < b.port;
              });
    best = all.front();
    return true;
  }

  bool send(const MidiEvent& ev, std::string* error) override {
    std::lock_guard<std::mutex> lock(mutex_);
    std::string err;
    Candidate best; std::vector<Candidate> all;
    if (!discoverUnlocked(best, all, err)) {
      if (error) *error = err;
      return false;
    }
    SeqEvent e{};
    e.queue = kQueueDirect;
    e.source = {static_cast<uint8_t>(alsa_.myClient),
                static_cast<uint8_t>(alsa_.myPort)};
    e.dest = {static_cast<uint8_t>(best.client),
              static_cast<uint8_t>(best.port)};
    switch (ev.kind) {
      case MidiEvent::Kind::NoteOn:
        e.type = kEvNoteOn;
        e.data.note = {static_cast<uint8_t>(ev.channel),
                       static_cast<uint8_t>(ev.data1),
                       static_cast<uint8_t>(ev.data2), 0, 0};
        break;
      case MidiEvent::Kind::NoteOff:
        e.type = kEvNoteOff;
        e.data.note = {static_cast<uint8_t>(ev.channel),
                       static_cast<uint8_t>(ev.data1), 0, 0, 0};
        break;
      case MidiEvent::Kind::ProgramChange:
        e.type = kEvPgmChange;
        e.data.control.channel = static_cast<uint8_t>(ev.channel);
        e.data.control.value = ev.data1;
        break;
      case MidiEvent::Kind::ControlChange:
        e.type = kEvController;
        e.data.control.channel = static_cast<uint8_t>(ev.channel);
        e.data.control.param = static_cast<uint32_t>(ev.data1);
        e.data.control.value = ev.data2;
        break;
      case MidiEvent::Kind::Start: e.type = kEvStart; break;
      case MidiEvent::Kind::Continue: e.type = kEvContinue; break;
      case MidiEvent::Kind::SongPosition:
        e.type = kEvSongPos;
        e.data.control.value = ev.data1 & 0x3FFF;
        break;
      case MidiEvent::Kind::Stop: e.type = kEvStop; break;
      case MidiEvent::Kind::Clock: e.type = kEvClock; break;
    }
    int rc = alsa_.eventOutputDirect(alsa_.seq, &e);
    if (rc < 0) {
      if (error) *error = "snd_seq_event_output_direct failed";
      return false;
    }
    return true;
  }

  Json status() override {
    Json j = Json::makeObject();
    j.set("backend", Json::makeString("alsa-seq"));
    Candidate best; std::vector<Candidate> all; std::string err;
    bool ok = discover(best, all, err);
    j.set("available", Json::makeBool(ok));
    j.set("stockClientFound", Json::makeBool(ok));
    if (ok) {
      j.set("stockClient", Json::makeNumber(best.client));
      j.set("stockClientName", Json::makeString(best.clientName));
      j.set("stockPort", Json::makeNumber(best.port));
      j.set("stockPortName", Json::makeString(best.portName));
      Json cands = Json::makeArray();
      for (auto& c : all) {
        Json cj = Json::makeObject();
        cj.set("client", Json::makeNumber(c.client));
        cj.set("clientName", Json::makeString(c.clientName));
        cj.set("port", Json::makeNumber(c.port));
        cj.set("portName", Json::makeString(c.portName));
        cands.arr.push_back(cj);
      }
      j.set("candidates", cands);
      j.set("detail", Json::makeString(
          "ALSA sequencer route to stock input port discovered"));
    } else {
      j.set("detail", Json::makeString(err));
    }
    return j;
  }

 private:
  Logger* logger_;
  Alsa alsa_;
  std::mutex mutex_;
};

}  // namespace

std::shared_ptr<MidiBackend> makeAlsaMidiBackend(Logger* logger) {
  return std::make_shared<AlsaMidiBackend>(logger);
}

}  // namespace wingman
