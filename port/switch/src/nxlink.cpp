// The log on a console. Sent by `nxlink -s darkcloud.nro`, the game sends stdout and stderr back to
// the computer that sent it and writes no log file. Started any other way, each line also goes to
// the system log manager (the lm service), which Atmosphère can keep, and to a new file in
// sdmc:/switch/chronicle/save/logs/ for every start (darkcloud_<date>_<time>.log), capped in size.
// That holds for an NRO from the Homebrew Menu and for an installed forwarder alike; the path is
// absolute because libnx calls userAppInit, and so opens the log, before it sets the working
// directory. A worker
// thread writes the file, since one SD card write can take tens of milliseconds. libnx calls
// userAppInit and userAppExit around main.

#include <arpa/inet.h>
#include <switch.h>
#include <sys/iosupport.h>
#include <sys/reent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "switch_main.hpp"
#include "switch_memory.hpp"

namespace {
int  g_socket = -1;
bool g_sockets = false;

// The logs folder inside the save folder, beside events.txt and town.txt. Written out in full
// because the log opens before libnx sets the working folder and before the save folder is known.
constexpr const char *kLogFolders[] = {
    "sdmc:/switch",
    "sdmc:/switch/chronicle",
    "sdmc:/switch/chronicle/save",
    "sdmc:/switch/chronicle/save/logs",
};
constexpr const char *kLogFolder = "sdmc:/switch/chronicle/save/logs";

// This run's log file, named when it opens: darkcloud_2026-11-28_22-38-05.log from the Switch's
// clock, or darkcloud_run_1.log, _2 and so on if the clock can't be read.
char g_log_path[160] = {};
// 32 MB, so a run that prints a lot still has room for the lines just before a hang.
constexpr std::size_t kLogFileLimit = std::size_t{32} << 20;

// lm's ILogService::OpenLogger and ILogger::Log, and the packet ILogger::Log takes: a 0x18-byte
// header followed by chunks, each a ULEB128 key, a ULEB128 size and the data. A message may span
// packets; the first carries the head flag and the last the tail flag.
constexpr std::uint32_t kOpenLogger = 0;
constexpr std::uint32_t kLog = 0;

enum class LogFlag : std::uint8_t {
    Head = 1 << 0,
    Tail = 1 << 1,
    LittleEndian = 1 << 2,
};

enum class LogChunk : std::uint8_t {
    SessionBegin = 0,
    Text = 2,
    ModuleName = 6,
    ProcessName = 10,
};

constexpr std::uint8_t kSeverityInfo = 1;

struct LogPacketHeader {
    std::uint64_t process_id; // filled in by lm
    std::uint64_t thread_id;
    std::uint8_t  flags;
    std::uint8_t  padding;
    std::uint8_t  severity;
    std::uint8_t  verbosity;
    std::uint32_t payload_size;
};

static_assert(sizeof(LogPacketHeader) == 0x18);

constexpr std::size_t kPacketSize = 0x400;
// Leaves room in a packet for the chunk's key and size.
constexpr std::size_t kLineSize = 0x300;

struct LogSink {
    Mutex mutex = {};
    // lm, written synchronously a line at a time.
    Service                logger = {};
    bool                   lm = false;
    std::vector<std::byte> packet;
    std::vector<char>      line;
    // The log file, written by the worker from pending.
    FILE             *file = nullptr;
    Thread            writer = {};
    bool              writer_running = false;
    CondVar           wake = {};
    std::vector<char> pending;
    std::size_t       accepted = 0;
    bool              stopping = false;
};

LogSink g_log;

std::size_t PutUleb128(std::span<std::byte> out, std::size_t value) {
    std::size_t size = 0;
    do {
        const auto low = static_cast<std::uint8_t>(value & 0x7F);
        value >>= 7;
        out[size++] = static_cast<std::byte>(low | (value != 0 ? 0x80 : 0));
    } while (value != 0);
    return size;
}

std::size_t PutChunk(std::span<std::byte> out, LogChunk key, std::span<const std::byte> data) {
    std::size_t size = PutUleb128(out, static_cast<std::size_t>(key));
    size += PutUleb128(out.subspan(size), data.size());
    std::ranges::copy(data, out.subspan(size).begin());
    return size + data.size();
}

std::span<const std::byte> Bytes(std::string_view text) { return std::as_bytes(std::span(text)); }

using Chunk = std::pair<LogChunk, std::span<const std::byte>>;

// One packet holding a whole message.
void SendPacket(std::span<const Chunk> chunks) {
    std::span<std::byte> payload = std::span(g_log.packet).subspan(sizeof(LogPacketHeader));
    std::size_t          size = 0;
    for (const auto &[key, data] : chunks) {
        size += PutChunk(payload.subspan(size), key, data);
    }
    std::uint64_t thread_id = 0;
    static_cast<void>(svcGetThreadId(&thread_id, CUR_THREAD_HANDLE));
    constexpr auto        kFlags = static_cast<std::uint8_t>(static_cast<std::uint8_t>(LogFlag::Head) |
                                                             static_cast<std::uint8_t>(LogFlag::Tail) |
                                                             static_cast<std::uint8_t>(LogFlag::LittleEndian));
    const LogPacketHeader header = {
        .process_id = 0,
        .thread_id = thread_id,
        .flags = kFlags,
        .padding = 0,
        .severity = kSeverityInfo,
        .verbosity = 0,
        .payload_size = static_cast<std::uint32_t>(size),
    };
    std::memcpy(g_log.packet.data(), &header, sizeof(header));
    static_cast<void>(serviceDispatch(&g_log.logger, kLog,
                                      .buffer_attrs = {
                                          SfBufferAttr_In | SfBufferAttr_HipcAutoSelect
    },
                                      .buffers = {{g_log.packet.data(), sizeof(header) + size}}));
}

void SendLine() {
    if (g_log.line.empty()) {
        return;
    }
    const Chunk text[] = {
        {LogChunk::Text, std::as_bytes(std::span(g_log.line))}
    };
    SendPacket(text);
    g_log.line.clear();
}

void OpenLogManager() {
    Service service;
    if (R_FAILED(smGetService(&service, "lm"))) {
        return;
    }
    const std::uint64_t pid_placeholder = 0;
    const Result        result = serviceDispatchIn(&service, kOpenLogger, pid_placeholder, .in_send_pid = true,
                                                   .out_num_objects = 1, .out_objects = &g_log.logger);
    serviceClose(&service);
    if (R_FAILED(result)) {
        return;
    }
    g_log.lm = true;
    g_log.packet.resize(kPacketSize);
    g_log.line.reserve(kLineSize);
    constexpr std::byte session{1};
    const Chunk         begin[] = {
        {LogChunk::SessionBegin, std::span(&session, 1)},
        {LogChunk::ModuleName, Bytes("darkcloud")},
        {LogChunk::ProcessName, Bytes("darkcloud")},
    };
    SendPacket(begin);
}

// Closes the log file and opens it again for appending. The SD card only keeps a file's new
// length once the file is closed, so without this a game that hangs and is switched off leaves
// darkcloud.log empty. Called without the mutex held, since it can take tens of milliseconds.
void ReopenLogFile() {
    if (g_log.file != nullptr) {
        std::fclose(g_log.file);
    }
    g_log.file = std::fopen(g_log_path, "a");
}

void WriteFile(void *) {
    // How long the worker waits after the last write before closing the file, and the longest a
    // steady stream of lines goes without one.
    constexpr u64 kQuietNs = 250'000'000ULL;
    constexpr u64 kLongestNs = 1'000'000'000ULL;

    std::vector<char> batch;
    bool              unsaved = false;
    u64               saved_tick = armGetSystemTick();
    mutexLock(&g_log.mutex);
    for (;;) {
        while (g_log.pending.empty() && !g_log.stopping) {
            if (!unsaved) {
                condvarWait(&g_log.wake, &g_log.mutex);
                continue;
            }

            static_cast<void>(condvarWaitTimeout(&g_log.wake, &g_log.mutex, kQuietNs));

            if (g_log.pending.empty() && !g_log.stopping) {
                mutexUnlock(&g_log.mutex);
                ReopenLogFile();
                saved_tick = armGetSystemTick();
                unsaved = false;
                mutexLock(&g_log.mutex);
            }
        }
        if (g_log.pending.empty()) {
            break;
        }
        batch.swap(g_log.pending);
        mutexUnlock(&g_log.mutex);

        if (g_log.file != nullptr) {
            std::fwrite(batch.data(), 1, batch.size(), g_log.file);
            std::fflush(g_log.file);
            unsaved = true;
        }

        batch.clear();

        if (unsaved && armTicksToNs(armGetSystemTick() - saved_tick) >= kLongestNs) {
            ReopenLogFile();
            saved_tick = armGetSystemTick();
            unsaved = false;
        }

        mutexLock(&g_log.mutex);
    }
    mutexUnlock(&g_log.mutex);
}

// The file takes the first kLogFileLimit bytes of a run, then a line saying it stopped.
void QueueFile(const char *data, std::size_t size) {
    if (g_log.accepted >= kLogFileLimit) {
        return;
    }
    const std::size_t taken = std::min(size, kLogFileLimit - g_log.accepted);
    g_log.pending.insert(g_log.pending.end(), data, data + taken);
    g_log.accepted += taken;
    if (g_log.accepted >= kLogFileLimit) {
        constexpr std::string_view kStopped = "\nlog: this file reached its 32 MB limit; later lines go to lm only\n";
        g_log.pending.insert(g_log.pending.end(), kStopped.begin(), kStopped.end());
    }
    condvarWakeOne(&g_log.wake);
}

// stdout and stderr.
ssize_t WriteLog(struct _reent *, void *, const char *data, size_t size) {
    mutexLock(&g_log.mutex);
    if (g_log.writer_running) {
        QueueFile(data, size);
    }
    if (g_log.lm) {
        for (std::size_t i = 0; i < size; ++i) {
            g_log.line.push_back(data[i]);
            if (data[i] == '\n' || g_log.line.size() == kLineSize) {
                SendLine();
            }
        }
    }
    mutexUnlock(&g_log.mutex);
    return static_cast<ssize_t>(size);
}

const devoptab_t g_log_devoptab = {
    .name = "log",
    .write_r = WriteLog,
};

// Picks this run's log file name. Every start gets its own file, so earlier runs are kept.
void NameLogFile() {
    TimeCalendarTime time = {};
    bool             have_time = false;

    if (R_SUCCEEDED(timeInitialize())) {
        u64 seconds = 0;

        if (R_SUCCEEDED(timeGetCurrentTime(TimeType_LocalSystemClock, &seconds))) {
            TimeCalendarAdditionalInfo info = {};
            have_time = R_SUCCEEDED(timeToCalendarTimeWithMyRule(seconds, &time, &info));
        }
    }

    if (have_time) {
        std::snprintf(g_log_path, sizeof(g_log_path), "%s/darkcloud_%04d-%02d-%02d_%02d-%02d-%02d.log", kLogFolder,
                      time.year, time.month, time.day, time.hour, time.minute, time.second);

        struct stat existing = {};

        if (stat(g_log_path, &existing) != 0) {
            return;
        }
    }

    // No clock, or a file of that name already there: the first free run number.
    for (int run = 1; run < 100000; ++run) {
        std::snprintf(g_log_path, sizeof(g_log_path), "%s/darkcloud_run_%d.log", kLogFolder, run);

        struct stat existing = {};

        if (stat(g_log_path, &existing) != 0) {
            return;
        }
    }
}

void OpenLogFile() {
    for (const char *folder : kLogFolders) {
        static_cast<void>(mkdir(folder, 0777));
    }

    NameLogFile();
    g_log.file = std::fopen(g_log_path, "w");
    if (g_log.file == nullptr) {
        return;
    }
    // The writer runs on core 2, away from the game thread (core 0) and the render thread (core 1),
    // at normal priority, so a game thread stuck in a loop can't starve it and the last lines before
    // a hang still reach the card. If core 2 isn't ours, it shares the default core as before.
    constexpr int kWriterPriority = 0x2C;
    constexpr int kWriterCore = 2;
    Result        created = threadCreate(&g_log.writer, WriteFile, nullptr, nullptr, 0x4000, kWriterPriority, kWriterCore);

    if (R_FAILED(created)) {
        created = threadCreate(&g_log.writer, WriteFile, nullptr, nullptr, 0x4000, kWriterPriority, -2);
    }

    if (R_FAILED(created)) {
        std::fclose(g_log.file);
        g_log.file = nullptr;
        return;
    }
    g_log.writer_running = R_SUCCEEDED(threadStart(&g_log.writer));
    if (!g_log.writer_running) {
        threadClose(&g_log.writer);
        std::fclose(g_log.file);
        g_log.file = nullptr;
    }
}

void OpenLog() {
    mutexInit(&g_log.mutex);
    condvarInit(&g_log.wake);
    OpenLogManager();
    OpenLogFile();
    devoptab_list[STD_OUT] = &g_log_devoptab;
    devoptab_list[STD_ERR] = &g_log_devoptab;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
}

void CloseLog() {
    mutexLock(&g_log.mutex);
    if (g_log.lm) {
        SendLine();
        serviceClose(&g_log.logger);
        g_log.lm = false;
    }
    const bool writer = g_log.writer_running;
    g_log.writer_running = false;
    g_log.stopping = true;
    condvarWakeAll(&g_log.wake);
    mutexUnlock(&g_log.mutex);
    if (writer) {
        threadWaitForExit(&g_log.writer);
        threadClose(&g_log.writer);

        if (g_log.file != nullptr) {
            std::fclose(g_log.file);
        }

        g_log.file = nullptr;
    }
}
} // namespace

