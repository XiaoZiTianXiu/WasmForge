// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UE59DaemonSecurity.h"

#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "Sockets.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <bcrypt.h>
#include <sddl.h>
#include "Windows/HideWindowsPlatformTypes.h"
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace UE::UnrealConsole::Security
{
	FString GenerateSessionToken()
	{
		uint8 Bytes[32] = {};
#if PLATFORM_WINDOWS
		if (BCryptGenRandom(nullptr, Bytes, sizeof(Bytes), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
		{
			return FString();
		}
#else
		const int Fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
		if (Fd < 0)
		{
			return FString();
		}
		size_t Got = 0;
		while (Got < sizeof(Bytes))
		{
			const ssize_t Read = read(Fd, Bytes + Got, sizeof(Bytes) - Got);
			if (Read <= 0)
			{
				close(Fd);
				return FString();
			}
			Got += (size_t)Read;
		}
		close(Fd);
#endif
		return BytesToHex(Bytes, sizeof(Bytes)).ToLower();
	}

	bool WriteOwnerOnlyFile(const FString& Path, const FString& Text)
	{
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), /*Tree*/ true);
		IFileManager::Get().Delete(*Path, /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true);
		const FTCHARToUTF8 Utf8(*Text);
#if PLATFORM_WINDOWS
		// Protected DACL: full access for the owner only, nothing inherited from the directory
		PSECURITY_DESCRIPTOR Descriptor = nullptr;
		if (!::ConvertStringSecurityDescriptorToSecurityDescriptorW(TEXT("D:P(A;;FA;;;OW)"), SDDL_REVISION_1, &Descriptor, nullptr))
		{
			return false;
		}
		SECURITY_ATTRIBUTES Attributes = { sizeof(SECURITY_ATTRIBUTES), Descriptor, 0 };
		HANDLE File = ::CreateFileW(*Path, GENERIC_WRITE, 0, &Attributes, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
		::LocalFree(Descriptor);
		if (File == INVALID_HANDLE_VALUE)
		{
			return false;
		}
		DWORD Written = 0;
		const bool bOk = ::WriteFile(File, Utf8.Get(), (DWORD)Utf8.Length(), &Written, nullptr) && Written == (DWORD)Utf8.Length();
		::CloseHandle(File);
		return bOk;
#else
		const int Fd = open(TCHAR_TO_UTF8(*Path), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
		if (Fd < 0)
		{
			return false;
		}
		const ssize_t Written = write(Fd, Utf8.Get(), Utf8.Length());
		close(Fd);
		return Written == Utf8.Length();
#endif
	}

	bool TokenEquals(const FString& A, const FString& B)
	{
		const int32 Len = FMath::Max(A.Len(), B.Len());
		uint32 Difference = (uint32)(A.Len() ^ B.Len());
		for (int32 Index = 0; Index < Len; ++Index)
		{
			const TCHAR CharA = Index < A.Len() ? A[Index] : 0;
			const TCHAR CharB = Index < B.Len() ? B[Index] : 0;
			Difference |= (uint32)(CharA ^ CharB);
		}
		return Difference == 0 && !A.IsEmpty();
	}

	bool CheckRequestToken(const FString& Line, const FString& Token, FString& OutRequest)
	{
		FString Presented;
		FString Rest;
		if (!Line.Split(TEXT(" "), &Presented, &Rest))
		{
			Presented = Line;
			Rest.Reset();
		}
		if (!TokenEquals(Presented, Token))
		{
			return false;
		}
		OutRequest = Rest.TrimStartAndEnd();
		return true;
	}

	bool ReadLineWithDeadline(FSocket* Sock, FString& OutLine, double DeadlineSeconds, int32 MaxBytes)
	{
		OutLine.Reset();
		TArray<uint8> LineBytes;
		const double EndTime = FPlatformTime::Seconds() + DeadlineSeconds;
		uint8 Chunk[1024];
		while (true)
		{
			const double Remaining = EndTime - FPlatformTime::Seconds();
			if (Remaining <= 0.0 || !Sock->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromSeconds(Remaining)))
			{
				return false;
			}
			// One byte at a time, so bytes after the newline are never consumed
			int32 Read = 0;
			if (!Sock->Recv(Chunk, 1, Read) || Read != 1)
			{
				return false;
			}
			const uint8 Byte = Chunk[0];
			if (Byte == '\n')
			{
				if (LineBytes.Num() > 0)
				{
					const FUTF8ToTCHAR Decoded(reinterpret_cast<const ANSICHAR*>(LineBytes.GetData()), LineBytes.Num());
					OutLine.AppendChars(Decoded.Get(), Decoded.Length());
				}
				return true;
			}
			if (Byte == '\r')
			{
				continue;
			}
			if (LineBytes.Num() >= MaxBytes)
			{
				return false;
			}
			LineBytes.Add(Byte);
		}
	}

	bool IsAllowedPluginName(const FString& PluginName, FString* OutReason)
	{
		auto Fail = [OutReason](const TCHAR* Reason)
		{
			if (OutReason)
			{
				*OutReason = Reason;
			}
			return false;
		};
		if (PluginName.IsEmpty() || PluginName.Len() > 128)
		{
			return Fail(TEXT("plugin name must be 1-128 characters"));
		}
		for (const TCHAR Char : PluginName)
		{
			if (!FChar::IsAlnum(Char) && Char != TEXT('_') && Char != TEXT('-'))
			{
				return Fail(TEXT("plugin name may contain only letters, digits, '_' and '-'"));
			}
		}
		static const TCHAR* Reserved[] = { TEXT("Engine"), TEXT("Game"), TEXT("Script"), TEXT("Temp"), TEXT("Memory"), TEXT("Config"), TEXT("Extra") };
		for (const TCHAR* Root : Reserved)
		{
			if (PluginName.Equals(Root, ESearchCase::IgnoreCase))
			{
				return Fail(TEXT("plugin name is a reserved mount root"));
			}
		}
		return true;
	}

	bool ResolveOutputPathUnderSaved(const FString& RequestedPath, FString& OutAbsolutePath, FString* OutReason)
	{
		FString SavedDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
		FPaths::NormalizeDirectoryName(SavedDir);
		FString Candidate = FPaths::IsRelative(RequestedPath) ? FPaths::Combine(SavedDir, RequestedPath) : RequestedPath;
		Candidate = FPaths::ConvertRelativePathToFull(Candidate);
		FPaths::NormalizeFilename(Candidate);
		if (!FPaths::CollapseRelativeDirectories(Candidate) || !Candidate.StartsWith(SavedDir + TEXT("/"), ESearchCase::IgnoreCase))
		{
			if (OutReason)
			{
				*OutReason = FString::Printf(TEXT("output paths must be under the project's Saved directory (%s)"), *SavedDir);
			}
			return false;
		}
		OutAbsolutePath = Candidate;
		return true;
	}
}
