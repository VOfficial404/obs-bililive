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

#include "ui/overlay.hpp"

#include "ui/capture-affinity.hpp"

#include <QAbstractTextDocumentLayout>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QRegion>
#include <QScreen>
#include <QSizeGrip>
#include <QTextDocument>
#include <QWindow>

#include <vector>

namespace bililive {

namespace {

constexpr size_t kMaxLines = 100;
constexpr int kBleed = 4; // glyph overhang and outline
constexpr int kMargin = 10;
constexpr int kSpacing = 3;
constexpr int kRadius = 8;
// Each chat line sits on its own translucent strip, as in a game's chat box.
constexpr qreal kBandPadX = 6;
constexpr qreal kBandPadY = 2;
constexpr qreal kBandRadius = 3;
// New lines are drawn as soon as the event batch that brought them is handled; this only caps how often a
// busy room redraws (~30 fps).
constexpr int kRepaintMs = 33;
// A fade reads smooth enough at 10 fps and would otherwise redraw nonstop in a steady chat.
constexpr int kFadeStepMs = 100;
constexpr qint64 kFadeOutMs = 1000;
// Fully transparent pixels of a layered window don't receive the mouse; keep the unlocked window grabbable.
constexpr int kUnlockedOpacity = 25;
constexpr QSize kDefaultSize(360, 420);
// One-pixel dark outline: keeps the text readable on bright game scenes with a fully transparent background.
constexpr QPoint kOutline[] = {{1, 1}, {-1, 0}, {1, 0}, {0, -1}, {0, 1}};

QString muted(const QString &text)
{
	return text.isEmpty() ? QString()
			      : QStringLiteral("<span style=\"color:#c8c8c8\">%1</span>").arg(text.toHtmlEscaped());
}

} // namespace

DanmakuOverlay::DanmakuOverlay(QWidget *parent)
	: QWidget(parent),
	  grip_(new QSizeGrip(this)),
	  font_(QGuiApplication::font())
{
	setAttribute(Qt::WA_TranslucentBackground);
	setAttribute(Qt::WA_ShowWithoutActivating);
	// macOS hides tool windows whenever OBS is not the active app, i.e. exactly while gaming.
	setAttribute(Qt::WA_MacAlwaysShowToolWindow);
	setWindowTitle(QStringLiteral("obs-bililive"));
	setObjectName(QStringLiteral("bililiveOverlay"));
	applyWindowFlags();

	repaintTimer_.setSingleShot(true);
	repaintTimer_.setInterval(kRepaintMs);
	connect(&repaintTimer_, &QTimer::timeout, this, &DanmakuOverlay::render);
	fadeTimer_.setSingleShot(true);
	connect(&fadeTimer_, &QTimer::timeout, this, &DanmakuOverlay::render);
	clock_.start();
	lastRenderMs_ = -kRepaintMs;

	setFontPixelSize(16);
	resize(kDefaultSize);
	if (const QScreen *screen = QGuiApplication::primaryScreen()) {
		const QRect area = screen->availableGeometry();
		move(area.right() - kDefaultSize.width() - 40, area.top() + area.height() / 4);
	}
}

DanmakuOverlay::~DanmakuOverlay() = default;

void DanmakuOverlay::appendLine(const QString &html, qint64 receivedNs)
{
	lines_.push_back({html, nullptr, clock_.elapsed(), isVisible() ? receivedNs : 0, {}});
	while (lines_.size() > kMaxLines)
		lines_.pop_front();
	scheduleRender();
}

void DanmakuOverlay::clearLines()
{
	lines_.clear();
	scheduleRender();
}

void DanmakuOverlay::setHeader(const QString &text)
{
	const QString html = muted(text);
	if (html == header_.html)
		return;
	header_ = {html, nullptr};
	scheduleRender();
}

void DanmakuOverlay::setHint(const QString &text)
{
	const QString html = muted(text);
	if (html == hint_.html)
		return;
	hint_ = {html, nullptr};
	scheduleRender();
}

void DanmakuOverlay::setPendingSend(const QString &text)
{
	const QString html = muted(text);
	if (html == pendingSend_.html)
		return;
	pendingSend_ = {html, nullptr};
	scheduleRender();
}

void DanmakuOverlay::setFadeSeconds(int seconds)
{
	fadeMs_ = qMax(0, seconds) * qint64(1000);
	fadeTimer_.stop();
	scheduleRender();
}

void DanmakuOverlay::setLocked(bool locked)
{
	if (locked == locked_)
		return;
	locked_ = locked;
	grip_->setVisible(!locked);

	const bool wasVisible = isVisible();
	applyWindowFlags(); // changing flags hides the window
	if (wasVisible)
		show();
	scheduleRender();
}

bool DanmakuOverlay::canHideFromCapture()
{
#ifdef _WIN32
	return true;
#else
	return false;
#endif
}

bool DanmakuOverlay::setHiddenFromCapture(bool hidden)
{
	hiddenFromCapture_ = hidden;
	return applyCaptureAffinity();
}

void DanmakuOverlay::setBackgroundOpacity(int percent)
{
	opacity_ = qBound(0, percent, 100);
	scheduleRender();
}

void DanmakuOverlay::setFontPixelSize(int pixels)
{
	font_.setPixelSize(pixels);
	scheduleRender();
}

void DanmakuOverlay::paintEvent(QPaintEvent *event)
{
	// Also catches scale changes without a resize on Qt versions before DevicePixelRatioChange.
	if (devicePixelRatioF() != frameRatio_)
		scheduleRender();
	QElapsedTimer paintTime;
	paintTime.start();
	qint64 receivedNs = 0;
	QPainter painter(this);
	painter.setClipRegion(event->region());
	painter.setCompositionMode(QPainter::CompositionMode_Source);
	painter.fillRect(event->rect(), Qt::transparent);
	painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
	// Locked, the window itself is invisible: only the per-line strips and the text show over the game.
	if (!locked_) {
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setBrush(QColor(0, 0, 0, kUnlockedOpacity * 255 / 100));
		QPen pen(QColor(255, 255, 255, 140));
		pen.setStyle(Qt::DashLine);
		painter.setPen(pen);
		painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), kRadius, kRadius);
	}
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(Qt::NoPen);
	painter.setBrush(QColor(0, 0, 0, frameOpacity_ * 255 / 100));
	for (Row &row : frame_) {
		if (!event->region().intersects(row.bounds()))
			continue;
		painter.setOpacity(row.opacity);
		if (frameOpacity_ && !row.band.isEmpty())
			painter.drawRoundedRect(row.band, kBandRadius, kBandRadius);
		painter.drawImage(row.origin, row.bitmap);
		if (row.receivedNs && (!receivedNs || row.receivedNs < receivedNs))
			receivedNs = row.receivedNs;
		row.receivedNs = 0;
	}
	painter.end();
	emit framePainted(paintTime.nsecsElapsed(), receivedNs);
}

