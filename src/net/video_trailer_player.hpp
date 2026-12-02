#pragma once

#include "system/vita_mutex.hpp"

#include <vitaGL.h>
#include <psp2/avplayer.h>
#include <psp2/kernel/threadmgr.h>

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace ps5 {

enum class VideoTrailerState {
    Idle = 0,
    Searching,
    Buffering,
    Playing,
    Unavailable
};

// Native PS Vita hardware H.264 trailer player (SceAvPlayer -> VitaGL texture)
// Runs YouTube/Invidious/Piped MP4 resolution + download on a background thread
// and uploads decoded NV12 frames into a GL_RGBA texture inside the Game Hub.
class VideoTrailerPlayer {
public:
    VideoTrailerPlayer() = default;
    ~VideoTrailerPlayer();

    void startForGame(const std::string& cacheKey,
                      const std::string& title,
                      const std::string& platformTag,
                      const std::string& knownVideoId = "");

    // Must be called when leaving Game Hub (stops network, SceAvPlayer, audio & GL texture)
    void stop();

    // Must be called once per frame on the VitaGL render thread while Game Hub is open
    void updateOnRenderThread();

    // Mute/unmute hardware audio (muted while browsing hero, unmuted when modal is open)
    void setAudioEnabled(bool enabled) { audioEnabled_.store(enabled); }
    bool isAudioEnabled() const { return audioEnabled_.load(); }

    // Playback transport controls for the in-app trailer modal
    void togglePause();
    void setPaused(bool paused);
    bool isPaused() const { return paused_.load(); }
    void seekRelativeMs(int64_t deltaMs);
    uint64_t currentTimeMs() const;
    uint64_t durationMs() const { return durationMs_.load(); }

    VideoTrailerState state() const { return state_.load(); }
    GLuint textureId() const { return videoTex_; }
    int videoWidth() const { return texW_; }
    int videoHeight() const { return texH_; }
    bool hasFrame() const { return videoTex_ != 0 && hasFrame_; }

    std::string activeVideoId() const;
    std::string statusLabel() const;
    std::string lastError() const;

private:
    static int workerThreadEntry(SceSize args, void* argp);
    static int audioThreadEntry(SceSize args, void* argp);
    static int prefetchThreadEntry(SceSize args, void* argp);
    void runWorker();
    void runAudioLoop();
    void runPrefetchLoop();

    bool resolveStreamMp4Url(const std::string& videoId, std::string& outMp4Url, std::string& outAudioUrl);
    bool runHwVideodecLoop(const std::string& streamUrl, const std::string& audioUrl, std::string& outErr);
    void closeAvPlayerLocked();
    void ensureSysmoduleLoaded();
    void releaseGlTexture();

    static bool isValidAvHandle(SceAvPlayerHandle h) {
        const uint32_t u = static_cast<uint32_t>(h);
        return u != 0 && u != 0xFFFFFFFFU && (u & 0xFFFF0000U) != 0x806A0000U;
    }

    // Pure RAM streaming callbacks with 256 KB read-ahead buffer (zero ux0: disk writes)
    static int avFileOpen(void* p, const char* filename);
    static int avFileClose(void* p);
    static int avFileReadOffset(void* p, uint8_t* buffer, uint64_t position, uint32_t length);
    static uint64_t avFileSize(void* p);

    static void convertNv12ToRgba(const uint8_t* nv12, int srcW, int srcH,
                                  int dstW, int dstH, uint8_t* outRgba);

    mutable VitaMutex mutex_;
    mutable VitaMutex ioMutex_;
    void* streamCurl_ = nullptr;
    std::string streamSourceUrl_;
    std::string streamEffectiveUrl_;
    uint64_t streamTotalBytes_ = 0;
    uint64_t avioPos_ = 0;
    std::vector<uint8_t> readAheadBuf_;
    uint64_t readAheadStart_ = 0;
    size_t readAheadLen_ = 0;

    // Async background prefetch buffer (512 KB) to eliminate network stalls during video playback
    mutable VitaMutex prefetchMutex_;
    std::vector<uint8_t> prefetchBuf_;
    uint64_t prefetchStart_ = 0;
    size_t prefetchLen_ = 0;
    std::atomic<uint64_t> prefetchWantedOffset_{UINT64_MAX};
    SceUID prefetchThread_ = -1;

    // Companion hardware AAC-LC audio stream (itag=140 -> SceAudiodec -> SceAudioOut)
    std::string audioStreamUrl_;
    std::atomic<bool> audioActive_{false};
    std::atomic<uint64_t> audioClockMs_{0};
    std::atomic<uint32_t> audioResetGen_{0};

    // Double-buffered RGBA frame from FFmpeg decoder -> VitaGL render thread
    mutable VitaMutex frameMutex_;
    std::vector<uint8_t> pendingRgba_;
    int pendingW_ = 0;
    int pendingH_ = 0;
    bool pendingFrameReady_ = false;
    std::atomic<uint64_t> curTimeMs_{0};
    std::atomic<int64_t> pendingSeekDeltaMs_{0};

    SceUID workerThread_ = -1;
    SceUID audioThread_ = -1;
    SceAvPlayerHandle avHandle_ = 0;
    bool sysmoduleLoaded_ = false;

    std::atomic<bool> stopRequested_{false};
    std::atomic<bool> audioEnabled_{false};
    std::atomic<bool> paused_{false};
    std::atomic<uint64_t> durationMs_{0};
    std::atomic<VideoTrailerState> state_{VideoTrailerState::Idle};

    std::string reqCacheKey_;
    std::string reqTitle_;
    std::string reqPlatform_;
    std::string reqKnownVideoId_;
    std::string resolvedVideoId_;
    std::string lastError_;

    GLuint videoTex_ = 0;
    int texW_ = 0;
    int texH_ = 0;
    bool hasFrame_ = false;
    bool pendingTexRelease_ = false;
    std::vector<uint8_t> rgbaBuf_;
};

} // namespace ps5
