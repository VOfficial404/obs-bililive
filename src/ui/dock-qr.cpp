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

#include "ui/dock.hpp"
#include "ui/qr-dialog.hpp"

#include <obs-module.h>

#include <QLabel>
#include <QPushButton>

namespace bililive {

namespace {

QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

QString failureText(int result, bool login)
{
	switch (result) {
	case QDialog::Rejected:
		return login ? QString() : T("Face.Cancelled");
	case QrDialog::Expired:
		return T(login ? "Login.Dialog.Expired" : "Face.Expired");
	case QrDialog::ConnectionLost:
		return T("Qr.ConnectionLost");
	case QrDialog::TooLong:
		return T("Qr.TooLong");
	default:
		return T(login ? "Login.Dialog.Failed" : "Face.Failed");
	}
}

} // namespace

void BiliDock::showLoginStatus(const QString &text)
{
	loginStatus_->setText(text);
	loginStatus_->setVisible(!text.isEmpty());
}

QrDialog *BiliDock::openQrDialog(QrPurpose purpose)
{
	closeQrDialog();
	const bool login = purpose == QrPurpose::Login;
	auto *dialog = new QrDialog(T(login ? "Login.Dialog.Title" : "Face.Title"),
				    T(login ? "Login.Dialog.Hint" : "Face.Hint"), T("Qr.Cancel"), this);
	qrDialog_ = dialog;
	connect(dialog, &QDialog::finished, this, [this, login, dialog](int result) {
		if (qrDialog_ != dialog)
			return;
		qrDialog_.clear();
		if (result == QDialog::Accepted)
			return;
		if (login) {
			showLoginStatus(failureText(result, true));
		} else if (result == QrDialog::LoginExpired) {
			finishOperation();
			logout();
			showLoginStatus(T("Login.Expired"));
		} else {
			finishOperation(failureText(result, false));
		}
	});
	dialog->setStatus(T("Qr.Preparing"));
	dialog->show();
	return dialog;
}

void BiliDock::closeQrDialog()
{
	const QPointer<QrDialog> dialog = qrDialog_;
	qrDialog_.clear();
	if (dialog)
		dialog->reject();
}

void BiliDock::beginLogin()
{
	if (broadcast_.busy() || settings_.credentials.loggedIn())
		return;
	if (qrDialog_) {
		qrDialog_->raise();
		qrDialog_->activateWindow();
		return;
	}
	showLoginStatus({});
	const QPointer<QrDialog> dialog = openQrDialog(QrPurpose::Login);
	const auto api = api_;
	runForAccount([api]() { return api->generateLoginQr(); },
		      [this, dialog](const bili::QrCode &qr) {
			      if (!dialog || !dialog->active())
				      return;
			      if (!qr.result.ok()) {
				      dialog->done(qr.result.code == bili::kNetworkError ? QrDialog::ConnectionLost
											 : QrDialog::Failed);
				      return;
			      }
			      connect(dialog, &QrDialog::pollRequested, this,
				      [this, key = qr.key]() { pollLogin(key); });
			      dialog->setStatus(T("Login.Dialog.Waiting"));
			      dialog->setContent(qr.url);
		      });
}

void BiliDock::pollLogin(const QString &key)
{
	const auto api = api_;
	const auto dialog = qrDialog_;
	runForAccount([api, key]() { return api->pollLoginQr(key); },
		      [this, dialog](const bili::QrPoll &poll) {
			      if (!dialog || !dialog->active())
				      return;
			      switch (poll.state) {
			      case bili::QrState::Waiting:
				      dialog->pollAgain(T("Login.Dialog.Waiting"));
				      break;
			      case bili::QrState::Scanned:
				      dialog->pollAgain(T("Login.Dialog.Scanned"));
				      break;
			      case bili::QrState::Expired:
				      dialog->done(QrDialog::Expired);
				      break;
			      case bili::QrState::Success:
				      dialog->accept();
				      if (!dialog || dialog->result() != QDialog::Accepted)
					      return;
				      setAccount(poll.credentials);
				      settings_.sessionUnreadable = false;
				      persist();
				      loadAccount();
				      break;
			      case bili::QrState::Failed:
				      if (poll.result.code == bili::kNetworkError)
					      dialog->pollAgain(T("Qr.Reconnecting"), true);
				      else
					      dialog->done(QrDialog::Failed);
				      break;
			      }
		      });
}

void BiliDock::beginFaceAuth(const bili::StartLiveResult &start, int areaId)
{
	const auto api = api_;
	const qint64 roomId = room_.roomId;
	const QPointer<QrDialog> dialog = openQrDialog(QrPurpose::FaceAuth);
	showStatus(T("Face.Waiting"));
	runForAccount([api, start]() { return api->beginFaceAuth(start); },
		      [this, dialog, roomId, areaId](const bili::FaceAuthChallenge &challenge) {
			      if (!dialog || !dialog->active())
				      return;
			      if (challenge.url.isEmpty()) {
				      if (challenge.code == bili::kNotLoggedIn)
					      dialog->done(QrDialog::LoginExpired);
				      else if (challenge.code == bili::kNetworkError)
					      dialog->done(QrDialog::ConnectionLost);
				      else
					      dialog->done(QrDialog::Failed);
				      return;
			      }
			      connect(dialog, &QrDialog::pollRequested, this,
				      [this, challenge, roomId, areaId]() { pollFaceAuth(challenge, roomId, areaId); });
			      dialog->setStatus(T("Face.Waiting"));
			      dialog->setContent(challenge.url);
		      });
}

void BiliDock::pollFaceAuth(const bili::FaceAuthChallenge &challenge, qint64 roomId, int areaId)
{
	const auto api = api_;
	const auto dialog = qrDialog_;
	runForAccount([api, roomId, challenge]() { return api->faceAuthStatus(roomId, challenge); },
		      [this, dialog, roomId, areaId](bili::FaceAuthState state) {
			      if (!dialog || !dialog->active())
				      return;
			      switch (state) {
			      case bili::FaceAuthState::Waiting:
				      dialog->pollAgain(T("Face.Waiting"));
				      break;
			      case bili::FaceAuthState::Verified:
				      if (broadcast_.live() || broadcast_.phase() != BroadcastState::Phase::Verifying ||
					  roomId != room_.roomId) {
					      dialog->reject();
					      return;
				      }
				      dialog->accept();
				      if (!dialog || dialog->result() != QDialog::Accepted)
					      return;
				      appendSystem(T("Face.Done"));
				      submitStart(areaId, true);
				      break;
			      case bili::FaceAuthState::Expired:
				      dialog->done(QrDialog::Expired);
				      break;
			      case bili::FaceAuthState::NetworkError:
				      dialog->pollAgain(T("Qr.Reconnecting"), true);
				      break;
			      case bili::FaceAuthState::LoginExpired:
				      dialog->done(QrDialog::LoginExpired);
				      break;
			      case bili::FaceAuthState::Failed:
				      dialog->done(QrDialog::Failed);
				      break;
			      }
		      });
}

} // namespace bililive
