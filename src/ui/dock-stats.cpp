// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 VOfficial404

#include "ui/dock.hpp"

#include <obs-module.h>

#include <QDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include <array>

namespace bililive {

namespace {

QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

using Stats = danmaku::ChatStats;
constexpr std::array<const char *, Stats::Count> kStages = {"Metrics.Upstream", "Metrics.Dispatch", "Metrics.Panel",
							    "Metrics.Overlay",  "Metrics.Prepare",  "Metrics.Paint",
							    "Metrics.Dirty"};

struct Readout {
	QLabel *median;
	QLabel *p95;
	QLabel *samples;
};

} // namespace

void BiliDock::showChatStats()
{
	if (statsDialog_) {
		statsDialog_->showNormal();
		statsDialog_->raise();
		statsDialog_->activateWindow();
		return;
	}
	auto *dialog = new QDialog(this);
	statsDialog_ = dialog;
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->setWindowTitle(T("Metrics.Title"));
	auto *layout = new QVBoxLayout(dialog);
	layout->setSpacing(14);
	layout->setContentsMargins(20, 18, 20, 16);
	auto *window = new QLabel(dialog);
	layout->addWidget(window);
	auto *grid = new QGridLayout;
	layout->addLayout(grid);
	grid->setColumnStretch(0, 1);
	grid->setHorizontalSpacing(18);
	grid->setVerticalSpacing(8);
	const auto cell = [dialog, grid](int row, int column, const QString &text = {}) {
		auto *label = new QLabel(text, dialog);
		label->setAlignment(Qt::AlignVCenter | (column ? Qt::AlignRight : Qt::AlignLeft));
		if (!row) {
			auto font = label->font();
			font.setBold(true);
			label->setFont(font);
		}
		grid->addWidget(label, row, column);
		return label;
	};
	cell(0, 0, T("Metrics.Stage"));
	cell(0, 1, T("Metrics.Median"));
	cell(0, 2, QStringLiteral("P95"));
	cell(0, 3, T("Metrics.Samples"));
	std::array<Readout, Stats::Count> rows{};
	for (int i = 0; i < Stats::Count; ++i) {
		cell(i + 1, 0, T(kStages[i]));
		rows[i] = {cell(i + 1, 1), cell(i + 1, 2), cell(i + 1, 3)};
		for (auto *value : {rows[i].median, rows[i].p95})
			value->setMinimumWidth(value->fontMetrics().horizontalAdvance(QStringLiteral("60000.00 ms")));
	}
	auto *help = new QLabel(T("Metrics.Help"), dialog);
	help->setWordWrap(true);
	layout->addWidget(help);
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
	auto *reset = buttons->addButton(T("Metrics.Clear"), QDialogButtonBox::ResetRole);
	layout->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
	const auto refresh = [this, window, rows]() {
		const auto now = danmaku::steadyNs();
		window->setText(T("Metrics.Window").arg(chatStats_.messages()));
		for (int i = 0; i < Stats::Count; ++i) {
			const auto metric = static_cast<Stats::Metric>(i);
			const auto summary = chatStats_.summary(metric, now);
			const auto display = [metric, &summary](double value) {
				if (!summary.samples)
					return QStringLiteral("—");
				return metric == Stats::Dirty ? QString::number(value, 'f', 1) + QLatin1Char('%')
							      : QString::number(value, 'f', 2) + QStringLiteral(" ms");
			};
			rows[i].median->setText(display(summary.median));
			rows[i].p95->setText(display(summary.p95));
			rows[i].samples->setText(QString::number(summary.samples));
		}
	};
	connect(reset, &QPushButton::clicked, dialog, [this, refresh]() {
		chatStats_.reset(danmaku::steadyNs());
		refresh();
	});
	auto *timer = new QTimer(dialog);
	connect(timer, &QTimer::timeout, dialog, refresh);
	timer->start(1000);
	refresh();
	dialog->show();
}

} // namespace bililive
