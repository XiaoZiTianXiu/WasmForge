// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureManagerDeviceBlueprintLibrary.h"
#include "CaptureManagerDeviceSession.h"

#include "Async/TaskGraphInterfaces.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Tasks/Task.h"
#include "UObject/StrongObjectPtr.h"

#include <atomic>

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::CaptureManager::DeviceOperationsTest
{

static FCaptureManagerBatchDownloadRequest MakeValidRequest()
{
	FCaptureManagerBatchDownloadRequest Request;
	Request.Endpoint.IpAddress = TEXT("192.168.1.40");
	Request.TakeNames = { TEXT("Take_001") };
	Request.DownloadRootDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("CaptureManagerDeviceOperationsTest"));
	return Request;
}

/** A request rejected before any work settles before the call returns, as an Error with the InvalidArgument label. */
static bool TestRejected(FAutomationTestBase& InTest, const TCHAR* InWhat, UAsyncFunctionResult* InResult)
{
	const bool bComplete = InTest.TestTrue(FString::Printf(TEXT("%s: settled before returning"), InWhat), InResult->bIsComplete);
	const bool bLabeled = InTest.TestTrue(FString::Printf(TEXT("%s: [InvalidArgument] error, got '%s'"), InWhat, *InResult->Error),
		InResult->Error.StartsWith(TEXT("[InvalidArgument] ")));
	InTest.TestFalse(FString::Printf(TEXT("%s: not rooted"), InWhat), InResult->IsRooted());
	return bComplete && bLabeled;
}

/** A local port nothing listens on, so a connect only ends when it is canceled or times out. */
static FCaptureManagerDeviceEndpoint MakeUnreachableEndpoint()
{
	FCaptureManagerDeviceEndpoint Endpoint;
	Endpoint.IpAddress = TEXT("127.0.0.1");
	Endpoint.Port = 1;
	return Endpoint;
}

/** Runs game-thread tasks, where the result settles, until it completes or InTimeoutSeconds pass. */
static bool PumpGameThreadUntilComplete(const UAsyncFunctionResult& InResult, double InTimeoutSeconds)
{
	const double Deadline = FPlatformTime::Seconds() + InTimeoutSeconds;
	while (!InResult.bIsComplete && FPlatformTime::Seconds() < Deadline)
	{
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		FPlatformProcess::Sleep(0.01f);
	}
	return InResult.bIsComplete;
}

}

using namespace UE::CaptureManager::DeviceOperationsTest;

static constexpr EAutomationTestFlags DeviceOperationsTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerDeviceListTakesRejectsInvalidEndpointTest,
	"CaptureManager.Scripting.Device.Operations.ListDeviceTakesRejectsInvalidEndpoint", DeviceOperationsTestFlags)
bool FCaptureManagerDeviceListTakesRejectsInvalidEndpointTest::RunTest(const FString& Parameters)
{
	FCaptureManagerDeviceEndpoint Empty;
	Empty.IpAddress.Reset();
	TestRejected(*this, TEXT("Empty address"), UCaptureManagerDeviceBlueprintLibrary::ListDeviceTakes(Empty));

	FCaptureManagerDeviceEndpoint NotIpv4;
	NotIpv4.IpAddress = TEXT("my-phone.local");
	TestRejected(*this, TEXT("Host name"), UCaptureManagerDeviceBlueprintLibrary::ListDeviceTakes(NotIpv4));

	FCaptureManagerDeviceEndpoint BadPort;
	BadPort.IpAddress = TEXT("192.168.1.40");
	BadPort.Port = 0;
	TestRejected(*this, TEXT("Port 0"), UCaptureManagerDeviceBlueprintLibrary::ListDeviceTakes(BadPort));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerDeviceDownloadRejectsInvalidRequestTest,
	"CaptureManager.Scripting.Device.Operations.DownloadDeviceTakesRejectsInvalidRequest", DeviceOperationsTestFlags)
