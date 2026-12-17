#pragma once

#define IDD_COLORS 201
#define IDC_HEX 202
#define IDC_NOFILL 203

#ifndef RC_INVOKED
#include <windows.h>
#include <optional>

bool PickDrawingColor(HWND owner, POINT anchor, bool allowNone, std::optional<UINT32>& value);
#endif
