#include "platform/ApplicationHost.h"
#include "WebAudio.h"
#include "Common.h"
#include "SexyAppBase.h"
#include "sound/BassMusicInterface.h"
#include "sound/DummyMusicInterface.h"
#include "misc/FloatingPointMode.h"
#include "Sexy.TodLib/TodCommon.h"
#include "Sexy.TodLib/Reanimator.h"
#include <emscripten.h>
#include <chrono>
namespace {
bool browserTimerYielded = false;

EM_ASYNC_JS(void, YieldToBrowserWithoutTimer, (), {
    if (document.hidden) {
        // Let the browser throttle background tabs as before.
        await new Promise(resolve => setTimeout(resolve, 0));
        return;
    }
    if (!Module.pvzYieldTask) {
        const {port1, port2} = new MessageChannel();
        // Only one game-loop yield can be pending while Wasm is suspended.
        let resume;
        port1.onmessage = () => {
            const resolve = resume;
            resume = null;
            resolve();
        };
        Module.pvzYieldTask = () => new Promise(resolve => {
            resume = resolve;
            port2.postMessage(null);
        });
    }
    await Module.pvzYieldTask();
});
}
namespace Sexy {
void HostSleepFor(unsigned int milliseconds) { emscripten_sleep(milliseconds); }
void HostSleepUntil(FrameDeadline::TimePoint deadline) {
    const auto remaining = deadline - FrameDeadline::Clock::now();
    if (remaining > FrameDeadline::Clock::duration::zero()) {
        emscripten_sleep(static_cast<unsigned int>(std::chrono::ceil<std::chrono::milliseconds>(remaining).count()));
        browserTimerYielded = true;
    }
}
void HostYield() {
    if (gSexyAppBase && gSexyAppBase->mUpdateAppState == UPDATESTATE_PROCESS_2) {
        // A browser task keeps input and saves responsive without a nested 0 ms timer.
        if (!browserTimerYielded) YieldToBrowserWithoutTimer();
        browserTimerYielded = false;
    }
}
void HostRunMainLoop(SexyAppBase& app)
{
    RunApplicationLoop(app, [](SexyAppBase& current) { current.UpdateApp(); });
}
std::string HostResourceArchivePath() { return "main.pak64"; }
std::string HostInstanceLockPath() { return GetAppDataFolder() + ".instance.lock"; }

void HostStartLoading(SexyAppBase& app, void (*entry)(void*)) {
    EM_ASM({ Module.pvzStartupPhase?.('加载游戏资源'); });
    emscripten_sleep(0);
    entry(&app);
}
void HostFinishResourcePrewarm(SexyAppBase&, const std::atomic<bool>&) {
    EM_ASM({ Module.pvzStartupPhase?.('解码音效与上传纹理'); });
    emscripten_sleep(0);
    FinishWebSoundLoading();
    EM_ASM({ Module.pvzStartupPhase?.('上传图集与预热纹理'); });
    emscripten_sleep(0);
    TodWarmDrainAll();
    ReanimatorUploadAllTexturesToGPU();
    TodWarmMarkSweepClean();
}
MusicInterface* HostCreateMusic(bool disabled, NativeWindowHandle window) {
    if(disabled)return new DummyMusicInterface;
    return new BassMusicInterface(window);
}
std::string GetExecutableDirectory() { return "/"; }
void EnableDenormalFlushForCurrentThread() noexcept {}
}
