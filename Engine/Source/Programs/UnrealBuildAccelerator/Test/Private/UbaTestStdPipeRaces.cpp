// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "UbaStdPipe.h"
#include "UbaHash.h"
#include "UbaTest.h"

#if PLATFORM_WINDOWS
UBA_DEFINE_TEST_GROUP(StdPipeRaces, 101)

namespace uba
{
	struct StdPipeRaceFixture
	{
		~StdPipeRaceFixture()
		{
			// Close both ends before joining so failed assertions cannot strand I/O.
			if (client != INVALID_HANDLE_VALUE)
				CloseHandle(client);
			if (writing)
				WaitForSingleObject(write.hEvent, INFINITE);
			if (server != INVALID_HANDLE_VALUE && reading)
				CancelIoEx(server, &read);
			if (reading)
				WaitForSingleObject(readEvent, INFINITE);
			if (io)
			{
				WaitForThreadpoolIoCallbacks(io, FALSE);
				CloseThreadpoolIo(io);
			}
			if (server != INVALID_HANDLE_VALUE)
				CloseHandle(server);
			if (readEvent) CloseHandle(readEvent);
			if (write.hEvent) CloseHandle(write.hEvent);
		}

		bool Create(LoggerWithWriter& logger)
		{
			Guid guid;
			CHECK_TRUE(CreateGuid(guid));
			StringBuffer<> name(StdPipePathPrefixes[0]);
			name.Append(GuidToString(guid).str);
			server = CreateNamedPipeW(name.data, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
				PIPE_TYPE_BYTE | PIPE_WAIT, 1, 0, sizeof(buffer), 0, nullptr);
			CHECK_TRUE(server != INVALID_HANDLE_VALUE);
			client = ::CreateFileW(name.data, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
			CHECK_TRUE(client != INVALID_HANDLE_VALUE);
			readEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
			read.hEvent = readEvent;
			write.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
			CHECK_TRUE(read.hEvent && write.hEvent);
			io = CreateThreadpoolIo(server, Completed, this, nullptr);
			CHECK_TRUE(io != nullptr);
			return true;
		}

		bool StartRead(LoggerWithWriter& logger)
		{
			StartThreadpoolIo(io);
			if (!ReadFile(server, buffer, sizeof(buffer), nullptr, &read) && GetLastError() != ERROR_IO_PENDING)
			{
				CancelThreadpoolIo(io);
				return logger.Error(TC("Failed to start test pipe read"));
			}
			reading = true;
			return true;
		}

		bool StartWrite(LoggerWithWriter& logger, u32 size)
		{
			CHECK_TRUE(!writing);
			payload.resize(size);
			CHECK_TRUE(WriteFile(client, payload.data(), size, nullptr, &write) || GetLastError() == ERROR_IO_PENDING);
			writing = true;
			return true;
		}

		static void CALLBACK Completed(PTP_CALLBACK_INSTANCE, void* context, void*, ULONG error, ULONG_PTR bytes, PTP_IO)
		{
			auto& self = *(StdPipeRaceFixture*)context;
			++self.callbacks;
			self.callbackError = error;
			self.callbackBytes = u32(bytes);
			SetEvent(self.readEvent);
		}

		HANDLE server = INVALID_HANDLE_VALUE;
		HANDLE client = INVALID_HANDLE_VALUE;
		HANDLE readEvent = nullptr;
		PTP_IO io = nullptr;
		OVERLAPPED read = {};
		OVERLAPPED write = {};
		bool reading = false;
		bool writing = false;
		char buffer[4096];
		Vector<char> payload;
		u32 callbacks = 0;
		ULONG callbackError = 0;
		u32 callbackBytes = 0;
	};

	UBA_TEST(StdPipeRaces, CancelledWriteSnapshot)
	{
		StdPipeRaceFixture pipe;
		CHECK_TRUE(pipe.Create(logger));
		CHECK_TRUE(pipe.StartWrite(logger, 16 * 1024 * 1024));
		DWORD before = 0, after = 0, ignored = 0;
		CHECK_TRUE(PeekNamedPipe(pipe.server, nullptr, 0, nullptr, &before, nullptr));
		CHECK_TRUE(before != 0);
		CHECK_TRUE(CancelIoEx(pipe.client, &pipe.write));
		CHECK_TRUE(WaitForSingleObject(pipe.write.hEvent, 5000) == WAIT_OBJECT_0);
		CHECK_TRUE(!GetOverlappedResult(pipe.client, &pipe.write, &ignored, FALSE) && GetLastError() == ERROR_OPERATION_ABORTED);
		pipe.writing = false;
		CHECK_TRUE(PeekNamedPipe(pipe.server, nullptr, 0, nullptr, &after, nullptr));
		CHECK_TRUE(after <= before);

		u32 received = 0;
		CHECK_TRUE(DrainStdPipeSnapshot(pipe.server, pipe.read.hEvent, before, pipe.buffer, DWORD(sizeof(pipe.buffer)),
			[&](char*, DWORD bytes) { received += bytes; }) == ERROR_SUCCESS);
		CHECK_TRUE(received == after);
		WaitForThreadpoolIoCallbacks(pipe.io, FALSE);
		CHECK_TRUE(pipe.callbacks == 0); // Boundary reads must not reach the I/O pool.
		DWORD mode = 0;
		CHECK_TRUE(GetNamedPipeHandleStateW(pipe.server, &mode, nullptr, nullptr, nullptr, nullptr, 0));
		CHECK_TRUE(!(mode & PIPE_NOWAIT));

		// Reuse must return to ordinary completion-driven capture.
		CHECK_TRUE(pipe.StartRead(logger));
		CHECK_TRUE(pipe.StartWrite(logger, 4));
		CHECK_TRUE(WaitForSingleObject(pipe.read.hEvent, 5000) == WAIT_OBJECT_0);
		WaitForThreadpoolIoCallbacks(pipe.io, FALSE);
		CHECK_TRUE(pipe.callbacks == 1 && pipe.callbackError == ERROR_SUCCESS && pipe.callbackBytes == 4);
		return true;
	}

	static BOOL WINAPI RejectStdPipeCancel(HANDLE, LPOVERLAPPED)
	{
		SetLastError(ERROR_ACCESS_DENIED);
		return FALSE;
	}

	UBA_TEST(StdPipeRaces, FailedReadCancellation)
	{
		StdPipeRaceFixture pipe;
		CHECK_TRUE(pipe.Create(logger));
		// Production reads use callback notification, not a per-read kernel event.
		pipe.read.hEvent = nullptr;
		CHECK_TRUE(pipe.StartRead(logger));
		CHECK_TRUE(CancelStdPipeRead(pipe.server, pipe.read, RejectStdPipeCancel) == ERROR_ACCESS_DENIED);
		CHECK_TRUE(pipe.server == INVALID_HANDLE_VALUE);
		CHECK_TRUE(WaitForSingleObject(pipe.readEvent, 5000) == WAIT_OBJECT_0);
		WaitForThreadpoolIoCallbacks(pipe.io, FALSE);
		CHECK_TRUEF(pipe.callbacks == 1 && (pipe.callbackError == ERROR_OPERATION_ABORTED || pipe.callbackError == ERROR_BROKEN_PIPE),
			TC("Expected one cancelled/closed-pipe completion, got %u callbacks, error %u"), pipe.callbacks, pipe.callbackError);
		return true;
	}
}
#endif