void DanmakuOverlay::mousePressEvent(QMouseEvent *event)
{
	if (!locked_ && event->button() == Qt::LeftButton && windowHandle()) {
		windowHandle()->startSystemMove();
		event->accept();
		return;
	}
	QWidget::mousePressEvent(event);
}

void DanmakuOverlay::moveEvent(QMoveEvent *event)
{
	QWidget::moveEvent(event);
	if (frameRatio_ != devicePixelRatioF())
		scheduleRender();
	if (isVisible() && !locked_)
		emit geometryEdited();
}

void DanmakuOverlay::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	grip_->move(width() - grip_->width(), height() - grip_->height());
	scheduleRender();
	if (isVisible() && !locked_)
		emit geometryEdited();
}

void DanmakuOverlay::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	// The native window may be new; display affinity belongs to the HWND.
	applyCaptureAffinity();
	render();
}

void DanmakuOverlay::hideEvent(QHideEvent *event)
{
	repaintTimer_.stop();
	fadeTimer_.stop();
	frame_.clear();
	frameSize_ = {};
	for (Line &line : lines_) {
		line.receivedNs = 0;
		line.bitmap = {};
	}
	for (Line *fixed : {&header_, &hint_, &pendingSend_})
		fixed->bitmap = {};
	QWidget::hideEvent(event);
}

