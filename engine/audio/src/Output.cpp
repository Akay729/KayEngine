// SPDX-License-Identifier: MIT
#include "kay/audio/Output.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <optional>
#include <span>
#include <string_view>

#include "Miniaudio.h"
#include "kay/audio/Mixer.h"
#include "kay/audio/SoundData.h"
#include "kay/core/Log.h"
#include "kay/core/Thread.h"
#include "kay/core/Time.h"

namespace kay::audio
{
namespace
{

// What the device keeps ready: three blocks are 32 ms.
constexpr u32 kPeriods = 3;
// How long after a failure it tries again: longer at each one, because on some systems it takes milliseconds.
constexpr f64 kFirstRetrySeconds = 1.0;
constexpr f64 kLastRetrySeconds = 30.0;
// A device that asks for nothing for this long has stopped. When the sound server ends, miniaudio waits for
// it for ever, and says nothing.
constexpr f64 kStalledSeconds = 2.0;

// In the order in which they are tried.
constexpr std::array kBackends{ma_backend_wasapi, ma_backend_pulseaudio, ma_backend_alsa};

// A device that plays, with what it needs. It never moves, because miniaudio keeps its address.
class Connection
{
public:
    // With `quiet`, what miniaudio complains about is not worth a warning: it was said before.
    Connection(Mixer& mixer, bool quiet) : m_mixer(mixer), m_quiet(quiet) {}
    ~Connection()
    {
        // In the opposite order of open. The first waits for the thread of the audio.
        if (m_hasDevice)
        {
            // ma_device_uninit alone does not wake that thread, which may be waiting for a sound server that
            // has ended: it would wait for ever.
            ma_device_stop(&m_device);
            ma_device_uninit(&m_device);
        }
        if (m_hasContext)
        {
            ma_context_uninit(&m_context);
        }
        if (m_hasLog)
        {
            ma_log_uninit(&m_log);
        }
    }
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    [[nodiscard]] ma_result open(std::span<const ma_backend> backends)
    {
        ma_result result = ma_log_init(nullptr, &m_log);
        m_hasLog = result == MA_SUCCESS;
        if (m_hasLog)
        {
            result = ma_log_register_callback(&m_log, ma_log_callback_init(&onLog, this));
        }
        if (result == MA_SUCCESS)
        {
            ma_context_config config = ma_context_config_init();
            config.pLog = &m_log;
            // What the volume control of the system shows.
            config.pulse.pApplicationName = "KayEngine";
            result = ma_context_init(backends.data(), static_cast<ma_uint32>(backends.size()), &config,
                                     &m_context);
            m_hasContext = result == MA_SUCCESS;
        }
        if (result == MA_SUCCESS)
        {
            ma_device_config config = ma_device_config_init(ma_device_type_playback);
            config.playback.format = ma_format_f32;
            config.playback.channels = Mixer::kChannels;
            config.sampleRate = kSampleRate;
            config.periodSizeInFrames = Mixer::kBlockFrames;
            config.periods = kPeriods;
            config.noPreSilencedOutputBuffer = MA_TRUE; // the mixer fills it all
            config.noFixedSizedCallback = MA_TRUE;      // the mixer takes any size
            config.dataCallback = &onData;
            config.notificationCallback = &onNotification;
            config.pUserData = this;
            config.pulse.pStreamNamePlayback = "Game";
            result = ma_device_init(&m_context, &config, &m_device);
            m_hasDevice = result == MA_SUCCESS;
        }
        if (result == MA_SUCCESS)
        {
            result = ma_device_start(&m_device);
        }
        return result;
    }

    // False once the device has stopped on its own: it was unplugged, or the sound server ended. Once a
    // frame.
    [[nodiscard]] bool isPlaying()
    {
        if (const u32 calls = m_calls.load(std::memory_order_relaxed); calls != m_lastCalls)
        {
            m_lastCalls = calls;
            m_sinceLastCall.reset();
        }
        return ma_device_get_state(&m_device) == ma_device_state_started &&
               m_sinceLastCall.elapsedSeconds() < kStalledSeconds;
    }

    // True once after the system has moved the sound to another device.
    [[nodiscard]] bool consumeRerouted() { return m_rerouted.exchange(false, std::memory_order_relaxed); }

    [[nodiscard]] std::string deviceName()
    {
        std::array<char, MA_MAX_DEVICE_NAME_LENGTH + 1> name{};
        if (ma_device_get_name(&m_device, ma_device_type_playback, name.data(), name.size(), nullptr) !=
            MA_SUCCESS)
        {
            return "Unknown device";
        }
        return name.data();
    }

    [[nodiscard]] std::string backendName() const { return ma_get_backend_name(m_context.backend); }

