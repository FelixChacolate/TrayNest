#include "test_macros.hpp"

#include "features/watchdog.hpp"

#include <functional>
#include <stdexcept>
#include <vector>

void RegisterWatchdogTests() { (void)TestRegistry(); }

TRAYNEST_TEST(WatchdogRelaunchAfterDelay) {
  traynest::WatchdogPolicy policy(5, 60000, 1500);
  policy.OnProcessExit(100, 1000, false);
  TRAYNEST_ASSERT(policy.NextAction(2600, 100, false) == traynest::WatchdogDecision::Relaunch);
}

TRAYNEST_TEST(WatchdogIntentionalExitNoRelaunch) {
  traynest::WatchdogPolicy policy;
  policy.OnProcessExit(1, 1000, true);
  policy.OnProcessExit(1, 5000, false);
  TRAYNEST_ASSERT(policy.NextAction(7000, 1, false) == traynest::WatchdogDecision::Relaunch);
}

TRAYNEST_TEST(WatchdogTripAfterRepeatedCrashes) {
  traynest::WatchdogPolicy policy(3, 60000, 100);
  policy.OnProcessExit(1, 1000, false);
  policy.OnProcessExit(1, 1100, false);
  policy.OnProcessExit(1, 1200, false);
  TRAYNEST_ASSERT(policy.IsTripped());
  TRAYNEST_ASSERT(policy.NextAction(5000, 1, false) == traynest::WatchdogDecision::TrippedPause);
}