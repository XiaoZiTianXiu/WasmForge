// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

// Same declaration windows.h makes with STRICT. windef.h on its own fails without a target architecture defined
struct HWND__;
typedef HWND__* HWND;

// Optional embedding-host contract. No dependency on the UBA trace protocol.
// On an explicit source-link click, the child sends WM_COPYDATA to its parent
// and each ancestor/owner. dwData is RegisterWindowMessageW(MessageName).
// lpData contains this fixed-width header followed by pathChars UTF-16 code units,
// including a terminating NUL. Return 1 only when the host accepted the request;
// otherwise the child tries Visual Studio in the host/launch process ancestry,
// then the Windows file association. Copy the data
// before returning if opening asynchronously. Never execute the path as a command.
namespace uba
{
	static constexpr const wchar_t* SourceOpenMessageName = L"UbaVisualizer.OpenSourceFile.v1";
	struct SourceOpenRequest
	{
		unsigned int version = 1;
		unsigned int line = 0, column = 0; // One-based; zero means unspecified.
		unsigned int pathChars = 0;
	};

	struct SourceLocation;
	bool OpenSourceInParent(HWND child, HWND parent, const SourceLocation& source);
	static_assert(sizeof(SourceOpenRequest) == 16);
}
