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

#include <QWidget>

#ifdef _WIN32
#include <qt_windows.h>
#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif
#endif

namespace bililive {

// Best effort. Windows applies this to the native top-level handle, which can change on show.
inline bool setCaptureExclusion(QWidget &window, bool exclude)
{
#ifdef _WIN32
	if (!window.testAttribute(Qt::WA_WState_Created))
		return true; // applied in showEvent
	const auto hwnd = reinterpret_cast<HWND>(window.winId());
	return SetWindowDisplayAffinity(hwnd, exclude ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE) != 0;
#else
	Q_UNUSED(window);
	return !exclude;
#endif
}

} // namespace bililive
