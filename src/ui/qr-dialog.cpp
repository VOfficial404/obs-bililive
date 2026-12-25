/*
obs-bililive
Copyright (C) 2026 VOfficial404

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#include "ui/qr-dialog.hpp"

#include "ui/capture-affinity.hpp"

#include <qrcodegen/qrcodegen.hpp>

#include <QImage>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QVBoxLayout>

namespace bililive {

namespace {

constexpr int kPollMs = 1500;
constexpr int kMaxNetworkFailures = 3;
constexpr int kQuietZone = 4;
constexpr int kMaxSide = 320;

QPixmap renderQr(const QString &text)
{
	const auto qr = qrcodegen::QrCode::encodeText(text.toUtf8().constData(), qrcodegen::QrCode::Ecc::MEDIUM);
	const int modules = qr.getSize() + kQuietZone * 2;
	QImage image(modules, modules, QImage::Format_RGB32);
	image.fill(Qt::white);
	for (int y = 0; y < qr.getSize(); y++) {
		for (int x = 0; x < qr.getSize(); x++) {
			if (qr.getModule(x, y))
				image.setPixel(x + kQuietZone, y + kQuietZone, qRgb(0, 0, 0));
		}
	}
	// Keep whole modules and a white quiet zone even on OBS's dark theme.
	const int side = modules * qMax(2, kMaxSide / modules);
	return QPixmap::fromImage(image.scaled(side, side, Qt::KeepAspectRatio, Qt::FastTransformation));
}

} // namespace

QrDialog::QrDialog(const QString &title, const QString &hint, const QString &cancel, QWidget *parent, int timeoutMs)
	: QDialog(parent),
	  image_(new QLabel(this)),
	  status_(new QLabel(this))
{
	setWindowTitle(title);
	setAttribute(Qt::WA_DeleteOnClose);
	setObjectName(QStringLiteral("bililiveQr"));
	setStyleSheet(QStringLiteral("#bililiveQr { background-color: #17181c; }"
				     "#bililiveQr QLabel { color: #e6e7eb; }"
				     "#bililiveQr QLabel#qrStatus { color: #ff9eb9; }"
				     "#bililiveQr QPushButton { background-color: #30323b; color: #f2f3f7; "
				     "border: 1px solid #555866; border-radius: 5px; padding: 6px 24px; }"
				     "#bililiveQr QPushButton:hover { background-color: #40434e; }"
				     "#bililiveQr QPushButton:focus { border-color: #fb7299; }"));
	auto *hintLabel = new QLabel(hint, this);
	hintLabel->setFixedWidth(kMaxSide);
	hintLabel->setWordWrap(true);
	hintLabel->setTextFormat(Qt::PlainText);
	hintLabel->setAlignment(Qt::AlignCenter);
	image_->setAlignment(Qt::AlignCenter);
	image_->setAccessibleName(title);
	image_->setMinimumHeight(kMaxSide);
	status_->setObjectName(QStringLiteral("qrStatus"));
	status_->setAlignment(Qt::AlignCenter);
	status_->setTextFormat(Qt::PlainText);
	status_->setWordWrap(true);
	auto *cancelButton = new QPushButton(cancel, this);
	cancelButton->setAutoDefault(false);
	connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);

	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(20, 18, 20, 16);
	layout->setSpacing(12);
	layout->addWidget(hintLabel, 0, Qt::AlignHCenter);
	layout->addWidget(image_);
	layout->addWidget(status_);
	layout->addWidget(cancelButton, 0, Qt::AlignHCenter);

	poll_.setSingleShot(true);
	connect(&poll_, &QTimer::timeout, this, [this]() {
		if (active())
			emit pollRequested();
	});
	expiry_.setSingleShot(true);
	expiry_.setTimerType(Qt::PreciseTimer);
	connect(&expiry_, &QTimer::timeout, this, [this]() { done(Expired); });
	expiry_.start(timeoutMs);
}

void QrDialog::showEvent(QShowEvent *event)
{
	QDialog::showEvent(event);
	setCaptureExclusion(*this, true);
}

bool QrDialog::active() const
{
	return expiry_.remainingTime() > 0;
}

void QrDialog::setContent(const QString &text)
{
	if (!active())
		return;
	if (text.isEmpty() || text.contains(QChar::Null)) {
		done(Failed);
		return;
	}
	try {
		image_->setPixmap(renderQr(text));
	} catch (const qrcodegen::data_too_long &) {
		done(TooLong);
		return;
	}
	poll_.start(kPollMs);
}

void QrDialog::setStatus(const QString &status)
{
	status_->setText(status);
}

void QrDialog::pollAgain(const QString &status, bool networkError)
{
	if (!active())
		return;
	failures_ = networkError ? failures_ + 1 : 0;
	if (failures_ >= kMaxNetworkFailures) {
		done(ConnectionLost);
		return;
	}
	setStatus(status);
	poll_.start(kPollMs * (1 + failures_));
}

void QrDialog::done(int result)
{
	// User cancellation is final even before WA_DeleteOnClose processes deferred deletion.
	if (finished_)
		return;
	finished_ = true;
	if (result == Accepted && !active())
		result = Expired;
	poll_.stop();
	expiry_.stop();
	image_->clear();
	QDialog::done(result);
}

} // namespace bililive
