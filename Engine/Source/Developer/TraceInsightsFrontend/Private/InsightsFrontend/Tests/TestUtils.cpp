// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InsightsFrontend/Tests/TestUtils.h"

#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "Misc/AutomationTest.h"

#include "HAL/FileManagerGeneric.h"
#include "Misc/FileHelper.h"

////////////////////////////////////////////////////////////////////////////////////////////////////

FTestUtils::FTestUtils(FAutomationTestBase* InTest) :
	Test(InTest)
{
}

////////////////////////////////////////////////////////////////////////////////////////////////////

bool FTestUtils::FileContainsString(const FString& PathToFile, const FString& ExpectedString, double Timeout) const
{
	double StartTime = FPlatformTime::Seconds();
	while (FPlatformTime::Seconds() - StartTime < Timeout)
	{
		if (!FPaths::FileExists(PathToFile))
		{
			Test->AddInfo("Unable to find EngineTest.log at " + PathToFile);
			FPlatformProcess::Sleep(0.1f);
		}
		else
		{
			FString LogFileContents;
			IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
			TUniquePtr<IFileHandle> FileHandle(PlatformFile.OpenRead(*PathToFile, true)); // Open the file with shared read access
			if (FileHandle)
			{
				TArray<uint8> FileData;
				FileData.SetNumUninitialized(static_cast<int32>(FileHandle->Size()));
				FileHandle->Read(FileData.GetData(), FileData.Num());
				FFileHelper::BufferToString(LogFileContents, FileData.GetData(), FileData.Num());

				if (LogFileContents.Contains(ExpectedString))
				{
					return true;
				}
			}
			FPlatformProcess::Sleep(0.1f);
		}
	}

	return false;
}

////////////////////////////////////////////////////////////////////////////////////////////////////

bool FTestUtils::KillUTS(double Timeout) const
{
	const FString UnrealTraceServerName = TEXT("UnrealTraceServer");

	const FString UTSPath = GetUTSPath();
	FString UTSParameters = TEXT("kill");
	constexpr bool bLaunchDetached = true;
	constexpr bool bLaunchHidden = false;
	constexpr bool bLaunchReallyHidden = false;
	uint32 ProcessID = 0;
	const int32 PriorityModifier = 0;
	const TCHAR* OptionalWorkingDirectory = nullptr;
	void* PipeWriteChild = nullptr;
	void* PipeReadChild = nullptr;
	FProcHandle UTSHandle = FPlatformProcess::CreateProc(*UTSPath, *UTSParameters, bLaunchDetached, bLaunchHidden, bLaunchReallyHidden, &ProcessID, PriorityModifier, OptionalWorkingDirectory, PipeWriteChild, PipeReadChild);
	if (!UTSHandle.IsValid())
	{
		Test->AddError(TEXT("The UTSHandle should be valid"));
		return false;
	}

	double StartTime = FPlatformTime::Seconds();
	while (FPlatformTime::Seconds() - StartTime < Timeout)
	{
		FPlatformProcess::Sleep(0.1f);
		if (!FPlatformProcess::IsApplicationRunning(*UnrealTraceServerName))
		{
			Test->AddInfo(TEXT("The UTS successfully killed"));
			FPlatformProcess::CloseProc(UTSHandle);
			return true;
		}
	}

	Test->AddError(TEXT("UTS failed to kill"));
	FPlatformProcess::CloseProc(UTSHandle);
	return false;
}

////////////////////////////////////////////////////////////////////////////////////////////////////

FString FTestUtils::FTestUtils::GetUTSPath() const
{
#if PLATFORM_WINDOWS
	const FString EnginePathToUTS = FString(TEXT("Engine/Binaries/Win64/UnrealTraceServer.exe"));
#endif

#if PLATFORM_MAC
	const FString EnginePathToUTS = FString(TEXT("Engine/Binaries/Mac/UnrealTraceServer"));
#endif

#if PLATFORM_LINUX
	const FString EnginePathToUTS = FString(TEXT("Engine/Binaries/Linux/UnrealTraceServer"));
#endif

	FString EntireUTSPath;
	FString RootDirectory = FPaths::RootDir();
	while (FPaths::DirectoryExists(RootDirectory))
	{
		EntireUTSPath = FPaths::Combine(*RootDirectory, EnginePathToUTS);
		if (FPaths::FileExists(EntireUTSPath))
		{
			return EntireUTSPath;
		}
		RootDirectory = FPaths::GetPath(RootDirectory);
	}

	Test->AddError(TEXT("Coudln't find UTS file"));
	return {};
}

