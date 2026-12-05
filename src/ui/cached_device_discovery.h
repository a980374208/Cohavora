// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

namespace MeetingUI {

// One native scan in flight; weak subscriptions do not retain closed windows.
// Delivery may run on a worker and must enter Qt through a callback gate.
template <typename DeviceList>
class CachedDeviceDiscovery {
public:
	using Clock = std::chrono::steady_clock;
	using Devices = DeviceList;
	struct Result {
		std::shared_ptr<const Devices> devices;
		bool succeeded = false;
		bool cacheHit = false;
		bool cancelled = false;
	};
	using Completion = std::function<void(const Result &)>;
	using Enumerate = std::function<Devices()>;
	using Submit = std::function<bool(std::function<void()>)>;
	using Now = std::function<Clock::time_point()>;
	using Report = std::function<void(const Result &, std::uint64_t)>;
	struct Subscription { Completion completed; };
	using Request = std::shared_ptr<Subscription>;

	CachedDeviceDiscovery(Enumerate enumerate, Submit submit, Now now = Clock::now,
			Report report = {}) : _state(std::make_shared<State>()) {
		_state->enumerate = std::move(enumerate);
		_state->submit = std::move(submit);
		_state->now = std::move(now);
		_state->report = std::move(report);
	}

	Request request(Completion completed, bool forceRefresh = false) {
		auto subscription = std::make_shared<Subscription>(Subscription{std::move(completed)});
		const auto state = _state;
		Result cached;
		std::uint64_t scanGen = 0;
		{
			std::lock_guard lock(state->mutex);
			if (!forceRefresh && !state->scanning && state->snapshot
					&& state->now() - state->capturedAt < std::chrono::seconds(30)) {
				cached = {state->snapshot, true, true};
			} else {
				std::erase_if(state->subscribers, [](const auto &weak) { return weak.expired(); });
				std::erase_if(state->pendingRescanSubscribers, [](const auto &weak) { return weak.expired(); });
				if (forceRefresh) {
					++state->generation;
					state->snapshot.reset();
					state->capturedAt = {};
				}
				if (state->scanning) {
					if (state->generation != state->activeGeneration) {
						state->pendingRescanSubscribers.push_back(subscription);
					} else {
						state->subscribers.push_back(subscription);
					}
					return subscription;
				}
				state->subscribers.push_back(subscription);
				state->scanning = true;
				state->activeGeneration = state->generation;
				scanGen = state->generation;
				state->snapshot.reset();
			}
		}
		if (cached.succeeded) {
			if (state->report) state->report(cached, 0);
			subscription->completed(cached);
			return subscription;
		}
		State::launchScan(state, scanGen);
		return subscription;
	}

	void invalidate() {
		std::lock_guard lock(_state->mutex);
		++_state->generation;
		_state->snapshot.reset();
		_state->capturedAt = {};
	}

private:
	struct State {
		Enumerate enumerate;
		Submit submit;
		Now now;
		Report report;
		std::mutex mutex;
		bool scanning = false;
		std::uint64_t generation = 0;
		std::uint64_t activeGeneration = 0;
		std::shared_ptr<const Devices> snapshot;
		Clock::time_point capturedAt{};
		std::vector<std::weak_ptr<Subscription>> subscribers;
		std::vector<std::weak_ptr<Subscription>> pendingRescanSubscribers;

		std::optional<std::uint64_t> finish(std::uint64_t scanGen, const Result &result, bool allowRescan) {
			std::vector<std::weak_ptr<Subscription>> pending;
			std::vector<std::weak_ptr<Subscription>> cancelledPending;
			std::optional<std::uint64_t> nextScanGen;
			{
				std::lock_guard lock(mutex);
				const bool stale = (scanGen != generation);
				if (result.succeeded && !stale) {
					snapshot = result.devices;
					capturedAt = now();
				}
				pending.swap(subscribers);
				std::erase_if(pendingRescanSubscribers, [](const auto &weak) { return weak.expired(); });
				if (allowRescan && !pendingRescanSubscribers.empty()) {
					subscribers.swap(pendingRescanSubscribers);
					activeGeneration = generation;
					scanning = true;
					nextScanGen = generation;
				} else {
					cancelledPending.swap(pendingRescanSubscribers);
					scanning = false;
				}
			}
			for (const auto &weak : pending) {
				if (const auto subscription = weak.lock()) subscription->completed(result);
			}
			for (const auto &weak : cancelledPending) {
				if (const auto subscription = weak.lock()) subscription->completed(result);
			}
			return nextScanGen;
		}

		static void launchScan(const std::shared_ptr<State> &state, std::uint64_t scanGen) {
			bool accepted = false;
			try {
				accepted = state->submit([state, scanGen] {
					const auto started = Clock::now();
					Result result;
					try {
						result.devices = std::make_shared<const Devices>(state->enumerate());
						result.succeeded = true;
					} catch (...) {
						// A failure is distinct from an empty successful snapshot.
					}
					if (state->report) {
						state->report(result,
							std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started).count());
					}
					if (const auto nextGen = state->finish(scanGen, result, /*allowRescan=*/true)) {
						launchScan(state, *nextGen);
					}
				});
			} catch (...) {
				// Executor rejection must release every subscriber and allow retry.
			}
			if (!accepted) {
				Result cancelled;
				cancelled.cancelled = true;
				if (state->report) state->report(cancelled, 0);
				state->finish(scanGen, cancelled, /*allowRescan=*/false);
			}
		}
	};
	std::shared_ptr<State> _state;
};

} // namespace MeetingUI
