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

#include <QDialog>
#include <QTimer>

class QLabel;

namespace bililive {

// Each dialog owns one polling session. A reply schedules the next request, so polls never overlap.
class QrDialog : public QDialog {
	Q_OBJECT

public:
	enum Result { Expired = 2, Failed, ConnectionLost, LoginExpired, TooLong };

	QrDialog(const QString &title, const QString &hint, const QString &cancel, QWidget *parent = nullptr,
		 int timeoutMs = 180000);

	bool active() const;
	void setContent(const QString &text);
	void setStatus(const QString &status);
	void pollAgain(const QString &status, bool networkError = false);
	void done(int result) override;

signals:
	void pollRequested();

protected:
	void showEvent(QShowEvent *event) override;

private:
	QLabel *image_;
	QLabel *status_;
	QTimer poll_;
	QTimer expiry_;
	int failures_ = 0;
	bool finished_ = false;
};

} // namespace bililive
