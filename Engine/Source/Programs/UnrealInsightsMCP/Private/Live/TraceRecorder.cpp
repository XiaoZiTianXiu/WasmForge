// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TraceRecorder.h"

#include "Containers/Array.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/FileManager.h"
#include "HAL/FileManagerGeneric.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "HAL/RunnableThread.h"
#include "IPAddress.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "SocketSubsystem.h"
#include "Sockets.h"
#include "Trace/DataStream.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#else
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace UE::InsightsMCP::LiveTrace
{
namespace
{
	/** How much one read takes from the connection at most. */
	constexpr int32 ReadBufferSize = 256 * 1024;

	/** How often the thread checks for a connection, or for being abandoned, while it listens. */
	constexpr float ListenPollSeconds = 0.05f;

	/** The ports a recorder for a target on another computer tries, on every interface: those of Unreal Insights' direct connections. */
	constexpr int32 FirstRemotePort = 1986;
	constexpr int32 NumRemotePorts = 16;

	/**
	 * A file handle around a native one, for the file CreateNewFile creates: IPlatformFile cannot create a file only if
	 * none exists, and a file opened again by its path could be another one by then (one put in its place).
	 */
	class FNativeFileHandle final : public IFileHandle
	{
	public:
#if PLATFORM_WINDOWS
		explicit FNativeFileHandle(HANDLE InFile) : File(InFile) {}
		virtual ~FNativeFileHandle() override { ::CloseHandle(File); }

		virtual int64 Tell() override
		{
			LARGE_INTEGER Position = {};
			LARGE_INTEGER Zero = {};
			return ::SetFilePointerEx(File, Zero, &Position, FILE_CURRENT) ? Position.QuadPart : -1;
		}
		virtual bool Seek(int64 NewPosition) override { return Move(NewPosition, FILE_BEGIN); }
		virtual bool SeekFromEnd(int64 NewPositionRelativeToEnd) override { return Move(NewPositionRelativeToEnd, FILE_END); }
		virtual bool Read(uint8* Destination, int64 BytesToRead) override
		{
			while (BytesToRead > 0)
			{
				DWORD BytesRead = 0;
				if (!::ReadFile(File, Destination, DWORD(FMath::Min<int64>(BytesToRead, MaxChunk)), &BytesRead, nullptr) || BytesRead == 0)
				{
					return false;
				}
				Destination += BytesRead;
				BytesToRead -= BytesRead;
			}
			return true;
		}
		virtual bool Write(const uint8* Source, int64 BytesToWrite) override
		{
			while (BytesToWrite > 0)
			{
				DWORD BytesWritten = 0;
				if (!::WriteFile(File, Source, DWORD(FMath::Min<int64>(BytesToWrite, MaxChunk)), &BytesWritten, nullptr) || BytesWritten == 0)
				{
					return false;
				}
				Source += BytesWritten;
				BytesToWrite -= BytesWritten;
			}
			return true;
		}
		virtual bool Flush(const bool bFullFlush) override { return !bFullFlush || ::FlushFileBuffers(File); }
		virtual bool Truncate(int64 NewSize) override
		{
			const int64 Position = Tell();
			return Position >= 0 && Seek(NewSize) && ::SetEndOfFile(File) && Seek(FMath::Min(Position, NewSize));
		}

	private:
		static constexpr int64 MaxChunk = 1 << 30;

		bool Move(int64 Distance, DWORD Method)
		{
			LARGE_INTEGER Offset;
			Offset.QuadPart = Distance;
			return ::SetFilePointerEx(File, Offset, nullptr, Method) != 0;
		}

		HANDLE File;
#else
		explicit FNativeFileHandle(int InFile) : File(InFile) {}
		virtual ~FNativeFileHandle() override { close(File); }

		virtual int64 Tell() override { return lseek(File, 0, SEEK_CUR); }
		virtual bool Seek(int64 NewPosition) override { return lseek(File, NewPosition, SEEK_SET) >= 0; }
		virtual bool SeekFromEnd(int64 NewPositionRelativeToEnd) override { return lseek(File, NewPositionRelativeToEnd, SEEK_END) >= 0; }
		virtual bool Read(uint8* Destination, int64 BytesToRead) override
		{
			while (BytesToRead > 0)
			{
				const ssize_t BytesRead = read(File, Destination, size_t(BytesToRead));
				if (BytesRead < 0 && errno == EINTR)
				{
					continue;
				}
				if (BytesRead <= 0)
				{
					return false;
				}
				Destination += BytesRead;
				BytesToRead -= BytesRead;
			}
			return true;
		}
		virtual bool Write(const uint8* Source, int64 BytesToWrite) override
		{
			while (BytesToWrite > 0)
			{
				const ssize_t BytesWritten = write(File, Source, size_t(BytesToWrite));
				if (BytesWritten < 0 && errno == EINTR)
				{
					continue;
				}
				if (BytesWritten <= 0)
				{
					return false;
				}
				Source += BytesWritten;
				BytesToWrite -= BytesWritten;
			}
			return true;
		}
		virtual bool Flush(const bool bFullFlush) override { return !bFullFlush || fsync(File) == 0; }
		virtual bool Truncate(int64 NewSize) override { return ftruncate(File, NewSize) == 0; }

	private:
		int File;
#endif

	public:
		virtual bool ReadAt(uint8* Destination, int64 BytesToRead, int64 Offset) override { return Seek(Offset) && Read(Destination, BytesToRead); }
	};

#if PLATFORM_WINDOWS
	/** A full path as CreateFileW takes it: backslashes only, and the prefix that lifts MAX_PATH, as IPlatformFile adds it. */
	FString ToNativePath(const FString& Path)
	{
		FString NativePath = Path.Replace(TEXT("/"), TEXT("\\"));
		if (NativePath.Len() >= MAX_PATH && !NativePath.StartsWith(TEXT("\\\\?\\")))
		{
			NativePath = NativePath.StartsWith(TEXT("\\\\")) ? TEXT("\\\\?\\UNC\\") + NativePath.RightChop(2) : TEXT("\\\\?\\") + NativePath;
		}
		return NativePath;
	}
#endif

	/**
	 * Creates the file, and opens it, in one step that fails when one exists (bOutExists then), even a link: so that no
	 * other file can take its name, or its place, before the recording. Null when it fails.
	 */
	TUniquePtr<IFileHandle> CreateNewFile(const FString& Path, bool& bOutExists)
	{
		bOutExists = false;
#if PLATFORM_WINDOWS
		const HANDLE File = ::CreateFileW(*ToNativePath(Path), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (File == INVALID_HANDLE_VALUE)
		{
			const DWORD ErrorCode = ::GetLastError();
			bOutExists = ErrorCode == ERROR_FILE_EXISTS || ErrorCode == ERROR_ALREADY_EXISTS;
			return nullptr;
		}
		return MakeUnique<FNativeFileHandle>(File);
#else
		// The mode IPlatformFile::OpenWrite gives a new file, less the process's umask. O_EXCL fails on a link too.
		const int File = open(TCHAR_TO_UTF8(*Path), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0664);
		if (File < 0)
		{
			bOutExists = errno == EEXIST;
			return nullptr;
		}
		// The advisory lock IPlatformFile's writer takes, so that another writer through it refuses the file.
		flock(File, LOCK_EX | LOCK_NB);
		return MakeUnique<FNativeFileHandle>(File);
#endif
	}

	/**
	 * Opens the file that truncate overwrites, creating it when there is none, in one step that also tells whether it did
	 * (bOutCreated), so that failure cleanup deletes only a file the recorder created. On Linux and Mac no swap of the path
	 * can redirect it either: a link is refused (O_NOFOLLOW), a FIFO cannot block the open (O_NONBLOCK), and what was
	 * opened must be a regular file (fstat); on Windows it must be a disk file. The contents stay until Truncate. Null,
	 * with OutError, when it cannot be opened.
	 */
	TUniquePtr<IFileHandle> OpenForOverwrite(const FString& Path, bool& bOutCreated, FString& OutError)
	{
#if PLATFORM_WINDOWS
		const FString NativePath = ToNativePath(Path);
		bOutCreated = true;
		HANDLE File = ::CreateFileW(*NativePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (File == INVALID_HANDLE_VALUE && (::GetLastError() == ERROR_FILE_EXISTS || ::GetLastError() == ERROR_ALREADY_EXISTS))
		{
			bOutCreated = false;
			File = ::CreateFileW(*NativePath, GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		}
		if (File == INVALID_HANDLE_VALUE || ::GetFileType(File) != FILE_TYPE_DISK)
		{
			if (File != INVALID_HANDLE_VALUE)
			{
				::CloseHandle(File);
			}
			OutError = FString::Printf(TEXT("The file %s could not be created or opened for writing."), *Path);
			return nullptr;
		}
		return MakeUnique<FNativeFileHandle>(File);
#else
		const FTCHARToUTF8 Utf8Path(*Path);
		// The mode and the advisory lock IPlatformFile's writer uses.
		bOutCreated = true;
		int File = open(Utf8Path.Get(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0664);
		if (File < 0 && errno == EEXIST)
		{
			bOutCreated = false;
			File = open(Utf8Path.Get(), O_WRONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
		}
		struct stat Stat;
		if (File < 0 || fstat(File, &Stat) != 0 || !S_ISREG(Stat.st_mode))
		{
			if (File >= 0)
			{
				close(File);
			}
			OutError = FString::Printf(TEXT("%s could not be opened as a regular file (truncate overwrites only a regular file, not a link or a FIFO)."), *Path);
			return nullptr;
		}
		if (flock(File, LOCK_EX | LOCK_NB) != 0 && (errno == EWOULDBLOCK || errno == EAGAIN))
		{
			close(File);
			OutError = FString::Printf(TEXT("%s is being written by another process."), *Path);
			return nullptr;
		}
		fcntl(File, F_SETFL, fcntl(File, F_GETFL) & ~O_NONBLOCK);
		return MakeUnique<FNativeFileHandle>(File);
#endif
	}

	/**
	 * A listening socket: on 127.0.0.1 on a port the system picks, or on every interface on the first free port from
	 * FirstRemotePort. Non-blocking, so that a connection aborted between the wait and the accept cannot block the
	 * accept. Null when there is none.
	 */
	FSocket* CreateListener(bool bLoopbackOnly)
	{
		ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
		if (SocketSubsystem == nullptr)
		{
			return nullptr;
		}
		TSharedRef<FInternetAddr> Address = SocketSubsystem->CreateInternetAddr(FNetworkProtocolTypes::IPv4);
		if (bLoopbackOnly)
		{
			Address->SetLoopbackAddress();
		}
		else
		{
			Address->SetAnyAddress();
		}
		for (int32 Index = 0; Index < (bLoopbackOnly ? 1 : NumRemotePorts); ++Index)
		{
			FSocket* Listener = SocketSubsystem->CreateSocket(NAME_Stream, TEXT("UnrealInsightsMCP recorder listener"), FNetworkProtocolTypes::IPv4);
			if (Listener == nullptr)
			{
				return nullptr;
			}
			// No SetReuseAddr: it sets SO_REUSEPORT too where there is one, which lets two listeners share a port, and on
			// Windows SO_REUSEADDR lets a socket take a port that another one listens on. A port that is still in use, by
			// a listener, a connection or one waiting out TIME_WAIT, fails the bind, and the next port is tried.
			Address->SetPort(bLoopbackOnly ? 0 : FirstRemotePort + Index);
			if (Listener->SetNonBlocking(true) && Listener->Bind(*Address) && Listener->Listen(/*MaxBacklog*/ 4))
			{
				return Listener;
			}
			Listener->Close();
			SocketSubsystem->DestroySocket(Listener);
		}
		return nullptr;
	}
}

const TCHAR* LexToString(ERecorderState State)
{
	switch (State)
	{
	case ERecorderState::Listening:
		return TEXT("listening");
	case ERecorderState::Connected:
		return TEXT("connected");
	case ERecorderState::Closing:
		return TEXT("closing");
	case ERecorderState::Complete:
		return TEXT("complete");
	case ERecorderState::Truncated:
		return TEXT("truncated");
	case ERecorderState::Failed:
		return TEXT("failed");
	default:
		return TEXT("unknown");
	}
}

TSharedPtr<FTraceRecorder> FTraceRecorder::Start(const FString& FilePath, bool bOverwrite, bool bLoopbackOnly, FString& OutError)
{
	IFileManager& FileManager = IFileManager::Get();
	FileManager.MakeDirectory(*FPaths::GetPath(FilePath), /*Tree*/ true);
	bool bCreatedFile = false;
	TUniquePtr<IFileHandle> ReservedFile;
	if (!bOverwrite)
	{
		// Kept open for the recording.
		bool bExists = false;
		ReservedFile = CreateNewFile(FilePath, bExists);
		if (!ReservedFile.IsValid())
		{
			OutError = bExists
				? FString::Printf(TEXT("The file %s exists; truncate overwrites it."), *FilePath)
				: FString::Printf(TEXT("The file %s could not be created."), *FilePath);
			return nullptr;
		}
		bCreatedFile = true;
	}
	else
	{
		// Opened now, so that the start fails before the target is told anything, and kept for the recording, so that
		// no path is opened again later. An existing file keeps its contents until the connection comes.
		ReservedFile = OpenForOverwrite(FilePath, bCreatedFile, OutError);
		if (!ReservedFile.IsValid())
		{
			return nullptr;
		}
	}

	TSharedPtr<FTraceRecorder> Recorder = MakeShareable(new FTraceRecorder());
	Recorder->bCreatedFile = bCreatedFile;
	Recorder->ReservedFile = MoveTemp(ReservedFile);
	Recorder->Listener = CreateListener(bLoopbackOnly);
	if (Recorder->Listener == nullptr)
	{
		// Closed before the delete, which Windows refuses for an open file.
		Recorder->ReservedFile.Reset();
		if (bCreatedFile)
		{
			FileManager.Delete(*FilePath, /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true);
		}
		OutError = bLoopbackOnly ? FString(TEXT("The recorder could not listen on 127.0.0.1."))
			: FString(TEXT("The recorder found no free port from 1986 to 2001 to listen on."));
		return nullptr;
	}
	Recorder->Port = static_cast<uint16>(Recorder->Listener->GetPortNo());
	Recorder->Status.FilePath = FilePath;
	Recorder->Status.ListenAddress = bLoopbackOnly ? TEXT("127.0.0.1") : TEXT("0.0.0.0");
	Recorder->Status.Port = Recorder->Port;
	Recorder->Status.StartSeconds = FPlatformTime::Seconds();
	Recorder->Thread.Reset(FRunnableThread::Create(Recorder.Get(), TEXT("McpTraceRecorder"), 128 * 1024));
	if (!Recorder->Thread.IsValid())
	{
		Recorder->DestroyListener();
		Recorder->ReservedFile.Reset();
		if (bCreatedFile)
		{
			FileManager.Delete(*FilePath, /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true);
		}
		OutError = TEXT("The recorder's thread could not be created.");
		return nullptr;
	}
	return Recorder;
}

FTraceRecorder::~FTraceRecorder()
{
	if (Thread.IsValid())
	{
		// Returns at once for a recorder that listens or has finished. The owner keeps a recorder whose thread still
		// reads (HasThreadReturned), since nothing can end its read from here.
		Abandon(TEXT("The recorder was released before a connection came."));
		Thread->WaitForCompletion();
		Thread.Reset();
	}
	DestroyListener();
	Stream.Reset();
	ReservedFile.Reset();
}

void FTraceRecorder::DestroyListener()
{
	if (Listener != nullptr)
	{
		Listener->Close();
		ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(Listener);
		Listener = nullptr;
	}
}

void FTraceRecorder::Fail(const FString& Error)
{
	DestroyListener();
	// Closed before the delete, which Windows refuses for an open file.
	ReservedFile.Reset();
	if (Stream.IsValid())
	{
		// Closes the connection and the file. Reached through the interface: FDirectSocketStream makes Close private.
		static_cast<UE::Trace::IInDataStream&>(*Stream).Close();
	}
	FString FilePath;
	{
		FScopeLock ScopeLock(&Lock);
		FilePath = Status.FilePath;
		Status.State = ERecorderState::Failed;
		Status.Error = Error;
		Status.EndSeconds = FPlatformTime::Seconds();
	}
	if (bCreatedFile)
	{
		IFileManager::Get().Delete(*FilePath, /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true);
	}
	bThreadReturned = true;
}

FRecorderStatus FTraceRecorder::GetStatus() const
{
	FScopeLock ScopeLock(&Lock);
	return Status;
}

bool FTraceRecorder::Abandon(const FString& Reason)
{
	FScopeLock ScopeLock(&Lock);
	if (Status.State != ERecorderState::Listening || bTakingConnection)
	{
		return false;
	}
	if (AbandonReason.IsEmpty())
	{
		AbandonReason = Reason;
	}
	bAbandoned = true;
	return true;
}

uint32 FTraceRecorder::Run()
{
	FString FilePath;
	{
		FScopeLock ScopeLock(&Lock);
		FilePath = Status.FilePath;
	}
	const auto GetAbandonReason = [this]()
	{
		FScopeLock ScopeLock(&Lock);
		return AbandonReason;
	};
	ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);

	// The first connection.
	FSocket* Connection = nullptr;
	while (Connection == nullptr)
	{
		if (bAbandoned)
		{
			Fail(GetAbandonReason());
			return 0;
		}
		if (Listener->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromSeconds(ListenPollSeconds)))
		{
			Connection = Listener->Accept(TEXT("UnrealInsightsMCP recorder connection"));
			if (Connection == nullptr)
			{
				// The connection was aborted, or accept fails while the listener stays readable: no spin.
				FPlatformProcess::SleepNoStats(ListenPollSeconds);
			}
		}
	}
	DestroyListener();
	const auto CloseConnection = [SocketSubsystem, &Connection]()
	{
		Connection->Close();
		SocketSubsystem->DestroySocket(Connection);
		Connection = nullptr;
	};

	// Decided under the lock that Abandon holds while it checks: a recorder abandoned before this closes the connection,
	// and one that takes it can no longer be abandoned. It reports Connected only once the stream has the connection,
	// so that a start that sees it can rely on it.
	bool bTaken = false;
	{
		FScopeLock ScopeLock(&Lock);
		if (!bAbandoned)
		{
			bTakingConnection = true;
			bTaken = true;
		}
	}
	if (!bTaken)
	{
		CloseConnection();
		Fail(GetAbandonReason());
		return 0;
	}

	// The file the start opened: only now is an existing one (truncate) emptied.
	IFileHandle* FileHandle = ReservedFile.Release();
	if (FileHandle == nullptr || !FileHandle->Truncate(0) || !FileHandle->Seek(0))
	{
		delete FileHandle;
		CloseConnection();
		Fail(FString::Printf(TEXT("The file %s could not be emptied when the instance connected."), *FilePath));
		return 0;
	}
	Stream = MakeUnique<UE::Trace::FDirectSocketStream>(MakeUnique<FArchiveFileWriterGeneric>(FileHandle, *FilePath, 0));
	// The accepted socket can take the listener's non-blocking mode (Windows, Mac); the stream reads a blocking one.
	Connection->SetNonBlocking(false);
	// The stream takes the native socket; the wrapper is released empty.
	const bool bBound = Stream->BindToExistingConnection(MoveTemp(*Connection));
	SocketSubsystem->DestroySocket(Connection);
	Connection = nullptr;
	if (!bBound)
	{
		Fail(TEXT("The recorder could not take over the instance's connection."));
		return 0;
	}
	{
		FScopeLock ScopeLock(&Lock);
		Status.State = ERecorderState::Connected;
		Status.ConnectedSeconds = FPlatformTime::Seconds();
	}

	// Reads to the end of the stream: the target stopped the trace, or its process or connection ended. Read returns
	// 0 or less then; the stream copies what it reads to the file. Reached through the interface: FDirectSocketStream
	// makes these overrides private.
	UE::Trace::IInDataStream& InStream = *Stream;
	TArray<uint8> Buffer;
	Buffer.SetNumUninitialized(ReadBufferSize);
	for (;;)
	{
		const int32 BytesRead = InStream.Read(Buffer.GetData(), ReadBufferSize);
		if (BytesRead <= 0)
		{
			break;
		}
		FScopeLock ScopeLock(&Lock);
		Status.BytesReceived += static_cast<uint64>(BytesRead);
	}

	{
		FScopeLock ScopeLock(&Lock);
		Status.State = ERecorderState::Closing;
		Status.EndSeconds = FPlatformTime::Seconds();
	}

	// Closes the connection and the file. The stream stops copying to the file without a word once a write fails, so
	// the file's size tells whether it holds everything read.
	InStream.Close();
	const int64 FileSize = IFileManager::Get().FileSize(*FilePath);
	{
		FScopeLock ScopeLock(&Lock);
		Status.FileSize = FileSize;
		if (FileSize >= 0 && static_cast<uint64>(FileSize) >= Status.BytesReceived)
		{
			Status.State = ERecorderState::Complete;
		}
		else
		{
			Status.State = ERecorderState::Truncated;
			Status.Error = FileSize < 0
				? FString::Printf(TEXT("The file %s is gone."), *FilePath)
				: FString::Printf(TEXT("The file holds %lld of the %llu bytes received: a write failed, for example on a full disk."), FileSize, Status.BytesReceived);
		}
	}
	bThreadReturned = true;
	return 0;
}

} // namespace UE::InsightsMCP::LiveTrace
