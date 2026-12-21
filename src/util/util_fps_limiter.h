#pragma once

#include <string>

#include "thread.h"
#include "util_time.h"

namespace dxvk {

  /**
   * \brief Frame limit method
   *
   * \li \c Early waits before the frame is presented, on a timeline that
   *     only starts over when the target changes.
   * \li \c Late does the same after the frame is presented.
   * \li \c Reactive waits before present and measures every interval from
   *     the frame just presented, never catching up.
   * \li \c Deviation is the upstream limiter, it carries the sleep error
   *     over to the next frame and waits after present.
   */
  enum class FpsLimitMethod : uint32_t {
    Early     = 0,
    Late      = 1,
    Reactive  = 2,
    Deviation = 3,
  };

  /**
   * \brief Frame limit cadence
   *
   * \li \c Fixed keeps the target interval.
   * \li \c Smooth stretches the interval to the slowest recent frame.
   * \li \c Dynamic does the same in quarter steps of the target interval.
   */
  enum class FpsLimitCadence : uint32_t {
    Fixed   = 0,
    Smooth  = 1,
    Dynamic = 2,
  };

  /**
   * \brief How the limiter waits
   *
   * \li \c Sleep issues one sleep for the whole remainder.
   * \li \c Sliced sleeps in steps of at most 1 ms and spins the last 0.15 ms.
   * \li \c Precise sleeps until 0.5 ms are left and spins the rest.
   * \li \c Spin busy-waits the entire remainder.
   */
  enum class FpsLimitWait : uint32_t {
    Sleep   = 0,
    Sliced  = 1,
    Precise = 2,
    Spin    = 3,
  };

  /**
   * \brief Frame limiter options
   */
  struct FpsLimitOptions {
    FpsLimitMethod  method  = FpsLimitMethod::Early;
    FpsLimitCadence cadence = FpsLimitCadence::Fixed;
    FpsLimitWait    wait    = FpsLimitWait::Sleep;

    /**
     * \brief Reads the options from their names
     *
     * Unknown names keep the default and are logged.
     */
    static FpsLimitOptions parse(
      const std::string&  method,
      const std::string&  cadence,
      const std::string&  wait);
  };

  /**
   * \brief Frame rate limiter
   *
   * Provides functionality to stall an application
   * thread in order to maintain a given frame rate.
   */
  class FpsLimiter {

  public:

    /**
     * \brief Creates frame rate limiter
     */
    FpsLimiter();

    ~FpsLimiter();

    /**
     * \brief Sets target frame rate and options
     *
     * Negative rates are a soft limit, which the deviation method only
     * applies while the game runs faster than that.
     * \param [in] frameRate Target frame rate
     * \param [in] options Limiter options
     */
    void setTargetFrameRate(double frameRate, const FpsLimitOptions& options);

    /**
     * \brief Waits before the frame is presented
     */
    void delayBeforePresent();

    /**
     * \brief Waits after the frame is presented
     */
    void delayAfterPresent();

    /**
     * \brief Waits at the start of the next frame
     *
     * Used instead of the present hooks when the frame pacer owns the
     * limit, so the wait happens before the game reads input.
     */
    void delayFrameStart();

    /**
     * \brief Checks whether the frame rate limiter is enabled
     * \returns \c true if the target frame rate is non-zero.
     */
    bool isEnabled() const {
      return m_targetInterval != NtTimerDuration::zero();
    }

  private:

    using TimePoint = dxvk::high_resolution_clock::time_point;

    using NtTimerDuration = std::chrono::duration<int64_t, std::ratio<1, 10000000>>;
    using NtQueryTimerResolutionProc = UINT (WINAPI *) (ULONG*, ULONG*, ULONG*);
    using NtSetTimerResolutionProc = UINT (WINAPI *) (ULONG, BOOL, ULONG*);
    using NtDelayExecutionProc = UINT (WINAPI *) (BOOL, LARGE_INTEGER*);

    dxvk::mutex     m_mutex;

    FpsLimitOptions m_options;

    NtTimerDuration m_targetInterval = NtTimerDuration::zero();
    bool            m_isSoftLimit    = false;
    bool            m_initialized    = false;

    // Deviation method
    NtTimerDuration m_deviation      = NtTimerDuration::zero();
    TimePoint       m_lastFrame;

    // Timeline methods
    bool            m_hasTimeline    = false;
    TimePoint       m_target;
    TimePoint       m_timelineLast;
    NtTimerDuration m_timelineInterval = NtTimerDuration::zero();
    NtTimerDuration m_peak           = NtTimerDuration::zero();

    NtDelayExecutionProc NtDelayExecution = nullptr;

    bool waitsBeforePresent() const;

    void delay();

    void delayDeviation();

    void delayTimeline();

    NtTimerDuration pacedInterval(TimePoint now);

    TimePoint waitUntil(TimePoint t0, TimePoint target);

    TimePoint sleepOnce(NtTimerDuration duration);

    TimePoint spinUntil(TimePoint target);

    void initialize();

  };

}
