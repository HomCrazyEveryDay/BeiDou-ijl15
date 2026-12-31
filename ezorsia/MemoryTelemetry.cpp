#include "stdafx.h"
#include "MemoryTelemetry.h"
#include "MemoryStatus.h"
#include "ClientLog.h"

#include <mmsystem.h>
#include <dsound.h>
#include <intrin.h>

namespace {
constexpr DWORD kDefaultIntervalSeconds = 60;
constexpr DWORD kMinimumIntervalSeconds = 10;
constexpr DWORD kMaximumIntervalSeconds = 3600;
// Below these thresholds the next allocation spike can fail outright:
// sample faster and periodically record which allocations hold the space.
constexpr ULONGLONG kLowFreeBytes = 768 * MemoryStatus::kMiB;
constexpr ULONGLONG kLowLargestFreeBytes = 256 * MemoryStatus::kMiB;
constexpr DWORD kLowIntervalSeconds = 15;
constexpr ULONGLONG kTopDetailIntervalMs = 10 * 60 * 1000;

// Inspect the Sound_DX8 waiter only for diagnostics (BEIDOU_SOUND_DIAG=1).
constexpr DWORD kSoundTimestamp = 0x4B7C1425;
constexpr DWORD kSoundImageSize = 0x24000;
constexpr DWORD kSoundEnginePtrRva = 0x1F8E0;
constexpr DWORD kSoundActiveCountRva = 0x1F8A0;
constexpr DWORD kSoundStateVtableRva = 0x199F4;
constexpr unsigned kSoundMaxScanNodes = 256;
constexpr unsigned kSoundMaxInspectBuffers = 24;
constexpr unsigned kSoundMaxDetailLines = 8;
constexpr unsigned kSoundMaxDetailRounds = 300;
constexpr unsigned kSoundTrackSlots = 64;

DWORD g_intervalSeconds = kDefaultIntervalSeconds;
ULONGLONG g_startTick = 0;
bool g_soundDiagEnabled = false;

struct SoundSnapshotItem {
    unsigned index = 0;
    HANDLE eventHandle = nullptr;
    DWORD deadline = 0;
    DWORD vtRva = 0;
    int loop = 0;
    DWORD streaming = 0;
    DWORD fadeFlag = 0;
    int selfChain = 0;
    DWORD pcmBytes = 0;
    DWORD chunkBytes = 0;
    DWORD poolCount = 0;
    void* state = nullptr;
    void* decoder = nullptr;
    IDirectSoundBuffer* buffer = nullptr;
    DWORD status = 0;
    HRESULT statusHr = S_OK;
    DWORD playCur = 0;
    DWORD writeCur = 0;
    HRESULT posHr = S_OK;
    DWORD capsFlags = 0;
    DWORD bufBytes = 0;
    LONG volume = 0;
    HRESULT volHr = S_OK;
};

struct SoundTrackEntry {
    IDirectSoundBuffer* buffer = nullptr;
    void* state = nullptr;
    HANDLE eventHandle = nullptr;
    DWORD lastPlayCur = 0;
    ULONGLONG firstSeenTick = 0;
    bool valid = false;
};

struct SoundDiagState {
    DWORD lastQueue = 0;
    DWORD lastInternal = 0;
    unsigned detailRounds = 0;
    unsigned lockBusyCount = 0;
    unsigned faultCount = 0;
    SoundTrackEntry tracked[kSoundTrackSlots]{};
};

SoundDiagState g_soundDiag;

bool ReadSoundDiagEnabled()
{
    WCHAR value[8]{};
    const DWORD length = GetEnvironmentVariableW(L"BEIDOU_SOUND_DIAG", value, ARRAYSIZE(value));
    return length == 1 && value[0] == L'1';
}

bool MatchesSoundModule(const BYTE* base)
{
    __try {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0x40 || dos->e_lfanew > 0x1000) return false;
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
        return nt->Signature == IMAGE_NT_SIGNATURE
            && nt->FileHeader.Machine == IMAGE_FILE_MACHINE_I386
            && nt->FileHeader.TimeDateStamp == kSoundTimestamp
            && nt->OptionalHeader.SizeOfImage == kSoundImageSize;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryAcquireSoundLock(LONG* ownerSlot, LONG* depthSlot)
{
    const LONG self = static_cast<LONG>(reinterpret_cast<DWORD_PTR>(NtCurrentTeb()));
    for (int attempt = 0; attempt < 4; ++attempt) {
        const LONG prev = InterlockedCompareExchange(ownerSlot, self, 0);
        if (prev == 0) {
            *depthSlot = 1;
            return true;
        }
        if (prev == self) return false;
        SwitchToThread();
    }
    return false;
}

void ReleaseSoundLock(LONG* ownerSlot, LONG* depthSlot)
{
    *depthSlot = 0;
    _ReadWriteBarrier();
    InterlockedExchange(ownerSlot, 0);
}

void UpdateTrackedBuffer(const SoundSnapshotItem& item, ULONGLONG now,
    bool& hasPrev, long& curDelta, ULONGLONG& seenSec)
{
    hasPrev = false;
    curDelta = 0;
    seenSec = 0;
    int freeSlot = -1;
    int oldestSlot = 0;
    ULONGLONG oldestTick = ~0ull;
    for (unsigned i = 0; i < kSoundTrackSlots; ++i) {
        auto& slot = g_soundDiag.tracked[i];
        if (slot.valid && slot.buffer == item.buffer && slot.state == item.state && slot.eventHandle == item.eventHandle) {
            hasPrev = true;
            curDelta = static_cast<long>(item.playCur - slot.lastPlayCur);
            seenSec = (now >= slot.firstSeenTick) ? (now - slot.firstSeenTick) / 1000 : 0;
            slot.lastPlayCur = item.playCur;
            return;
        }
        if (!slot.valid && freeSlot < 0) freeSlot = static_cast<int>(i);
        if (slot.valid && slot.firstSeenTick < oldestTick) {
            oldestTick = slot.firstSeenTick;
            oldestSlot = static_cast<int>(i);
        }
    }
    const int target = freeSlot >= 0 ? freeSlot : oldestSlot;
    g_soundDiag.tracked[target] = SoundTrackEntry{item.buffer, item.state, item.eventHandle, item.playCur, now, true};
}

void ReleaseCollectedBuffers(SoundSnapshotItem* items, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        if (items[i].buffer) {
            __try { items[i].buffer->Release(); }
            __except (EXCEPTION_EXECUTE_HANDLER) { ++g_soundDiag.faultCount; }
            items[i].buffer = nullptr;
        }
    }
}

bool CaptureSoundSnapshot(DWORD& outQueue, bool& outGrew)
{
    outQueue = 0;
    outGrew = false;
    if (!g_soundDiagEnabled) return false;
    HMODULE module = GetModuleHandleW(L"Sound_DX8.dll");
    if (!module) return false;
    const auto* base = reinterpret_cast<const BYTE*>(module);
    if (!MatchesSoundModule(base)) return false;

    BYTE* engine = nullptr;
    BYTE* waiter = nullptr;
    DWORD internalCount = 0;
    DWORD globalFocus = 0;
    DWORD bufSize = 0;
    DWORD chunkSize = 0;
    DWORD predecLimit = 0;
    HWND sndHwnd = nullptr;
    IDirectSound8* ds = nullptr;
    DWORD workerTid = 0;
    DWORD stopping = 0;
    DWORD listRev = 0;
    DWORD queueCount = 0;
    DWORD waitedCount = 0;
    DWORD waitedRev = 0;
    const DWORD nowTick32 = GetTickCount();
    const ULONGLONG nowTick64 = GetTickCount64();

    __try {
        engine = *reinterpret_cast<BYTE* const*>(base + kSoundEnginePtrRva);
        internalCount = *reinterpret_cast<const DWORD*>(base + kSoundActiveCountRva);
        if (!engine) return false;
        ds = *reinterpret_cast<IDirectSound8**>(engine + 0x0C);
        sndHwnd = *reinterpret_cast<HWND*>(engine + 0x10);
        globalFocus = *reinterpret_cast<DWORD*>(engine + 0x18);
        bufSize = *reinterpret_cast<DWORD*>(engine + 0x30);
        chunkSize = *reinterpret_cast<DWORD*>(engine + 0x34);
        predecLimit = *reinterpret_cast<DWORD*>(engine + 0x38);
        waiter = *reinterpret_cast<BYTE**>(engine + 0x48);
        if (waiter) {
            workerTid = *reinterpret_cast<DWORD*>(waiter + 0x04);
            stopping = *reinterpret_cast<DWORD*>(waiter + 0x14);
            listRev = *reinterpret_cast<DWORD*>(waiter + 0x1C);
            queueCount = *reinterpret_cast<DWORD*>(waiter + 0x40);
            waitedRev = *reinterpret_cast<DWORD*>(waiter + 0x50);
            waitedCount = *reinterpret_cast<DWORD*>(waiter + 0x54);
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        ++g_soundDiag.faultCount;
        return false;
    }

    const HWND fgHwnd = GetForegroundWindow();
    const int fg = (sndHwnd && fgHwnd == sndHwnd) ? 1 : 0;
    const int iconic = (sndHwnd && IsIconic(sndHwnd)) ? 1 : 0;
    const int dQueue = static_cast<int>(queueCount) - static_cast<int>(g_soundDiag.lastQueue);
    const int dInternal = static_cast<int>(internalCount) - static_cast<int>(g_soundDiag.lastInternal);
    outQueue = queueCount;
    outGrew = dQueue > 0 || queueCount >= 8;
    const bool shouldInspect = waiter && (queueCount >= 4 || (queueCount >= 2 && dQueue != 0));

    unsigned scanned = 0, dlInf = 0, dlFinite = 0, dlExpired = 0;
    unsigned vtMatch = 0, vtOther = 0, selfChain = 0;
    unsigned loopNeg1 = 0, loop0 = 0, loop1 = 0, stream0 = 0, stream1 = 0, bufNull = 0;
    unsigned collected = 0;
    int lockAcquired = 0;
    SoundSnapshotItem items[kSoundMaxInspectBuffers]{};

    if (shouldInspect) {
        auto* ownerSlot = reinterpret_cast<LONG*>(waiter + 0x0C);
        auto* depthSlot = reinterpret_cast<LONG*>(waiter + 0x10);
        if (TryAcquireSoundLock(ownerSlot, depthSlot)) {
            lockAcquired = 1;
            __try {
                // Re-read queue head while holding the waiter lock.
                const BYTE* node = *reinterpret_cast<BYTE* const*>(waiter + 0x44);
                const unsigned maxItems = kSoundMaxInspectBuffers;
                while (node && scanned < kSoundMaxScanNodes) {
                    const BYTE* entry = *reinterpret_cast<BYTE* const*>(node + 0x04);
                    if (entry) {
                        const HANDLE ev = *reinterpret_cast<const HANDLE*>(entry + 0x08);
                        const DWORD dl = *reinterpret_cast<const DWORD*>(entry + 0x10);
                        if (dl == 0xFFFFFFFFu) {
                            ++dlInf;
                        } else {
                            ++dlFinite;
                            if (static_cast<long>(dl - nowTick32) <= 0) ++dlExpired;
                        }
                        const BYTE* cb = *reinterpret_cast<BYTE* const*>(entry + 0x04);
                        BYTE* state = nullptr;
                        DWORD vtRva = 0;
                        if (cb) {
                            state = *reinterpret_cast<BYTE* const*>(cb + 0x14);
                            if (state) {
                                const DWORD vt = *reinterpret_cast<const DWORD*>(state);
                                if (vt >= reinterpret_cast<DWORD>(base) && vt < reinterpret_cast<DWORD>(base) + kSoundImageSize)
                                    vtRva = vt - reinterpret_cast<DWORD>(base);
                            }
                        }
                        if (vtRva == kSoundStateVtableRva) {
                            ++vtMatch;
                            const int loop = *reinterpret_cast<const int*>(state + 0x2C);
                            const void* chain = *reinterpret_cast<void* const*>(state + 0x30);
                            const DWORD fadeFlag = *reinterpret_cast<const DWORD*>(state + 0x3C);
                            BYTE* decoder = *reinterpret_cast<BYTE* const*>(state + 0x64);
                            auto* buf = *reinterpret_cast<IDirectSoundBuffer* const*>(state + 0x68);
                            const DWORD streaming = *reinterpret_cast<const DWORD*>(state + 0x74);
                            const int isSelf = (chain == state) ? 1 : 0;
                            if (isSelf) ++selfChain;
                            if (loop == -1) ++loopNeg1;
                            else if (loop == 0) ++loop0;
                            else if (loop == 1) ++loop1;
                            if (streaming == 0) ++stream0;
                            else ++stream1;
                            if (!buf) ++bufNull;
                            // Sample first 8 plus every 8th thereafter to observe both head and backlog.
                            const bool want = collected < maxItems && (scanned < 8 || (scanned % 8 == 0));
                            if (want) {
                                auto& dst = items[collected];
                                dst.index = scanned;
                                dst.eventHandle = ev;
                                dst.deadline = dl;
                                dst.vtRva = vtRva;
                                dst.loop = loop;
                                dst.streaming = streaming;
                                dst.fadeFlag = fadeFlag;
                                dst.selfChain = isSelf;
                                dst.state = state;
                                dst.decoder = decoder;
                                if (decoder) {
                                    dst.pcmBytes = *reinterpret_cast<const DWORD*>(decoder + 0x14);
                                    dst.chunkBytes = *reinterpret_cast<const DWORD*>(decoder + 0x18);
                                    dst.poolCount = *reinterpret_cast<const DWORD*>(decoder + 0x48);
                                }
                                if (buf) {
                                    buf->AddRef();
                                    dst.buffer = buf;
                                }
                                ++collected;
                            }
                        } else {
                            ++vtOther;
                        }
                    }
                    ++scanned;
                    const BYTE* prev = node - 0x10;
                    const BYTE* next = *reinterpret_cast<BYTE* const*>(prev + 0x04);
                    node = next ? (next + 0x10) : nullptr;
                }
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                ++g_soundDiag.faultCount;
            }
            ReleaseSoundLock(ownerSlot, depthSlot);
        } else {
            ++g_soundDiag.lockBusyCount;
        }
    }

    // Query DirectSound buffer state completely outside Sound_DX8's spinlock.
    unsigned stStopped = 0, stPlaying = 0, stLost = 0, stLooping = 0, stErr = 0;
    for (unsigned i = 0; i < collected; ++i) {
        auto& it = items[i];
        if (!it.buffer) continue;
        __try {
            it.statusHr = it.buffer->GetStatus(&it.status);
            if (SUCCEEDED(it.statusHr)) {
                if (it.status == 0) ++stStopped;
                else {
                    if (it.status & DSBSTATUS_PLAYING) ++stPlaying;
                    if (it.status & DSBSTATUS_BUFFERLOST) ++stLost;
                    if (it.status & DSBSTATUS_LOOPING) ++stLooping;
                }
            } else {
                ++stErr;
            }
            it.posHr = it.buffer->GetCurrentPosition(&it.playCur, &it.writeCur);
            DSBCAPS caps{sizeof(caps)};
            if (SUCCEEDED(it.buffer->GetCaps(&caps))) {
                it.capsFlags = caps.dwFlags;
                it.bufBytes = caps.dwBufferBytes;
            }
            it.volHr = it.buffer->GetVolume(&it.volume);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            ++g_soundDiag.faultCount;
            it.statusHr = E_FAIL;
            ++stErr;
        }
    }

    ClientLog::Append(ClientLog::Component::Memory,
        "sound_diag q=%lu dQ=%d waited=%lu internal=%lu dInt=%d gf=%lu fg=%d iconic=%d ds=%p hwnd=%p fgHwnd=%p bufSz=%lu chunkSz=%lu predec=%lu workerTid=%lu stopping=%lu rev=%lu waitedRev=%lu lock=%d busy=%u faults=%u scan=%u inf=%u fin=%u exp=%u vtOk=%u vtOther=%u self=%u lpN1=%u lp0=%u lp1=%u str0=%u str1=%u bufNull=%u insp=%u stStop=%u stPlay=%u stLost=%u stLoop=%u stErr=%u",
        queueCount, dQueue, waitedCount, internalCount, dInternal, globalFocus, fg, iconic,
        ds, sndHwnd, fgHwnd, bufSize, chunkSize, predecLimit, workerTid, stopping, listRev, waitedRev,
        lockAcquired, g_soundDiag.lockBusyCount, g_soundDiag.faultCount,
        scanned, dlInf, dlFinite, dlExpired, vtMatch, vtOther, selfChain,
        loopNeg1, loop0, loop1, stream0, stream1, bufNull,
        collected, stStopped, stPlaying, stLost, stLooping, stErr);

    const bool logDetail = collected > 0 && g_soundDiag.detailRounds < kSoundMaxDetailRounds
        && (queueCount >= 8 || dQueue >= 2 || stStopped > 0 || stLost > 0 || stErr > 0);
    if (logDetail) {
        ++g_soundDiag.detailRounds;
        unsigned emitted = 0;
        for (unsigned pass = 0; pass < 2 && emitted < kSoundMaxDetailLines; ++pass) {
            for (unsigned i = 0; i < collected && emitted < kSoundMaxDetailLines; ++i) {
                const auto& it = items[i];
                const bool interesting = (it.status == 0) || (it.status & DSBSTATUS_BUFFERLOST) || FAILED(it.statusHr);
                if (pass == 0 && !interesting) continue;
                if (pass == 1 && interesting) continue;
                bool hasPrev = false;
                long curDelta = 0;
                ULONGLONG seenSec = 0;
                if (it.buffer) UpdateTrackedBuffer(it, nowTick64, hasPrev, curDelta, seenSec);
                ClientLog::Append(ClientLog::Component::Memory,
                    "sound_entry round=%u idx=%u ev=%p dl=%08lX stHr=%08lX st=%02lX playCur=%lu hasPrev=%d curDelta=%ld seenSec=%llu writeCur=%lu bufBytes=%lu caps=%08lX vol=%ld lp=%d str=%lu fade=%lu self=%d pcm=%lu chunk=%lu pool=%lu dec=%p state=%p buf=%p",
                    g_soundDiag.detailRounds, it.index, it.eventHandle, it.deadline,
                    static_cast<unsigned long>(it.statusHr), it.status, it.playCur,
                    hasPrev ? 1 : 0, curDelta, seenSec, it.writeCur, it.bufBytes, it.capsFlags,
                    it.volume, it.loop, it.streaming, it.fadeFlag, it.selfChain,
                    it.pcmBytes, it.chunkBytes, it.poolCount, it.decoder, it.state, it.buffer);
                ++emitted;
            }
        }
    }

    ReleaseCollectedBuffers(items, collected);
    g_soundDiag.lastQueue = queueCount;
    g_soundDiag.lastInternal = internalCount;
    return true;
}

DWORD ReadIntervalSeconds()
{
    WCHAR value[16]{};
    const DWORD length = GetEnvironmentVariableW(L"BEIDOU_MEMORY_TELEMETRY_SECONDS", value, ARRAYSIZE(value));
    if (length == 0 || length >= ARRAYSIZE(value)) return kDefaultIntervalSeconds;
    WCHAR* end = nullptr;
    const unsigned long parsed = wcstoul(value, &end, 10);
    if (end == value || *end != L'\0') return kDefaultIntervalSeconds;
    if (parsed == 0) return 0;
    if (parsed < kMinimumIntervalSeconds) return kMinimumIntervalSeconds;
    return parsed > kMaximumIntervalSeconds ? kMaximumIntervalSeconds : parsed;
}

void WriteTop(const MemoryStatus::Snapshot& snapshot)
{
    for (unsigned i = 0; i < snapshot.topCount; ++i) {
        char line[512]{};
        MemoryStatus::FormatAllocation(snapshot.top[i], line, ARRAYSIZE(line));
        ClientLog::Append(ClientLog::Component::Memory, "memory_top index=%u %s", i, line);
    }
}

DWORD WINAPI SampleLoop(LPVOID)
{
    ULONGLONG lastTopDetail = 0;
    bool topWritten = false;
    ULONGLONG minimumLargestFree = ~0ull;
    for (;;) {
        MemoryStatus::Snapshot snapshot;
        MemoryStatus::Capture(snapshot);
        char summary[512]{};
        MemoryStatus::FormatSummary(snapshot, summary, ARRAYSIZE(summary));
        if (snapshot.largestFree < minimumLargestFree) minimumLargestFree = snapshot.largestFree;
        const ULONGLONG now = GetTickCount64();
        const bool low = snapshot.valid
            && (snapshot.freeBytes < kLowFreeBytes || snapshot.largestFree < kLowLargestFreeBytes);
        ClientLog::Append(ClientLog::Component::Memory, "memory_sample sinceStartSec=%llu low=%d minLargestFreeMiB=%llu %s",
            (now - g_startTick) / 1000, low ? 1 : 0, minimumLargestFree / MemoryStatus::kMiB, summary);
        DWORD soundQueue = 0;
        bool soundFast = false;
        CaptureSoundSnapshot(soundQueue, soundFast);
        // First sample after login shows the baseline; later ones only while space is tight.
        if (!topWritten || (low && now - lastTopDetail >= kTopDetailIntervalMs)) {
            WriteTop(snapshot);
            topWritten = true;
            lastTopDetail = now;
        }
        const DWORD seconds = (low || soundFast) && g_intervalSeconds > kLowIntervalSeconds
            ? kLowIntervalSeconds : g_intervalSeconds;
        Sleep(seconds * 1000);
    }
}
}

void MemoryTelemetry::Start()
{
    g_intervalSeconds = ReadIntervalSeconds();
    g_soundDiagEnabled = ReadSoundDiagEnabled();
    g_startTick = GetTickCount64();
    HANDLE thread = nullptr;
    if (g_intervalSeconds != 0) {
        thread = CreateThread(nullptr, 64 * 1024, SampleLoop, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
        if (thread) {
            SetThreadPriority(thread, THREAD_PRIORITY_BELOW_NORMAL);
            CloseHandle(thread);
        }
    }
    ClientLog::Emergency("memory_telemetry_config enabled=%d intervalSec=%lu lowIntervalSec=%lu soundDiag=%d started=%d",
        g_intervalSeconds != 0 ? 1 : 0, g_intervalSeconds, kLowIntervalSeconds, g_soundDiagEnabled ? 1 : 0, thread ? 1 : 0);
}
