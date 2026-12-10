// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LocalIpc.h"

#include "Dom/JsonObject.h"
#include "Hash/CityHash.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "IPAddress.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Sockets.h"
#include "SocketSubsystem.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

#if PLATFORM_UNIX || PLATFORM_MAC
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace McpHost
{
	namespace
	{
		constexpr double DefaultIdleShutdownSeconds = 30.0;
		// How long a read or write waits before checking for a Shutdown from another thread.
		constexpr double SocketPollSeconds = 0.25;

		// A proxy that reads the old state file holds it for a moment, and on Windows without FILE_SHARE_DELETE.
		constexpr double StateFileReplaceSeconds = 2.0;

		/** Writes a new file, readable by the user only on Linux and Mac from the moment it exists. */
		bool WritePrivateFile(const FString& Path, const FString& Text)
		{
#if PLATFORM_UNIX || PLATFORM_MAC
			// IPlatformFile cannot set modes, and a chmod after writing would leave the tokens readable until then.
			const FTCHARToUTF8 Utf8Path(*Path);
			unlink(Utf8Path.Get());
			const int File = open(Utf8Path.Get(), O_WRONLY | O_CREAT | O_EXCL, S_IRUSR | S_IWUSR);
			if (File < 0)
			{
				return false;
			}
			const FTCHARToUTF8 Utf8(*Text);
			const bool bWritten = write(File, Utf8.Get(), Utf8.Length()) == Utf8.Length();
			return close(File) == 0 && bWritten;
#else
			return FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
#endif
		}

		/**
		 * Renames Source over Destination in one step. IFileManager::Move deletes Destination first, which
		 * leaves a moment without a state file, and fails on Windows while a proxy reads it.
		 */
		bool ReplaceFile(const FString& Destination, const FString& Source)
		{
#if PLATFORM_WINDOWS
			const double DeadlineSeconds = FPlatformTime::Seconds() + StateFileReplaceSeconds;
			while (!::MoveFileExW(*Source, *Destination, MOVEFILE_REPLACE_EXISTING))
			{
				if (FPlatformTime::Seconds() >= DeadlineSeconds)
				{
					return false;
				}
				FPlatformProcess::Sleep(0.01f);
			}
			return true;
#else
			return rename(TCHAR_TO_UTF8(*Source), TCHAR_TO_UTF8(*Destination)) == 0;
#endif
		}

		FString ToJsonLine(const TSharedRef<FJsonObject>& Object)
		{
			FString Line;
			TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
				TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Line);
			FJsonSerializer::Serialize(Object, Writer, /*bCloseWriter=*/true);
			return Line;
		}

		TSharedPtr<FJsonObject> FromJsonLine(const FString& Line)
		{
			TSharedPtr<FJsonObject> Object;
			TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Line);
			if (!FJsonSerializer::Deserialize(Reader, Object))
			{
				return nullptr;
			}
			return Object;
		}

		ISocketSubsystem* GetSocketSubsystem()
		{
			return ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
		}

		FSocket* CreateLoopbackSocket(const TCHAR* Description, TSharedPtr<FInternetAddr>& OutAddress, int32 Port)
		{
			ISocketSubsystem* SocketSubsystem = GetSocketSubsystem();
			if (SocketSubsystem == nullptr)
			{
				return nullptr;
			}
			OutAddress = SocketSubsystem->CreateInternetAddr(FNetworkProtocolTypes::IPv4);
			OutAddress->SetLoopbackAddress();
			OutAddress->SetPort(Port);
			return SocketSubsystem->CreateSocket(NAME_Stream, Description, FNetworkProtocolTypes::IPv4);
		}

		void DestroySocket(FSocket* Socket)
		{
			Socket->Close();
			GetSocketSubsystem()->DestroySocket(Socket);
		}
	}

	FString GetStateDirectory()
	{
		const FString Override = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREAL_INSIGHTS_MCP_STATE_DIR")).TrimStartAndEnd();
		if (!Override.IsEmpty())
		{
			// A relative path resolves against the executable's directory: static initialization makes that
			// the working directory, as in every UE program.
			return FPaths::ConvertRelativePathToFull(Override);
		}
		return FPaths::Combine(FPlatformProcess::UserSettingsDir(), TEXT("UnrealInsightsMCP"));
	}

	bool EnsurePrivateDirectory(const FString& Directory)
	{
#if PLATFORM_UNIX || PLATFORM_MAC
		// The directory holds the daemon's tokens: one that another user owns, or that others can open, won't do.
		// One that exists is only checked, never changed: run as root, changing it would make a shared directory
		// such as /tmp private for every user.
		FString Path = Directory;
		FPaths::NormalizeDirectoryName(Path);
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), /*Tree*/ true);
		const FTCHARToUTF8 Utf8Path(*Path);
		if (mkdir(Utf8Path.Get(), S_IRWXU) == 0)
		{
			// Created here: exactly 0700 whatever the umask, through a descriptor of the new directory, never of a
			// link put in its place. A umask that denies the user's own read access makes this open fail; the check
			// below then refuses the directory, as it refuses any directory the user cannot fully use.
			const int Descriptor = open(Utf8Path.Get(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
			if (Descriptor >= 0)
			{
				fchmod(Descriptor, S_IRWXU);
				close(Descriptor);
			}
		}
		// A directory of the user with mode 0700: full access for the user, none for others.
		struct stat Status;
		return stat(Utf8Path.Get(), &Status) == 0
			&& S_ISDIR(Status.st_mode)
			&& Status.st_uid == geteuid()
			&& (Status.st_mode & (S_IRWXU | S_IRWXG | S_IRWXO)) == S_IRWXU;
#else
		IFileManager::Get().MakeDirectory(*Directory, /*Tree*/ true);
		return IFileManager::Get().DirectoryExists(*Directory);
#endif
	}

	FString ComputeBuildId()
	{
		FString ExecutablePath = FPlatformProcess::ExecutablePath();
#if PLATFORM_WINDOWS
		// Paths are case-insensitive there.
		ExecutablePath.ToLowerInline();
#endif
		const FFileStatData Stat = IFileManager::Get().GetStatData(FPlatformProcess::ExecutablePath());
		const FString Identity = FString::Printf(TEXT("%s|%lld|%lld"), *ExecutablePath, Stat.FileSize, Stat.ModificationTime.GetTicks());
		const FTCHARToUTF8 Utf8(*Identity);
		return FString::Printf(TEXT("%016llx"), CityHash64(Utf8.Get(), Utf8.Length()));
	}

	FString GetStateFilePath(const FString& StateDirectory, const FString& BuildId)
	{
		return FPaths::Combine(StateDirectory, FString::Printf(TEXT("daemon-%s.json"), *BuildId));
	}

	static uint64 HashStateDirectory(const FString& StateDirectory)
	{
		FString Directory = FPaths::ConvertRelativePathToFull(StateDirectory);
		FPaths::NormalizeDirectoryName(Directory);
#if PLATFORM_WINDOWS
		Directory.ToLowerInline();
#endif
		const FTCHARToUTF8 Utf8(*Directory);
		return CityHash64(Utf8.Get(), Utf8.Length());
	}

	FString GetSingleInstanceName(const FString& StateDirectory, const FString& BuildId)
	{
		// The state directory is part of it, so a test's UNREAL_INSIGHTS_MCP_STATE_DIR gets its own daemon.
		return FString::Printf(TEXT("UnrealInsightsMCP-%016llx-%s"), HashStateDirectory(StateDirectory), *BuildId);
	}

	FString GetLogRotationLockName(const FString& StateDirectory)
	{
		return FString::Printf(TEXT("UnrealInsightsMCP-%016llx-log"), HashStateDirectory(StateDirectory));
	}

	FString GetDaemonLogPath(const FString& StateDirectory)
	{
		return FPaths::Combine(StateDirectory, TEXT("daemon.log"));
	}

	FString CreateToken()
	{
		return FGuid::NewGuid().ToString(EGuidFormats::Digits) + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	}

	bool TokensMatch(const FString& Token, const FString& Expected)
	{
		// FString's == ignores case and stops at the first difference.
		if (Token.Len() != Expected.Len())
		{
			return false;
		}
		uint32 Difference = 0;
		for (int32 Index = 0; Index < Expected.Len(); ++Index)
		{
			Difference |= static_cast<uint32>(Token[Index]) ^ static_cast<uint32>(Expected[Index]);
		}
		return Difference == 0;
	}

	double GetIdleShutdownSeconds()
	{
		const FString Value = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREAL_INSIGHTS_MCP_IDLE_SHUTDOWN_S")).TrimStartAndEnd();
		if (Value.IsEmpty() || !Value.IsNumeric())
		{
			return DefaultIdleShutdownSeconds;
		}
		return FMath::Max(0.0, FCString::Atod(*Value));
	}

	FString MakeHelloLine(const FHello& Hello)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetStringField(TEXT("uimcp"), TEXT("hello"));
		Object->SetNumberField(TEXT("protocol"), Hello.ProtocolVersion);
		Object->SetStringField(TEXT("token"), Hello.Token);
		Object->SetStringField(TEXT("build"), Hello.BuildId);
		Object->SetNumberField(TEXT("pid"), Hello.ProcessId);
		Object->SetStringField(TEXT("workspace"), Hello.WorkspaceKey);
		Object->SetStringField(TEXT("conversation"), Hello.ConversationKey);
		Object->SetBoolField(TEXT("eager_tools"), Hello.bEagerTools);
		return ToJsonLine(Object);
	}

	bool ParseHelloLine(const FString& Line, FHello& OutHello)
	{
		const TSharedPtr<FJsonObject> Object = FromJsonLine(Line);
		FString Kind;
		if (!Object.IsValid() || !Object->TryGetStringField(TEXT("uimcp"), Kind) || Kind != TEXT("hello"))
		{
			return false;
		}
		Object->TryGetNumberField(TEXT("protocol"), OutHello.ProtocolVersion);
		Object->TryGetStringField(TEXT("token"), OutHello.Token);
		Object->TryGetStringField(TEXT("build"), OutHello.BuildId);
		Object->TryGetNumberField(TEXT("pid"), OutHello.ProcessId);
		Object->TryGetStringField(TEXT("workspace"), OutHello.WorkspaceKey);
		Object->TryGetStringField(TEXT("conversation"), OutHello.ConversationKey);
		Object->TryGetBoolField(TEXT("eager_tools"), OutHello.bEagerTools);
		return true;
	}

	FString MakeHelloReplyLine(const FString& BuildId, uint32 ProcessId, const FString& DaemonToken, const FString& Error)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		if (Error.IsEmpty())
		{
			Object->SetStringField(TEXT("uimcp"), TEXT("welcome"));
			Object->SetNumberField(TEXT("protocol"), HelloProtocolVersion);
			Object->SetStringField(TEXT("build"), BuildId);
			Object->SetNumberField(TEXT("pid"), ProcessId);
			Object->SetStringField(TEXT("daemon_token"), DaemonToken);
		}
		else
		{
			Object->SetStringField(TEXT("uimcp"), TEXT("rejected"));
			Object->SetStringField(TEXT("reason"), Error);
		}
		return ToJsonLine(Object);
	}

	bool ParseHelloReplyLine(const FString& Line, const FString& ExpectedDaemonToken, FString& OutError)
	{
		const TSharedPtr<FJsonObject> Object = FromJsonLine(Line);
		FString Kind;
		if (!Object.IsValid() || !Object->TryGetStringField(TEXT("uimcp"), Kind))
		{
			OutError = TEXT("the daemon sent no valid hello reply");
			return false;
		}
		if (Kind == TEXT("welcome"))
		{
			FString DaemonToken;
			if (!Object->TryGetStringField(TEXT("daemon_token"), DaemonToken) || !TokensMatch(DaemonToken, ExpectedDaemonToken))
			{
				OutError = TEXT("the welcome lacks the daemon token of the state file; the port may belong to another process");
				return false;
			}
			OutError.Reset();
			return true;
		}
		if (!Object->TryGetStringField(TEXT("reason"), OutError))
		{
			OutError = TEXT("rejected");
		}
		return false;
	}

	bool WriteStateFile(const FString& Path, const FDaemonState& State)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("pid"), State.ProcessId);
		Object->SetNumberField(TEXT("port"), State.Port);
		Object->SetStringField(TEXT("token"), State.Token);
		Object->SetStringField(TEXT("daemon_token"), State.DaemonToken);
		Object->SetStringField(TEXT("build"), State.BuildId);

		// Write then rename, so a proxy never reads a partial file.
		const FString TempPath = FString::Printf(TEXT("%s.%u.tmp"), *Path, FPlatformProcess::GetCurrentProcessId());
		if (!WritePrivateFile(TempPath, ToJsonLine(Object)))
		{
			return false;
		}
		if (!ReplaceFile(Path, TempPath))
		{
			IFileManager::Get().Delete(*TempPath, /*RequireExists*/ false, /*EvenReadOnly*/ false, /*Quiet*/ true);
			return false;
		}
		return true;
	}

	bool ReadStateFile(const FString& Path, FDaemonState& OutState)
	{
#if PLATFORM_UNIX || PLATFORM_MAC
		// Anyone who can write the state file could point the proxy at their own process.
		struct stat Status;
		if (stat(TCHAR_TO_UTF8(*Path), &Status) != 0 || Status.st_uid != geteuid() || (Status.st_mode & (S_IRWXG | S_IRWXO)) != 0)
		{
			return false;
		}
#endif
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			return false;
		}
		const TSharedPtr<FJsonObject> Object = FromJsonLine(Text);
		return Object.IsValid()
			&& Object->TryGetNumberField(TEXT("pid"), OutState.ProcessId)
			&& Object->TryGetNumberField(TEXT("port"), OutState.Port)
			&& Object->TryGetStringField(TEXT("token"), OutState.Token)
			&& Object->TryGetStringField(TEXT("daemon_token"), OutState.DaemonToken)
			&& Object->TryGetStringField(TEXT("build"), OutState.BuildId);
	}

	void IgnoreBrokenPipeSignal()
	{
#if PLATFORM_UNIX || PLATFORM_MAC
		// UE's Unix sockets don't pass MSG_NOSIGNAL, and the default action of SIGPIPE ends the process.
		signal(SIGPIPE, SIG_IGN);
#endif
	}

	FLineSocket::FLineSocket(FSocket* InSocket)
		: Socket(InSocket)
	{
		// Reads and writes wait in slices instead of blocking: on Windows, shutting a socket down does not
		// wake a send or recv blocked on another thread, so Shutdown could not end them.
		Socket->SetNonBlocking(true);
	}

	FLineSocket::~FLineSocket()
	{
		DestroySocket(Socket);
	}

	TUniquePtr<FLineSocket> FLineSocket::Connect(int32 Port)
	{
		TSharedPtr<FInternetAddr> Address;
		FSocket* NewSocket = CreateLoopbackSocket(TEXT("UnrealInsightsMCP daemon connection"), Address, Port);
		if (NewSocket == nullptr)
		{
			return nullptr;
		}
		if (!NewSocket->Connect(*Address))
		{
			DestroySocket(NewSocket);
			return nullptr;
		}
		NewSocket->SetNoDelay(true);
		return MakeUnique<FLineSocket>(NewSocket);
	}

	bool FLineSocket::ReadLine(std::string& OutLine, double TimeoutSeconds, int64 MaxLineBytes)
	{
		const double Deadline = FPlatformTime::Seconds() + TimeoutSeconds;
		bLineTooLong = false;
		while (true)
		{
			// Resume the newline search where the last one stopped: responses can be megabytes long.
			const size_t NewLine = ReadBuffer.find('\n', SearchedLength);
			if (NewLine != std::string::npos)
			{
				if (MaxLineBytes > 0 && static_cast<int64>(NewLine) > MaxLineBytes)
				{
					bLineTooLong = true;
					return false;
				}
				size_t LineLength = NewLine;
				if (LineLength > 0 && ReadBuffer[LineLength - 1] == '\r')
				{
					--LineLength;
				}
				OutLine.assign(ReadBuffer, 0, LineLength);
				ReadBuffer.erase(0, NewLine + 1);
				SearchedLength = 0;
				return true;
			}
			SearchedLength = ReadBuffer.size();
			if (MaxLineBytes > 0 && static_cast<int64>(ReadBuffer.size()) > MaxLineBytes)
			{
				bLineTooLong = true;
				return false;
			}
			// Also checked while data keeps arriving, so a peer that never sends a newline still times out.
			if (TimeoutSeconds > 0.0 && FPlatformTime::Seconds() >= Deadline)
			{
				return false;
			}

			uint8 Chunk[32 * 1024];
			int32 BytesRead = 0;
			while (BytesRead == 0)
			{
				if (bShutdown)
				{
					return false;
				}
				// False at EOF or on an error; true with no bytes when nothing has arrived yet.
				if (!Socket->Recv(Chunk, sizeof(Chunk), BytesRead))
				{
					return false;
				}
				if (BytesRead == 0)
				{
					double WaitSeconds = SocketPollSeconds;
					if (TimeoutSeconds > 0.0)
					{
						const double RemainingSeconds = Deadline - FPlatformTime::Seconds();
						if (RemainingSeconds <= 0.0)
						{
							return false;
						}
						WaitSeconds = FMath::Min(WaitSeconds, RemainingSeconds);
					}
					Socket->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromSeconds(WaitSeconds));
				}
			}
			ReadBuffer.append(reinterpret_cast<const char*>(Chunk), BytesRead);
		}
	}

	bool FLineSocket::WriteLine(const ANSICHAR* Utf8, int32 Length)
	{
		FScopeLock Lock(&WriteLock);
		const uint8 NewLine = '\n';
		return SendAll(reinterpret_cast<const uint8*>(Utf8), Length) && SendAll(&NewLine, 1);
	}

	bool FLineSocket::WriteLine(const FString& Line)
	{
		const FTCHARToUTF8 Utf8(*Line);
		return WriteLine(Utf8.Get(), Utf8.Length());
	}

	bool FLineSocket::SendAll(const uint8* Data, int32 Length)
	{
		while (Length > 0)
		{
			if (bShutdown)
			{
				return false;
			}
			int32 BytesSent = 0;
			if (!Socket->Send(Data, Length, BytesSent))
			{
				if (GetSocketSubsystem()->GetLastErrorCode() != SE_EWOULDBLOCK)
				{
					return false;
				}
				BytesSent = 0;
			}
			if (BytesSent > 0)
			{
				Data += BytesSent;
				Length -= BytesSent;
			}
			else
			{
				// The peer is not reading, and the send buffer is full.
				Socket->Wait(ESocketWaitConditions::WaitForWrite, FTimespan::FromSeconds(SocketPollSeconds));
			}
		}
		return true;
	}

	void FLineSocket::ShutdownWrite()
	{
		Socket->Shutdown(ESocketShutdownMode::Write);
	}

	void FLineSocket::Shutdown()
	{
		bShutdown = true;
		Socket->Shutdown(ESocketShutdownMode::ReadWrite);
	}

	FLineSocketListener::FLineSocketListener(FSocket* InSocket, int32 InPort)
		: Socket(InSocket)
		, Port(InPort)
	{
	}

	FLineSocketListener::~FLineSocketListener()
	{
		DestroySocket(Socket);
	}

	TUniquePtr<FLineSocketListener> FLineSocketListener::Create()
	{
		TSharedPtr<FInternetAddr> Address;
		FSocket* NewSocket = CreateLoopbackSocket(TEXT("UnrealInsightsMCP daemon listener"), Address, /*Port*/ 0);
		if (NewSocket == nullptr)
		{
			return nullptr;
		}
		// Non-blocking: a connection aborted between the wait and the accept would otherwise block accept
		// (on BSD and Mac) until the next one, and the accept thread could not stop.
		if (!NewSocket->SetNonBlocking(true) || !NewSocket->Bind(*Address) || !NewSocket->Listen(/*MaxBacklog*/ 16))
		{
			DestroySocket(NewSocket);
			return nullptr;
		}
		return TUniquePtr<FLineSocketListener>(new FLineSocketListener(NewSocket, NewSocket->GetPortNo()));
	}

	TUniquePtr<FLineSocket> FLineSocketListener::Accept(double TimeoutSeconds)
	{
		if (!Socket->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromSeconds(TimeoutSeconds)))
		{
			return nullptr;
		}
		FSocket* ClientSocket = Socket->Accept(TEXT("UnrealInsightsMCP proxy connection"));
		if (ClientSocket == nullptr)
		{
			// The connection was aborted, or accept fails while the listener stays readable (out of file
			// descriptors): without a pause the accept thread would spin.
			FPlatformProcess::Sleep(0.05f);
			return nullptr;
		}
		ClientSocket->SetNoDelay(true);
		return MakeUnique<FLineSocket>(ClientSocket);
	}
}
