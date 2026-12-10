// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "UbaPlatform.h"

namespace uba
{
	// Recognize host-owned output pipes after inheritance/duplication without
	// mistaking a child's redirected pipe for a UBA logging stream.
	constexpr const wchar_t* StdPipePathPrefixes[] = { L"\\\\.\\pipe\\UbaStd-out-", L"\\\\.\\pipe\\UbaStd-err-" };
	constexpr const wchar_t* StdPipeObjectPrefixes[] = { L"\\Device\\NamedPipe\\UbaStd-out-", L"\\Device\\NamedPipe\\UbaStd-err-" };

#if PLATFORM_WINDOWS
	// The caller owns the only server handle and keeps the OVERLAPPED alive until
	// its completion has been joined.
	// Closing that handle cancels its I/O if explicit cancellation is unavailable.
	inline DWORD CancelStdPipeRead(HANDLE& handle, OVERLAPPED& overlapped,
		BOOL (WINAPI* cancelIo)(HANDLE, LPOVERLAPPED) = ::CancelIoEx)
	{
		if (cancelIo(handle, &overlapped))
			return ERROR_SUCCESS;
		DWORD error = GetLastError();
		if (error == ERROR_NOT_FOUND) // Completion won the cancellation race.
			return ERROR_SUCCESS;
		CloseHandle(handle);
		handle = INVALID_HANDLE_VALUE;
		return error;
	}

	// Only used at action boundaries after asynchronous readers have been joined.
	// A cancelled write can withdraw bytes reported by PeekNamedPipe, so every
	// boundary read must be nonblocking. Normal capture remains overlapped PIPE_WAIT.
	template<typename ReadData>
	DWORD DrainStdPipeSnapshot(HANDLE pipe, HANDLE event, DWORD available, char* buffer, DWORD bufferSize, ReadData&& readData)
	{
		if (!available)
			return ERROR_SUCCESS;
		DWORD mode = PIPE_READMODE_BYTE | PIPE_NOWAIT;
		if (!SetNamedPipeHandleState(pipe, &mode, nullptr, nullptr))
			return GetLastError();
		DWORD error = ERROR_SUCCESS;
		while (available)
		{
			OVERLAPPED overlapped = {};
			overlapped.hEvent = HANDLE(ULONG_PTR(event) | 1); // No thread-pool callback for this read.
			DWORD bytesRead = 0;
			if (!::ReadFile(pipe, buffer, available < bufferSize ? available : bufferSize, &bytesRead, &overlapped))
			{
				error = GetLastError();
				if (error == ERROR_IO_PENDING)
					error = GetOverlappedResult(pipe, &overlapped, &bytesRead, TRUE) ? ERROR_SUCCESS : GetLastError();
				if (error != ERROR_SUCCESS)
					break;
			}
			if (!bytesRead)
				break;
			readData(buffer, bytesRead);
			available -= bytesRead;
		}
		if (error == ERROR_NO_DATA || error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED)
			error = ERROR_SUCCESS;
		mode = PIPE_READMODE_BYTE | PIPE_WAIT;
		if (!SetNamedPipeHandleState(pipe, &mode, nullptr, nullptr))
			error = GetLastError();
		return error;
	}
#endif
}