void DanmakuOverlay::applyWindowFlags()
{
	Qt::WindowFlags flags = Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
				Qt::WindowDoesNotAcceptFocus | Qt::NoDropShadowWindowHint;
	if (locked_)
		flags |= Qt::WindowTransparentForInput;
	setWindowFlags(flags);
}

bool DanmakuOverlay::applyCaptureAffinity()
{
	return setCaptureExclusion(*this, hiddenFromCapture_);
}

void DanmakuOverlay::scheduleRender()
{
	// showEvent renders messages accumulated while hidden.
	if (!isVisible() || repaintTimer_.isActive())
		return;
	// A zero timeout fires once the current event batch is handled, so a burst of lines costs one render and a
	// lone line shows up immediately; only back-to-back bursts wait out the rest of the frame.
	const qint64 sinceLast = clock_.elapsed() - lastRenderMs_;
	repaintTimer_.start(static_cast<int>(qBound(qint64(0), kRepaintMs - sinceLast, qint64(kRepaintMs))));
}

QTextDocument *DanmakuOverlay::layOut(Line &line, qreal width)
{
	if (line.document && (line.document->defaultFont() != font_ || line.document->textWidth() != width))
		line.bitmap = {};
	if (!line.document) {
		line.document = std::make_unique<QTextDocument>();
		line.document->setDocumentMargin(0);
		line.document->setDefaultFont(font_);
		line.document->setHtml(line.html);
	} else if (line.document->defaultFont() != font_) {
		line.document->setDefaultFont(font_);
	}
	if (line.document->textWidth() != width)
		line.document->setTextWidth(width);
	return line.document.get();
}

QRect DanmakuOverlay::Row::bounds() const
{
	return QRectF(origin, bitmap.deviceIndependentSize()).united(band).toAlignedRect().adjusted(-1, -1, 1, 1);
}

void DanmakuOverlay::rasterize(Line &line, QSizeF extent, qreal ratio)
{
	const QSize pixels(qCeil((extent.width() + 2 * kBleed) * ratio), qCeil((extent.height() + 2 * kBleed) * ratio));
	if (line.bitmap.size() == pixels && line.bitmap.devicePixelRatio() == ratio)
		return;

	QImage text(pixels, QImage::Format_ARGB32_Premultiplied);
	text.setDevicePixelRatio(ratio);
	text.fill(Qt::transparent);
	{
		QPainter painter(&text);
		painter.translate(kBleed, kBleed);
		QAbstractTextDocumentLayout::PaintContext context;
		context.palette.setColor(QPalette::Text, Qt::white);
		line.document->documentLayout()->draw(&painter, context);
	}
	QImage outline = text;
	{
		QPainter painter(&outline);
		painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
		painter.fillRect(QRectF(QPointF(), outline.deviceIndependentSize()), QColor(0, 0, 0, 220));
	}
	line.bitmap = QImage(pixels, QImage::Format_ARGB32_Premultiplied);
	line.bitmap.setDevicePixelRatio(ratio);
	line.bitmap.fill(Qt::transparent);
	QPainter painter(&line.bitmap);
	for (const QPoint &offset : kOutline)
		painter.drawImage(offset, outline);
	painter.drawImage(0, 0, text);
}