namespace dc::platform {

void SwitchDisplaySize(int &width, int &height) {
    const bool handheld = appletGetOperationMode() == AppletOperationMode_Handheld;
    width = handheld ? 1280 : 1920;
    height = handheld ? 720 : 1080;
}

void SwitchLogClocks() {
    const bool               handheld = appletGetOperationMode() == AppletOperationMode_Handheld;
    const ApmPerformanceMode mode = appletGetPerformanceMode();
    std::uint32_t            configuration = 0;
    if (R_SUCCEEDED(apmInitialize())) {
        if (R_FAILED(apmGetPerformanceConfiguration(mode, &configuration))) {
            configuration = 0;
        }
        apmExit();
    }
    std::fprintf(stderr, "switch: operation %s, performance mode %d, configuration 0x%08x\n",
                 handheld ? "handheld" : "console", static_cast<int>(mode), static_cast<unsigned>(configuration));
}

void SwitchShowMissingData() {
    consoleInit(nullptr);
    constexpr std::string_view message =
        "Missing game data. Place data.zip in the switch/chronicle/ folder in your SD card.\n"
        "Press + to exit.\n";
    // stdout may already point to the log file or nxlink socket.
    devoptab_list[STD_OUT]->write_r(_REENT, nullptr, message.data(), message.size());
    consoleUpdate(nullptr);

    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    while (appletMainLoop()) {
        padUpdate(&pad);
        if ((padGetButtonsDown(&pad) & HidNpadButton_Plus) != 0) {
            break;
        }
        consoleUpdate(nullptr);
    }
    consoleExit(nullptr);
}

} // namespace dc::platform

extern "C" void userAppInit() {
    if (__nxlink_host.s_addr != 0 && R_SUCCEEDED(socketInitializeDefault())) {
        g_sockets = true;
        g_socket = nxlinkStdio();
        if (g_socket >= 0) {
            return;
        }
    }
    OpenLog();
}

extern "C" void userAppExit() {
    dc::platform::SwitchRestoreMemoryGuards();
    CloseLog();
    if (g_socket >= 0) {
        close(g_socket);
    }
    if (g_sockets) {
        socketExit();
    }
}