    [[nodiscard]] f32 latencySeconds() const
    {
        const u32 frames = m_device.playback.internalPeriodSizeInFrames * m_device.playback.internalPeriods;
        return static_cast<f32>(frames) / static_cast<f32>(m_device.playback.internalSampleRate);
    }

private:
    // The messages end with a new line. The errors are warnings here: a backend that is not there is no error
    // when the next one is, and who has none left says it in its own words.
    static void onLog(void* user, ma_uint32 level, const char* message)
    {
        std::string_view text = message;
        text = text.substr(0, text.find_last_not_of("\r\n") + 1);
        if (level <= MA_LOG_LEVEL_WARNING && !static_cast<const Connection*>(user)->m_quiet)
        {
            logWarn("miniaudio: {}", text);
        }
        else
        {
            logTrace("miniaudio: {}", text);
        }
    }

    static void onData(ma_device* device, void* output, const void*, ma_uint32 frameCount)
    {
        auto& connection = *static_cast<Connection*>(device->pUserData);
        if (!connection.m_threadNamed)
        {
            nameCurrentThread("kay-audio");
            connection.m_threadNamed = true;
        }
        connection.m_calls.fetch_add(1, std::memory_order_relaxed);
        connection.m_mixer.render({static_cast<f32*>(output), usize{frameCount} * Mixer::kChannels});
    }

    static void onNotification(const ma_device_notification* notification)
    {
        if (notification->type == ma_device_notification_type_rerouted)
        {
            static_cast<Connection*>(notification->pDevice->pUserData)
                ->m_rerouted.store(true, std::memory_order_relaxed);
        }
    }

    Mixer& m_mixer;
    const bool m_quiet;
    ma_log m_log{};
    ma_context m_context{};
    ma_device m_device{};
    bool m_hasLog = false;
    bool m_hasContext = false;
    bool m_hasDevice = false;
    bool m_threadNamed = false; // for the thread of the audio alone
    std::atomic<bool> m_rerouted = false;
    std::atomic<u32> m_calls = 0; // of onData
    // When isPlaying last found more of them.
    u32 m_lastCalls = 0;
    Stopwatch m_sinceLastCall;
};

} // namespace

struct Output::Impl
{
    Mixer& mixer;
    const bool wantsSilence;
    std::unique_ptr<Connection> connection; // none if not even playing to nothing works
    bool silent = true;
    std::string deviceName;
    std::string backendName;
    Stopwatch sinceFailure;
    f64 retrySeconds = kFirstRetrySeconds;

    Impl(Mixer& theMixer, bool silence) : mixer(theMixer), wantsSilence(silence) {}

    [[nodiscard]] ma_result connect(std::span<const ma_backend> backends, bool quiet)
    {
        // The one before is closed first: the two would render together.
        connection.reset();
        connection = std::make_unique<Connection>(mixer, quiet);
        const ma_result result = connection->open(backends);
        if (result != MA_SUCCESS)
        {
            connection.reset();
        }
        return result;
    }

    // The device of the system, or nothing.
    void open()
    {
        // Said once, and not at each attempt that fails.
        const bool quiet = silent && retrySeconds > kFirstRetrySeconds;
        const ma_result result = wantsSilence ? MA_NO_DEVICE : connect(kBackends, quiet);
        silent = result != MA_SUCCESS;
        if (!silent)
        {
            deviceName = connection->deviceName();
            backendName = connection->backendName();
            retrySeconds = kFirstRetrySeconds;
            logInfo("Audio output: {} ({}, {:.0f} ms)", deviceName, backendName,
                    connection->latencySeconds() * 1000.0f);
            return;
        }
        deviceName.clear();
        backendName = ma_get_backend_name(ma_backend_null);
        if (!wantsSilence)
        {
            if (!quiet)
            {
                logWarn("No audio output: {}. Nothing is heard until there is one",
                        ma_result_description(result));
            }
            sinceFailure.reset();
        }
        else
        {
            logDebug("Audio output: none, as asked");
        }
        constexpr std::array kNothing{ma_backend_null};
        if (const ma_result nothing = connect(kNothing, false); nothing != MA_SUCCESS)
        {
            logError("The sounds do not play, not even to nothing: {}", ma_result_description(nothing));
        }
    }
};

Output::Output(Mixer& mixer, const OutputDesc& desc) : m_impl(std::make_unique<Impl>(mixer, desc.silent))
{
    m_impl->open();
}

Output::~Output() = default;

void Output::update()
{
    Impl& impl = *m_impl;
    if (!impl.silent)
    {
        if (!impl.connection->isPlaying())
        {
            logWarn("The audio output '{}' stopped", impl.deviceName);
            impl.open();
        }
        else if (impl.connection->consumeRerouted())
        {
            impl.deviceName = impl.connection->deviceName();
            logInfo("The audio output is now '{}'", impl.deviceName);
        }
    }
    else if (!impl.wantsSilence && impl.sinceFailure.elapsedSeconds() >= impl.retrySeconds)
    {
        impl.retrySeconds = std::min(impl.retrySeconds * 2.0, kLastRetrySeconds);
        impl.open();
    }
}

bool Output::isSilent() const
{
    return m_impl->silent;
}

const std::string& Output::deviceName() const
{
    return m_impl->deviceName;
}

const std::string& Output::backendName() const
{
    return m_impl->backendName;
}

f32 Output::latencySeconds() const
{
    return m_impl->connection != nullptr ? m_impl->connection->latencySeconds() : 0.0f;
}

} // namespace kay::audio
