// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 VOfficial404

#pragma once

#include <QtGlobal>

#include <algorithm>
#include <array>
#include <chrono>
#include <deque>
#include <vector>

namespace bililive::danmaku {

// Local intervals always use one steady timebase, including across the worker/UI handoff.
inline qint64 steadyNs()
{
	using namespace std::chrono;
	return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}

struct Receipt {
	qint64 steady = 0;
	qint64 unixMs = 0;
};

// Numeric samples only. Sorting/formatting happens on demand, never on packet reception.
class ChatStats {
public:
	enum Metric { Upstream, Dispatch, Panel, Overlay, Prepare, Paint, Dirty, Count };
	struct Summary {
		int samples = 0;
		double median = 0;
		double p95 = 0;
	};
	static constexpr int kLimit = 512;
	static constexpr qint64 kSecond = 1000000000;
	static constexpr qint64 kWindow = 30 * kSecond;

	void reset(qint64 now)
	{
		for (auto &series : samples_)
			series.clear();
		messages_ = 0;
		resetNs_ = now;
	}

	void received(Receipt receipt, qint64 serverMs, qint64 now)
	{
		if (receipt.steady <= 0 || receipt.steady < resetNs_ || receipt.steady > now)
			return;
		++messages_;
		interval(Dispatch, receipt.steady, now);
		// DANMU_MSG's timestamp is wall time. Never invent missing/negative or implausible samples.
		if (serverMs >= 1000000000000LL && serverMs <= receipt.unixMs && receipt.unixMs - serverMs <= 60000)
			add(Upstream, now, static_cast<double>(receipt.unixMs - serverMs));
	}

	void interval(Metric metric, qint64 startNs, qint64 endNs)
	{
		if (startNs > 0 && startNs >= resetNs_ && startNs <= endNs)
			add(metric, endNs, static_cast<double>(endNs - startNs) / 1e6);
	}

	void prepared(qint64 durationNs, int permille, qint64 now)
	{
		if (durationNs < 0 || permille < 0 || permille > 1000)
			return;
		add(Prepare, now, static_cast<double>(durationNs) / 1e6);
		add(Dirty, now, permille / 10.0);
	}

	quint64 messages() const { return messages_; }

	Summary summary(Metric metric, qint64 now) const
	{
		const auto &series = samples_[metric];
		std::vector<double> values;
		values.reserve(series.size());
		for (const auto &sample : series)
			if (sample.timeNs <= now && now - sample.timeNs < kWindow)
				values.push_back(sample.value);
		if (values.empty())
			return {};
		std::sort(values.begin(), values.end());
		const auto n = values.size();
		return {static_cast<int>(n), (values[(n - 1) / 2] + values[n / 2]) / 2.0,
			values[(95 * n + 99) / 100 - 1]};
	}

private:
	struct Sample {
		qint64 timeNs;
		double value;
	};
	void add(Metric metric, qint64 now, double value)
	{
		if (now < resetNs_)
			return;
		auto &series = samples_[metric];
		while (!series.empty() && (series.size() >= kLimit || now - series.front().timeNs >= kWindow))
			series.pop_front();
		series.push_back({now, value});
	}
	std::array<std::deque<Sample>, Count> samples_;
	quint64 messages_ = 0;
	qint64 resetNs_ = 0;
};

} // namespace bililive::danmaku
