#include <algorithm>
#include <thread>

#include "thread.h"
#include "util_fps_limiter.h"
#include "util_string.h"

#include "./log/log.h"

namespace dxvk {

  namespace {

    // Wait margins in 100 ns units, the period of NtTimerDuration
    constexpr int64_t SpinMarginTicks  = 5000;   // 0.5 ms
    constexpr int64_t SliceMarginTicks = 1500;   // 0.15 ms
    constexpr int64_t SliceStepTicks   = 10000;  // 1 ms

    // The peak frame time decays by a quarter per frame, a single frame
    // counts for at most four intervals, and dynamic cadence moves in
    // quarters of the target interval.
    constexpr int64_t PaceWindow     = 4;
    constexpr int64_t PaceSpikeLimit = 4;
    constexpr int64_t PaceSteps      = 4;

    template<typename T, size_t N>
    T parseName(const std::string& name, const char* option, const std::pair<const char*, T> (&names)[N], T fallback) {
      if (name.empty())
        return fallback;

      for (const auto& entry : names) {
        if (name == entry.first)
          return entry.second;
      }

      Logger::warn(str::format("Unknown value for ", option, ": ", name));
      return fallback;
    }

  }


  FpsLimitOptions FpsLimitOptions::parse(
    const std::string&  method,
    const std::string&  cadence,
    const std::string&  wait) {
    static const std::pair<const char*, FpsLimitMethod> methods[] = {
      { "early",     FpsLimitMethod::Early     },
      { "late",      FpsLimitMethod::Late      },
      { "reactive",  FpsLimitMethod::Reactive  },
      { "deviation", FpsLimitMethod::Deviation },
    };

    static const std::pair<const char*, FpsLimitCadence> cadences[] = {
      { "fixed",   FpsLimitCadence::Fixed   },
      { "smooth",  FpsLimitCadence::Smooth  },
      { "dynamic", FpsLimitCadence::Dynamic },
    };

    static const std::pair<const char*, FpsLimitWait> waits[] = {
      { "sleep",   FpsLimitWait::Sleep   },
      { "sliced",  FpsLimitWait::Sliced  },
      { "precise", FpsLimitWait::Precise },
      { "spin",    FpsLimitWait::Spin    },
    };

    FpsLimitOptions result;
    result.method  = parseName(method,  "dxvk.frameLimitMethod", methods,  result.method);
    result.cadence = parseName(cadence, "dxvk.frameCadence",     cadences, result.cadence);
    result.wait    = parseName(wait,    "dxvk.frameLimitWait",   waits,    result.wait);
    return result;
  }


  FpsLimiter::FpsLimiter() {

  }


  FpsLimiter::~FpsLimiter() {

  }


  void FpsLimiter::setTargetFrameRate(double frameRate, const FpsLimitOptions& options) {
    std::lock_guard<dxvk::mutex> lock(m_mutex);

    m_options = options;

    // Negative rates are a soft cap (used by the swapchain to align frame pacing
    // with refresh when SyncInterval > 1); positive rates are a hard cap.
    m_isSoftLimit = frameRate < 0.0;
    double absRate = m_isSoftLimit ? -frameRate : frameRate;

    m_targetInterval = absRate > 0.0
      ? NtTimerDuration(int64_t(double(NtTimerDuration::period::den) / absRate))
      : NtTimerDuration::zero();

    if (isEnabled() && !m_initialized)
      initialize();
  }


  void FpsLimiter::delayBeforePresent() {
    std::lock_guard<dxvk::mutex> lock(m_mutex);

    if (isEnabled() && waitsBeforePresent())
      this->delay();
  }


  void FpsLimiter::delayAfterPresent() {
    std::lock_guard<dxvk::mutex> lock(m_mutex);

    if (isEnabled() && !waitsBeforePresent())
      this->delay();
  }


  void FpsLimiter::delayFrameStart() {
    std::lock_guard<dxvk::mutex> lock(m_mutex);

    if (isEnabled())
      this->delay();
  }


  bool FpsLimiter::waitsBeforePresent() const {
    return m_options.method == FpsLimitMethod::Early
        || m_options.method == FpsLimitMethod::Reactive;
  }


  void FpsLimiter::delay() {
    if (m_options.method == FpsLimitMethod::Deviation)
      this->delayDeviation();
    else
      this->delayTimeline();
  }


  void FpsLimiter::delayDeviation() {
    auto t0 = m_lastFrame;
    auto t1 = dxvk::high_resolution_clock::now();

    auto frameTime = std::chrono::duration_cast<NtTimerDuration>(t1 - t0);

    if (frameTime * 100 > m_targetInterval * 103 - m_deviation * 100) {
      // If we have a slow frame, reset the deviation since we do not want to
      // compensate for low performance later on. For soft limits we keep the
      // deviation so the limiter only really nudges when the app is consistently
      // rendering faster than the target, which is the point of negative rates.
      if (!m_isSoftLimit)
        m_deviation = NtTimerDuration::zero();
    } else {
      // Don't call sleep if the amount of time to sleep is shorter
      // than the time the function calls are likely going to take
      NtTimerDuration sleepDuration = m_targetInterval - m_deviation - frameTime;
      t1 = this->waitUntil(t1, t1 + sleepDuration);

      // Compensate for any sleep inaccuracies in the next frame, and
      // limit cumulative deviation in order to avoid stutter in case we
      // have a number of slow frames immediately followed by a fast one.
      frameTime = std::chrono::duration_cast<NtTimerDuration>(t1 - t0);
      m_deviation += frameTime - m_targetInterval;
      m_deviation = std::min(m_deviation, m_targetInterval / 16);
    }

    m_lastFrame = t1;
  }