////////////////////////////////////////////////////////////////////////////////////////////////////

bool FTestUtils::IsUnrealTraceServerReady(const TCHAR* Host, int32 Port) const
{
	using namespace UE::Trace;
	TUniquePtr<FStoreClient> StoreClient = FStoreClient::Create(Host, Port);
	if (!StoreClient.IsValid())
	{
		Test->AddInfo(TEXT("Cannot connect to UTS"));
		return false;
	}
	const UE::Trace::FStoreClient::FVersion* Version = StoreClient->GetVersion();
	if (!Version)
	{
		Test->AddError(TEXT("Cannot get version of UTS"));
		return false;
	}
	uint32 MajorVersion = Version->GetMajorVersion();
	uint32 MinorVersion = Version->GetMinorVersion();
	Test->AddInfo(FString::Printf(TEXT("Connected to UTS version %u.%u"), MajorVersion, MinorVersion));
	return true;
}

////////////////////////////////////////////////////////////////////////////////////////////////////

bool FTestUtils::SetupUTS(double Timeout, bool bUseFork) const
{
	const FString UnrealTraceServerName = TEXT("UnrealTraceServer");

	if (FPlatformProcess::IsApplicationRunning(*UnrealTraceServerName))
	{
		Test->AddInfo(TEXT("UTS is already running"));
		return true;
	}

	const FString UTSPath = GetUTSPath();
	if (!FPaths::FileExists(UTSPath))
	{
		Test->AddError(FString::Printf(TEXT("UTS executable can't be found at '%s'"), *UTSPath));
		return false;
	}

	FString UTSParameters;
	if (bUseFork)
	{
		UTSParameters = TEXT("fork");
	}
	else
	{
		UTSParameters = TEXT("daemon");
	}
	UTSParameters += FString::Printf(TEXT(" --sponsor %d"), FPlatformProcess::GetCurrentProcessId());
	constexpr bool bLaunchDetached = true;
	constexpr bool bLaunchHidden = false;
	constexpr bool bLaunchReallyHidden = false;
	uint32 ProcessID = 0;
	const int32 PriorityModifier = 0;
	const TCHAR* OptionalWorkingDirectory = nullptr;
	void* PipeWriteChild = nullptr;
	void* PipeOutput = nullptr;
	verify(FPlatformProcess::CreatePipe(PipeOutput, PipeWriteChild));
	FProcHandle UTSHandle = FPlatformProcess::CreateProc(*UTSPath, *UTSParameters, bLaunchDetached, bLaunchHidden, bLaunchReallyHidden, &ProcessID, PriorityModifier, OptionalWorkingDirectory, PipeWriteChild, nullptr);
	if (!UTSHandle.IsValid())
	{
		Test->AddError(TEXT("The UTSHandle should be valid"));
		return false;
	}

	double StartTime = FPlatformTime::Seconds();
	while (FPlatformTime::Seconds() - StartTime < Timeout && FPlatformProcess::IsProcRunning(UTSHandle))
	{
		FPlatformProcess::Sleep(0.1f);
		if (!FPlatformProcess::IsApplicationRunning(*UnrealTraceServerName))
		{
			Test->AddInfo(TEXT("UTS not started yet"));
			continue;
		}
		if (!IsUnrealTraceServerReady())
		{
			Test->AddInfo(TEXT("UTS not ready yet"));
			continue;
		}
		Test->AddInfo(TEXT("UTS is ready"));
		FPlatformProcess::ClosePipe(PipeOutput, PipeWriteChild);
		FPlatformProcess::CloseProc(UTSHandle);
		return true;
	}

	Test->AddError(TEXT("UTS failed to start"));
	if (!FPlatformProcess::IsProcRunning(UTSHandle))
	{
		FString StringOutput = FPlatformProcess::ReadPipe(PipeOutput);
		int32 ExitCode = 0;
		FPlatformProcess::GetProcReturnCode(UTSHandle, &ExitCode);
		Test->AddError(FString::Printf(TEXT("UTS exitcode=%d stdout:\n%s"), ExitCode, *StringOutput));
	}

	//cleanup
	FPlatformProcess::TerminateProc(UTSHandle);
	FPlatformProcess::ClosePipe(PipeOutput, PipeWriteChild);
	FPlatformProcess::CloseProc(UTSHandle);
	return false;
}

////////////////////////////////////////////////////////////////////////////////////////////////////

