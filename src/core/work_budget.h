#pragma once

#include <chrono>
#include <utility>

namespace magnus
{
	// Limits the time a frame spends on one kind of work. Only the work itself counts: whatever else the frame does
	// can not use the budget up, so work that is put off always gets its turn in a later frame.
	template <class Clock = std::chrono::steady_clock>
	class WorkBudget
	{
	public:
		using Duration = typename Clock::duration;

		void Refill(Duration limit) { left_ = limit; }

		bool Left() const { return left_ > Duration::zero(); }

		template <class Work>
		void Spend(Work&& work)
		{
			const auto start = Clock::now();
			std::forward<Work>(work)();
			left_ -= Clock::now() - start;
		}

	private:
		Duration left_{ Duration::zero() };
	};
}