  void FpsLimiter::delayTimeline() {
    TimePoint now = dxvk::high_resolution_clock::now();
    NtTimerDuration interval = this->pacedInterval(now);

    // The timeline only starts over when the target changes, or every frame
    // for the reactive method. A late frame moves it to now instead of
    // trying to catch up with a burst of short frames.
    bool restart = !m_hasTimeline
                || m_timelineInterval != m_targetInterval
                || m_options.method == FpsLimitMethod::Reactive;

    m_target = restart ? now + interval : std::max(m_target + interval, now);
    m_timelineInterval = m_targetInterval;
    m_timelineLast = std::max(now, m_target);
    m_hasTimeline = true;

    this->waitUntil(now, m_target);
  }


  FpsLimiter::NtTimerDuration FpsLimiter::pacedInterval(TimePoint now) {
    // Track the slowest recent frame, with a single spike counted
    // for at most a few intervals and the peak decaying over time
    if (m_hasTimeline && m_timelineInterval == m_targetInterval) {
      auto observed = std::min(
        std::chrono::duration_cast<NtTimerDuration>(now - m_timelineLast),
        m_targetInterval * PaceSpikeLimit);
      m_peak = std::max(observed, m_peak * (PaceWindow - 1) / PaceWindow);
    } else {
      m_peak = m_targetInterval;
    }

    switch (m_options.cadence) {
      case FpsLimitCadence::Fixed:
        return m_targetInterval;

      case FpsLimitCadence::Smooth:
        return std::max(m_targetInterval, m_peak);

      case FpsLimitCadence::Dynamic: {
        int64_t interval = m_targetInterval.count();
        int64_t steps = std::max(PaceSteps, (m_peak.count() * PaceSteps + interval - 1) / interval);
        return NtTimerDuration(interval * steps / PaceSteps);
      }
    }

    return m_targetInterval;
  }


  FpsLimiter::TimePoint FpsLimiter::waitUntil(TimePoint t0, TimePoint target) {
    if (target <= t0)
      return t0;

    NtTimerDuration spinMargin  = NtTimerDuration(SpinMarginTicks);
    NtTimerDuration sliceMargin = NtTimerDuration(SliceMarginTicks);
    NtTimerDuration sliceStep   = NtTimerDuration(SliceStepTicks);

    switch (m_options.wait) {
      case FpsLimitWait::Sleep:
        return this->sleepOnce(std::chrono::duration_cast<NtTimerDuration>(target - t0));

      case FpsLimitWait::Sliced: {
        TimePoint now = t0;

        while (now + sliceMargin < target) {
          auto remaining = std::chrono::duration_cast<NtTimerDuration>(target - now);
          now = this->sleepOnce(std::min(remaining - sliceMargin, sliceStep));
        }

        return this->spinUntil(target);
      }

      case FpsLimitWait::Precise: {
        auto remaining = std::chrono::duration_cast<NtTimerDuration>(target - t0);

        if (remaining > spinMargin)
          this->sleepOnce(remaining - spinMargin);

        return this->spinUntil(target);
      }

      case FpsLimitWait::Spin:
        return this->spinUntil(target);
    }

    return this->spinUntil(target);
  }


  FpsLimiter::TimePoint FpsLimiter::sleepOnce(NtTimerDuration duration) {
    if (duration > NtTimerDuration::zero()) {
      if (NtDelayExecution) {
        LARGE_INTEGER ticks;
        ticks.QuadPart = -duration.count();

        NtDelayExecution(FALSE, &ticks);
      } else {
        std::this_thread::sleep_for(duration);
      }
    }

    return dxvk::high_resolution_clock::now();
  }


  FpsLimiter::TimePoint FpsLimiter::spinUntil(TimePoint target) {
    TimePoint now = dxvk::high_resolution_clock::now();

    while (now < target)
      now = dxvk::high_resolution_clock::now();

    return now;
  }


  void FpsLimiter::initialize() {
    HMODULE ntdll = ::GetModuleHandleW(L"ntdll.dll");

    if (ntdll) {
      NtDelayExecution = reinterpret_cast<NtDelayExecutionProc>(
        ::GetProcAddress(ntdll, "NtDelayExecution"));
      auto NtQueryTimerResolution = reinterpret_cast<NtQueryTimerResolutionProc>(
        ::GetProcAddress(ntdll, "NtQueryTimerResolution"));
      auto NtSetTimerResolution = reinterpret_cast<NtSetTimerResolutionProc>(
        ::GetProcAddress(ntdll, "NtSetTimerResolution"));

      ULONG min, max, cur;

      // Wine's implementation of these functions is a stub as of 6.10, which is fine
      // since it uses select() in NtDelayExecution. This is only relevant for Windows.
      if (NtQueryTimerResolution && !NtQueryTimerResolution(&min, &max, &cur)) {
        if (NtSetTimerResolution && !NtSetTimerResolution(max, TRUE, &cur))
          Logger::info(str::format("Setting timer interval to ", (double(max) / 10.0), " us"));
      }
    }

    m_lastFrame = dxvk::high_resolution_clock::now();
    m_initialized = true;
  }

}