void FTestUtils::ResetSession() const
{
	// TraceInsightsFrontend does not manage analysis sessions; this is a no-op.
}

////////////////////////////////////////////////////////////////////////////////////////////////////

TSharedPtr<UE::Trace::FStoreClient> FTestUtils::CreateStoreClient(const TCHAR* Host, int32 Port) const
{
	TUniquePtr<UE::Trace::FStoreClient> StoreClient = UE::Trace::FStoreClient::Create(Host, Port);
	TSharedPtr<UE::Trace::FStoreClient> SharedStoreClient = TSharedPtr<UE::Trace::FStoreClient>(StoreClient.Release());
	if (!SharedStoreClient.IsValid())
	{
		Test->AddInfo(TEXT("The StoreClient shouldn't be null"));
	}

	return SharedStoreClient;
}

////////////////////////////////////////////////////////////////////////////////////////////////////

uint32 FTestUtils::GetValidSessionCount(TSharedPtr<UE::Trace::FStoreClient> StoreClient) const
{
	uint32 SessionCount = StoreClient->GetSessionCount();
	Test->AddInfo(FString::Printf(TEXT("The SessionCount is %d"), SessionCount));
	return SessionCount;
}

////////////////////////////////////////////////////////////////////////////////////////////////////

const UE::Trace::FStoreClient::FTraceInfo* FTestUtils::FindTraceInfoByName(TSharedPtr<UE::Trace::FStoreClient> StoreClient, const FString& TraceName) const
{
	uint32 SessionCount = GetValidSessionCount(StoreClient);

	for (uint32 Index = 0; Index < SessionCount; ++Index)
	{
		const UE::Trace::FStoreClient::FSessionInfo* SessionInfo = StoreClient->GetSessionInfo(Index);
		if (!SessionInfo)
		{
			continue;
		}

		uint32 TraceId = SessionInfo->GetTraceId();
		const UE::Trace::FStoreClient::FTraceInfo* TraceInfo = StoreClient->GetTraceInfoById(TraceId);
		if (TraceInfo)
		{
			const FUtf8StringView Utf8TraceNameView = TraceInfo->GetName();
			FString ActualTraceName(Utf8TraceNameView);
			if (TraceName.Contains(ActualTraceName))
			{
				Test->AddInfo(FString::Printf(TEXT("The live trace is %s"), *ActualTraceName));
				return TraceInfo;
			}
		}
	}

	Test->AddInfo(FString::Printf(TEXT("The trace with name %s does not have live status"), *TraceName));
	return nullptr;
}

////////////////////////////////////////////////////////////////////////////////////////////////////

bool FTestUtils::IsTraceHasLiveStatus(const FString& TraceName, const TCHAR* Host, int32 Port) const
{
	TSharedPtr<UE::Trace::FStoreClient> StoreClient = CreateStoreClient(Host, Port);
	if (!StoreClient.IsValid())
	{
		return false;
	}

	const UE::Trace::FStoreClient::FTraceInfo* TraceInfo = FindTraceInfoByName(StoreClient, TraceName);
	if (TraceInfo)
	{
		Test->AddInfo(TEXT("Trace is live"));
		return true;
	}

	return false;
}

////////////////////////////////////////////////////////////////////////////////////////////////////

bool FTestUtils::StartTracing(FTraceAuxiliary::EConnectionType ConnectionType, double Timeout) const
{
	bool bStarted = false;

	double TraceVerifyStartTime = FPlatformTime::Seconds();
	while (FPlatformTime::Seconds() - TraceVerifyStartTime < Timeout)
	{
		if (FTraceAuxiliary::IsConnected())
		{
			break;
		}

		switch (ConnectionType)
		{
		case FTraceAuxiliary::EConnectionType::Network:
			Test->AddInfo(TEXT("Connection type is Network"));
			bStarted = FTraceAuxiliary::Start(FTraceAuxiliary::EConnectionType::Network, TEXT("localhost"), nullptr);
			break;
		case FTraceAuxiliary::EConnectionType::File:
			Test->AddInfo(TEXT("Connection type is File"));
			bStarted = FTraceAuxiliary::Start(FTraceAuxiliary::EConnectionType::File, nullptr, nullptr);
			break;
		default:
			Test->AddWarning(TEXT("Not expected connection type"));
		}

		FPlatformProcess::Sleep(0.4f);
	}

	return bStarted;
}

////////////////////////////////////////////////////////////////////////////////////////////////////