bool FCaptureManagerDeviceDownloadRejectsInvalidRequestTest::RunTest(const FString& Parameters)
{
	{
		FCaptureManagerBatchDownloadRequest Request = MakeValidRequest();
		Request.Endpoint.IpAddress = TEXT("300.1.1.1");
		TestRejected(*this, TEXT("Invalid endpoint"), UCaptureManagerDeviceBlueprintLibrary::DownloadDeviceTakes(Request));
	}
	{
		FCaptureManagerBatchDownloadRequest Request = MakeValidRequest();
		Request.TakeNames.Reset();
		TestRejected(*this, TEXT("No takes"), UCaptureManagerDeviceBlueprintLibrary::DownloadDeviceTakes(Request));
	}
	{
		FCaptureManagerBatchDownloadRequest Request = MakeValidRequest();
		Request.DownloadRootDirectory.Reset();
		TestRejected(*this, TEXT("No root"), UCaptureManagerDeviceBlueprintLibrary::DownloadDeviceTakes(Request));
	}
	{
		FCaptureManagerBatchDownloadRequest Request = MakeValidRequest();
		Request.DownloadRootDirectory = TEXT("Footage/Takes");
		TestRejected(*this, TEXT("Relative root"), UCaptureManagerDeviceBlueprintLibrary::DownloadDeviceTakes(Request));
	}
	{
		FCaptureManagerBatchDownloadRequest Request = MakeValidRequest();
		Request.ConnectionTimeoutSeconds = 0;
		TestRejected(*this, TEXT("Zero timeout"), UCaptureManagerDeviceBlueprintLibrary::DownloadDeviceTakes(Request));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerDeviceResultCancelAndProgressTest,
	"CaptureManager.Scripting.Device.Operations.ResultCancelAndProgress", DeviceOperationsTestFlags)
bool FCaptureManagerDeviceResultCancelAndProgressTest::RunTest(const FString& Parameters)
{
	UCaptureManagerDeviceDownloadAsyncResult* Result = NewObject<UCaptureManagerDeviceDownloadAsyncResult>();

	TestEqual(TEXT("Progress unknown at first"), Result->GetProgress(), -1.0f);
	Result->GetProgressState()->Raise(0.4f);
	Result->GetProgressState()->Raise(0.2f);
	TestEqual(TEXT("Raise ignores lower values"), Result->GetProgress(), 0.4f);
	Result->GetProgressState()->Set(2.0f);
	TestEqual(TEXT("Clamped to 1"), Result->GetProgress(), 1.0f);

	TestFalse(TEXT("Not canceled at first"), Result->ShouldCancel());
	Result->Cancel();
	TestTrue(TEXT("Cancel() is observed"), Result->ShouldCancel());

	Result->Start();
	TestTrue(TEXT("Rooted by Start"), Result->IsRooted());
	Result->Finish();
	Result->Finish();
	TestFalse(TEXT("Unrooted by Finish, idempotent"), Result->IsRooted());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerDeviceResultEndWorkTest,
	"CaptureManager.Scripting.Device.Operations.ResultEndWork", DeviceOperationsTestFlags)
bool FCaptureManagerDeviceResultEndWorkTest::RunTest(const FString& Parameters)
{
	UCaptureManagerDeviceDownloadAsyncResult* Result = NewObject<UCaptureManagerDeviceDownloadAsyncResult>();

	Result->Start();
	TestTrue(TEXT("Tracked for exit once started"), Result->IsTrackedForExit());

	// The worker ends the tracking itself; the game-thread continuation that settles the result comes later.
	std::atomic<bool> bEndedOnWorker = false;
	UE::Tasks::FTask Worker = UE::Tasks::Launch(UE_SOURCE_LOCATION, [Result, &bEndedOnWorker]()
	{
		bEndedOnWorker = !IsInGameThread();
		Result->EndWork();
	});

	// Not Wait(), which may run the task here, on the game thread.
	while (!Worker.IsCompleted())
	{
		FPlatformProcess::Sleep(0.001f);
	}

	TestTrue(TEXT("EndWork ran on a worker"), bEndedOnWorker.load());
	TestFalse(TEXT("No longer tracked for exit after EndWork"), Result->IsTrackedForExit());
	TestTrue(TEXT("Still rooted after EndWork, until Finish"), Result->IsRooted());

	Result->Finish();
	TestFalse(TEXT("Unrooted by Finish after EndWork"), Result->IsRooted());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerDeviceSessionConnectCancelTest,
	"CaptureManager.Scripting.Device.Session.ConnectStopsWhenCanceled", DeviceOperationsTestFlags)
bool FCaptureManagerDeviceSessionConnectCancelTest::RunTest(const FString& Parameters)
{
	const FCaptureManagerDeviceEndpoint Endpoint = MakeUnreachableEndpoint();
	UCaptureManagerDeviceSession* Session = NewObject<UCaptureManagerDeviceSession>();

	{
		ECaptureManagerDeviceError Error = ECaptureManagerDeviceError::NoError;
		FText Message;
		const double Start = FPlatformTime::Seconds();
		const bool bConnected = Session->Connect(Endpoint.IpAddress, Endpoint.Port, 30, Error, Message,
			[Start]() { return FPlatformTime::Seconds() - Start > 0.2; });
		const double Elapsed = FPlatformTime::Seconds() - Start;

		TestFalse(TEXT("Not connected"), bConnected);
		TestEqual(TEXT("Stopped as canceled"), Error, ECaptureManagerDeviceError::Canceled);
		TestTrue(FString::Printf(TEXT("Stopped soon after the cancel, not at the 30 s timeout (took %.1f s)"), Elapsed), Elapsed < 5.0);
	}

	{
		ECaptureManagerDeviceError Error = ECaptureManagerDeviceError::NoError;
		FText Message;
		const bool bConnected = Session->Connect(Endpoint.IpAddress, Endpoint.Port, 1, Error, Message);

		TestFalse(TEXT("Without a cancel callback: not connected"), bConnected);
		TestEqual(TEXT("Without a cancel callback: times out as before"), Error, ECaptureManagerDeviceError::ConnectionTimeout);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerDeviceDownloadCancelWhileConnectingTest,
	"CaptureManager.Scripting.Device.Operations.DownloadCanceledWhileConnecting", DeviceOperationsTestFlags)
bool FCaptureManagerDeviceDownloadCancelWhileConnectingTest::RunTest(const FString& Parameters)
{
	FCaptureManagerBatchDownloadRequest Request = MakeValidRequest();
	Request.Endpoint = MakeUnreachableEndpoint();
	Request.ConnectionTimeoutSeconds = 30;
	Request.DownloadRootDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()
		/ FString::Printf(TEXT("CaptureManagerDownloadCancelTest_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));

	// Owned by this test only. The worker creates it just before it connects.
	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*Request.DownloadRootDirectory, false, true);
	};

	const TStrongObjectPtr<UCaptureManagerDeviceDownloadAsyncResult> Result(UCaptureManagerDeviceBlueprintLibrary::DownloadDeviceTakes(Request));

	const double ConnectDeadline = FPlatformTime::Seconds() + 10.0;
	while (!IFileManager::Get().DirectoryExists(*Request.DownloadRootDirectory) && FPlatformTime::Seconds() < ConnectDeadline)
	{
		FPlatformProcess::Sleep(0.01f);
	}
	TestTrue(TEXT("The worker reached the connect"), IFileManager::Get().DirectoryExists(*Request.DownloadRootDirectory));
	FPlatformProcess::Sleep(0.3f);

	// Cancel() alone must stop the connect in progress: nothing ticks to forward the request.
	const double CancelTime = FPlatformTime::Seconds();
	Result->Cancel();

	const bool bComplete = PumpGameThreadUntilComplete(*Result, 10.0);
	const double Elapsed = FPlatformTime::Seconds() - CancelTime;

	TestTrue(TEXT("Settled"), bComplete);
	TestTrue(FString::Printf(TEXT("Settled soon after the cancel, not at the 30 s connect timeout (took %.1f s)"), Elapsed), Elapsed < 5.0);
	TestTrue(FString::Printf(TEXT("[Canceled] error, got '%s'"), *Result->Error), Result->Error.StartsWith(TEXT("[Canceled] ")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerDeviceListTakesCancelWhileConnectingTest,
	"CaptureManager.Scripting.Device.Operations.ListDeviceTakesCanceledWhileConnecting", DeviceOperationsTestFlags)
bool FCaptureManagerDeviceListTakesCancelWhileConnectingTest::RunTest(const FString& Parameters)
{
	const TStrongObjectPtr<UCaptureManagerDeviceListTakesAsyncResult> Result(UCaptureManagerDeviceBlueprintLibrary::ListDeviceTakes(MakeUnreachableEndpoint()));

	// Long enough for the worker to be waiting in the 30 s connect.
	FPlatformProcess::Sleep(0.5f);

	const double CancelTime = FPlatformTime::Seconds();
	Result->Cancel();

	const bool bComplete = PumpGameThreadUntilComplete(*Result, 10.0);
	const double Elapsed = FPlatformTime::Seconds() - CancelTime;

	TestTrue(TEXT("Settled"), bComplete);
	TestTrue(FString::Printf(TEXT("Settled soon after the cancel, not at the 30 s connect timeout (took %.1f s)"), Elapsed), Elapsed < 5.0);
	TestTrue(FString::Printf(TEXT("[Canceled] error, got '%s'"), *Result->Error), Result->Error.StartsWith(TEXT("[Canceled] ")));
	return true;
}

#endif
