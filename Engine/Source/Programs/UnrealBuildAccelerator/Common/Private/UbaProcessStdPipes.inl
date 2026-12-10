// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Included inside namespace uba after PipeReader. One outstanding read per
// stream; Windows' shared I/O thread pool runs only on completion, never on a timer.
struct ProcessImpl::StdPipes
{
	struct Pipe
	{
		Pipe(StdPipes& o, LogEntryType type) : owner(o), reader(o.process, type) {}
		StdPipes& owner;
		PipeReader reader;
		HANDLE handle = INVALID_HANDLE_VALUE;
		PTP_IO io = nullptr;
		OVERLAPPED overlapped = {};
		char buffer[16 * 1024];
		bool pending = false;
		bool closed = false;
	};

	StdPipes(ProcessImpl& p) : process(p), pipes{ { *this, LogEntryType_Info }, { *this, LogEntryType_Error } } {}
	~StdPipes()
	{
		Stop();
		#pragma warning(push)
		#pragma warning(disable:6001) // analyzer misses the member initializers of the pipes array elements
		for (auto& pipe : pipes)
		{
			if (pipe.io)
				CloseThreadpoolIo(pipe.io);
			if (pipe.handle != INVALID_HANDLE_VALUE)
				CloseHandle(pipe.handle);
		}
		#pragma warning(pop)
		if (drainEvent)
			CloseHandle(drainEvent);
	}

	bool Create(HANDLE (&inheritedHandles)[3])
	{
		SECURITY_ATTRIBUTES sa = { sizeof(sa), nullptr, TRUE };
		for (u32 i = 0; i != 2; ++i)
		{
			Pipe& pipe = pipes[i];
			Guid guid;
			if (!CreateGuid(guid))
				return false;
			StringBuffer<> name(StdPipePathPrefixes[i]);
			name.Append(GuidToString(guid).str);
			// Duplex grants FILE_WRITE_ATTRIBUTES for the boundary-only wait-mode
			// change. Child handles remain write-only, and the host never writes.
			pipe.handle = CreateNamedPipeW(name.data, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
				PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 0, sizeof(pipe.buffer), 0, nullptr);
			if (pipe.handle == INVALID_HANDLE_VALUE)
				return false;
			inheritedHandles[i + 1] = CreateFileW(name.data, GENERIC_WRITE, 0, &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (inheritedHandles[i + 1] == INVALID_HANDLE_VALUE)
				return false;
			// Opening the client end connects this single-instance pipe before any I/O.
			pipe.io = CreateThreadpoolIo(pipe.handle, Completed, &pipe, nullptr);
			if (!pipe.io)
				return false;
		}
		inheritedHandles[0] = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		return inheritedHandles[0] != INVALID_HANDLE_VALUE;
	}

	void Start()
	{
		SCOPED_FUTEX(lock, scope);
		running = true;
		for (auto& pipe : pipes)
			if (pipe.io && !pipe.closed)
				Read(pipe);
	}

	void Read(Pipe& pipe) // lock held, no other read outstanding
	{
		UBA_ASSERT(!pipe.pending);
		pipe.overlapped = {};
		pipe.pending = true;
		StartThreadpoolIo(pipe.io);
		if (::ReadFile(pipe.handle, pipe.buffer, sizeof(pipe.buffer), nullptr, &pipe.overlapped))
			return; // Synchronous success also queues a completion.
		DWORD error = GetLastError();
		if (error == ERROR_IO_PENDING)
			return;
		CancelThreadpoolIo(pipe.io);
		pipe.pending = false;
		pipe.closed = true;
		LogError(error);
	}

	static void CALLBACK Completed(PTP_CALLBACK_INSTANCE, void* context, void*, ULONG error, ULONG_PTR bytesRead, PTP_IO)
	{
		auto& pipe = *(Pipe*)context;
		auto& owner = pipe.owner;
		SCOPED_FUTEX(owner.lock, scope);
		pipe.pending = false;
		if (error == ERROR_SUCCESS && bytesRead)
		{
			pipe.reader.ReadData(pipe.buffer, u32(bytesRead));
			if (owner.running)
				owner.Read(pipe);
		}
		else if (error != ERROR_OPERATION_ABORTED || owner.running)
		{
			pipe.closed = true;
			owner.LogError(error);
		}
		if (!owner.running && owner.ReadsIdle())
			owner.pauseEvent.Set();
	}

	bool ReadsIdle() const // lock held
	{
		return !pipes[0].pending && !pipes[1].pending;
	}

	// Serialize cancellation against callback rearming, then join without holding
	// the callback lock. Keep completed bytes: never cancel queued callbacks.
	void Pause()
	{
		if (!pipes[0].io && !pipes[1].io)
			return;
		bool pending;
		{
			SCOPED_FUTEX(lock, scope);
			running = false;
			pending = !ReadsIdle();
			if (pending)
				pauseEvent.Reset();
			for (u32 i = 0; i != 2; ++i)
			{
				if (pipes[i].pending)
				{
					DWORD error = CancelStdPipeRead(pipes[i].handle, pipes[i].overlapped);
					if (error != ERROR_SUCCESS)
					{
						pipes[i].closed = true;
						LogError(error);
					}
				}
			}
		}
		// The last completion signals the barrier, including close-on-cancel-failure.
		// Ordinary reads need no per-stream event or per-read event signalling.
		if (pending)
			pauseEvent.IsSet();
		for (u32 i = 0; i != 2; ++i)
		{
			auto& pipe = pipes[i];
			if (pipe.io)
				WaitForThreadpoolIoCallbacks(pipe.io, FALSE);
		}
	}

	// Called only while paused, at an action boundary. Consume a finite snapshot,
	// not EOF: an untracked descendant may still hold an inherited write handle.
	void Flush()
	{
		DWORD available[2] = {};
		for (u32 i = 0; i != 2; ++i)
			if (pipes[i].io && !pipes[i].closed && !PeekNamedPipe(pipes[i].handle, nullptr, 0, nullptr, &available[i], nullptr))
				LogError(GetLastError());
		for (u32 i = 0; i != 2; ++i)
		{
			auto& pipe = pipes[i];
			if (available[i])
			{
				// Most detoured jobs never use this event: their output arrives by
				// RPC or is already consumed by the completion callbacks.
				if (!drainEvent)
					drainEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
				if (!drainEvent)
					LogError(GetLastError());
				else
					LogError(DrainStdPipeSnapshot(pipe.handle, drainEvent, available[i], pipe.buffer, DWORD(sizeof(pipe.buffer)),
						[&](char* data, DWORD size) { pipe.reader.ReadData(data, size); }));
			}
			pipe.reader.Flush();
		}
	}

	void Stop()
	{
		if (stopped)
			return;
		stopped = true;
		Pause();
		Flush();
	}

	void LogError(DWORD error)
	{
		if (error != ERROR_SUCCESS && error != ERROR_BROKEN_PIPE && error != ERROR_PIPE_NOT_CONNECTED)
		{
			failed = true;
			process.m_session.m_logger.Error(TC("Standard pipe I/O failed (%s)"), LastErrorToText(error).data);
			// A writer must not be left blocked on a full pipe after its reader fails.
			process.Cancel();
		}
	}

	ProcessImpl& process;
	Pipe pipes[2];
	Futex lock;
	EventSlim pauseEvent{ EventResetType_Manual };
	HANDLE drainEvent = nullptr;
	bool failed = false; // Read only after Pause/Stop has joined the callbacks.
	bool running = false;
	bool stopped = false;
};