void DanmakuOverlay::render()
{
	QElapsedTimer elapsed;
	elapsed.start();
	repaintTimer_.stop();
	fadeTimer_.stop();
	if (!isVisible())
		return;

	const qint64 now = clock_.elapsed();
	lastRenderMs_ = now;
	if (fadeMs_ > 0) {
		while (!lines_.empty() && now - lines_.front().arrivedMs >= fadeMs_ + kFadeOutMs)
			lines_.pop_front();
	}

	const qreal width = qMax(1, this->width() - 2 * kMargin);
	const qreal lineWidth = qMax<qreal>(1, width - 2 * kBandPadX);
	const qreal height = this->height() - 2 * kMargin;
	const qreal ratio = devicePixelRatioF();
	std::vector<Row> next;
	next.reserve(frame_.size() + 3);
	qreal used = 0;
	qint64 receivedNs = 0;
	const auto place = [&](Line &line, bool chat, qreal opacity) {
		const qreal y = kMargin + used;
		const qreal h = line.document->size().height();
		const qreal padX = chat ? kBandPadX : 0;
		const qreal padY = chat ? kBandPadY : 0;
		used += h + 2 * padY + kSpacing;
		if (y >= this->height() || this->width() <= kMargin) {
			line.bitmap = {};
			return;
		}
		const qreal w = qMin(line.document->idealWidth(), chat ? lineWidth : width);
		// Even an oversized wrapped message only needs the part inside the viewport.
		rasterize(line, QSizeF(w, qMin(h, this->height() - y)), ratio);
		const QRectF band = chat ? QRectF(kMargin, y, w + 2 * padX, h + 2 * padY) : QRectF();
		next.push_back({line.bitmap, QPointF(kMargin + padX - kBleed, y + padY - kBleed), band, opacity,
				line.receivedNs});
		if (line.receivedNs && (!receivedNs || line.receivedNs < receivedNs))
			receivedNs = line.receivedNs;
	};
	for (Line *fixed : {&header_, &hint_, &pendingSend_}) {
		if (fixed->html.isEmpty() || (fixed == &hint_ && locked_))
			continue;
		layOut(*fixed, width);
		place(*fixed, false, 1);
	}

	const qreal fixedHeight = used;
	// Select the newest lines that fit without dropping history when the layout changes.
	size_t first = lines_.size();
	while (first > 0) {
		const qreal lineHeight =
			layOut(lines_[first - 1], lineWidth)->size().height() + 2 * kBandPadY + kSpacing;
		if (used + lineHeight > height && first < lines_.size())
			break;
		used += lineHeight;
		first--;
	}

	used = fixedHeight;
	for (size_t i = 0; i < lines_.size(); ++i) {
		Line &line = lines_[i];
		if (i < first) {
			line.bitmap = {};
		} else {
			const qint64 fading = fadeMs_ > 0 ? now - line.arrivedMs - fadeMs_ : 0;
			place(line, true, fading > 0 ? 1.0 - qreal(fading) / kFadeOutMs : 1.0);
		}
		// A later resize can expose history, but cannot make it a new arrival.
		line.receivedNs = 0;
	}

	QRegion dirty;
	if (frameSize_ != size() || frameRatio_ != ratio || frameLocked_ != locked_) {
		dirty = rect();
	} else {
		for (size_t i = 0; i < qMax(frame_.size(), next.size()); ++i) {
			const Row *old = i < frame_.size() ? &frame_[i] : nullptr;
			const Row *row = i < next.size() ? &next[i] : nullptr;
			if (old && row && old->bitmap.cacheKey() == row->bitmap.cacheKey() &&
			    old->origin == row->origin && old->opacity == row->opacity && old->band == row->band &&
			    (row->band.isEmpty() || frameOpacity_ == opacity_))
				continue;
			if (old)
				dirty += old->bounds();
			if (row)
				dirty += row->bounds();
		}
		dirty &= rect();
	}
	frame_ = std::move(next);
	frameSize_ = size();
	frameRatio_ = ratio;
	frameOpacity_ = opacity_;
	frameLocked_ = locked_;

	// Only visible lines need fade updates.
	if (fadeMs_ > 0 && first < lines_.size()) {
		const qint64 untilFade = lines_[first].arrivedMs + fadeMs_ - now;
		fadeTimer_.start(static_cast<int>(qMax<qint64>(untilFade, kFadeStepMs)));
	}
	if (dirty.isEmpty())
		return;
	qint64 area = 0;
	for (const QRect &part : dirty)
		area += qint64(part.width()) * part.height();
	const qint64 total = qint64(this->width()) * this->height();
	const int permille = static_cast<int>((area * 1000 + total / 2) / total);
	update(dirty);
	emit frameRendered(elapsed.nsecsElapsed(), receivedNs, permille);
}

} // namespace bililive
