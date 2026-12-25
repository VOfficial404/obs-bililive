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

#pragma once

#include <QElapsedTimer>
#include <QFont>
#include <QImage>
#include <QTimer>
#include <QWidget>

#include <deque>
#include <memory>
#include <vector>

class QSizeGrip;
class QTextDocument;

namespace bililive {

// Frameless, always-on-top danmaku window for reading chat over a game.
// Unlocked it can be dragged and resized; locked it lets every click through to the window below.
// Keep it parentless: an owned window disappears when OBS is minimized.
//
// Styled like a game's chat box: one line per message on its own translucent strip, newest at the bottom.
// The text is laid out with one QTextDocument per line and drawn into a cached image. A new line is drawn as soon as
// the event batch that brought it is handled, then at most every kRepaintMs: no widget per line, and nothing at all
// is laid out while the window is hidden.
class DanmakuOverlay : public QWidget {
	Q_OBJECT

public:
	explicit DanmakuOverlay(QWidget *parent = nullptr);
	~DanmakuOverlay() override;

	// Pass steady_clock nanoseconds for live messages only. History uses zero.
	void appendLine(const QString &html, qint64 receivedNs = 0);
	void clearLines();
	void setHeader(const QString &text);
	void setHint(const QString &text);
	void setPendingSend(const QString &text);

	void setLocked(bool locked);
	// Keeps the window out of display/window capture (Windows 10 2004+); false when the system refused.
	bool setHiddenFromCapture(bool hidden);
	static bool canHideFromCapture();
	void setBackgroundOpacity(int percent);
	void setFontPixelSize(int pixels);
	// Lines fade out over a second once they are this old, as in LiveHime; 0 keeps them until pushed out.
	void setFadeSeconds(int seconds);

signals:
	// Moved or resized by the user.
	void geometryEdited();
	void frameRendered(qint64 renderNs, qint64 receivedNs, int repaintedPermille);
	void framePainted(qint64 durationNs, qint64 receivedNs);

protected:
	void paintEvent(QPaintEvent *event) override;
	void mousePressEvent(QMouseEvent *event) override;
	void moveEvent(QMoveEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;

private:
	struct Line {
		QString html;
		std::unique_ptr<QTextDocument> document; // laid out on first draw
		qint64 arrivedMs = 0;                    // on clock_
		qint64 receivedNs = 0;
		QImage bitmap = {};
	};

	// Shared images keep the last committed frame paintable during a coalesced edit.
	struct Row {
		QImage bitmap;
		QPointF origin;
		QRectF band;
		qreal opacity;
		qint64 receivedNs;
		QRect bounds() const;
	};

	void applyWindowFlags();
	bool applyCaptureAffinity();
	void scheduleRender();
	void render();
	QTextDocument *layOut(Line &line, qreal width);
	void rasterize(Line &line, QSizeF extent, qreal ratio);

	QSizeGrip *grip_;
	QTimer repaintTimer_;
	QTimer fadeTimer_; // wakes render() when the oldest line starts or keeps fading
	QElapsedTimer clock_;
	qint64 lastRenderMs_ = 0; // on clock_
	qint64 fadeMs_ = 0;
	QFont font_;
	std::deque<Line> lines_;
	Line header_;
	Line hint_;
	Line pendingSend_;
	std::vector<Row> frame_;
	QSize frameSize_;
	qreal frameRatio_ = 0;
	int frameOpacity_ = 0;
	bool frameLocked_ = false;
	bool locked_ = false;
	bool hiddenFromCapture_ = false;
	int opacity_ = 40;
};

} // namespace bililive
