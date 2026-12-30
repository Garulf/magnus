#include "core/work_budget.h"

#include <doctest/doctest.h>

using namespace magnus;
using namespace std::chrono_literals;

namespace
{
	struct HandClock
	{
		using duration = std::chrono::milliseconds;
		using rep = duration::rep;
		using period = duration::period;
		using time_point = std::chrono::time_point<HandClock>;
		static constexpr bool is_steady = true;

		static time_point now() { return time; }

		static inline time_point time{};
	};
}

TEST_CASE("time that passes beside the work costs nothing")
{
	WorkBudget<HandClock> budget;
	budget.Refill(4ms);
	HandClock::time += 50ms;
	CHECK(budget.Left());
}

TEST_CASE("work uses the budget up until it is refilled")
{
	WorkBudget<HandClock> budget;
	CHECK_FALSE(budget.Left());
	budget.Refill(4ms);
	budget.Spend([] { HandClock::time += 3ms; });
	CHECK(budget.Left());
	budget.Spend([] { HandClock::time += 3ms; });
	CHECK_FALSE(budget.Left());
	budget.Refill(4ms);
	CHECK(budget.Left());
}
