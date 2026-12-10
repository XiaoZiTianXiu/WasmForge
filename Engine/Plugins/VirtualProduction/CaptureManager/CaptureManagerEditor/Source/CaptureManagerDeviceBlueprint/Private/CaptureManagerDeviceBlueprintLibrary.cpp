// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureManagerDeviceBlueprintLibrary.h"

#include "Discovery/DiscoveryMessenger.h"

#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "Async/TaskGraphInterfaces.h"
#include "CoreGlobals.h"
#include "HAL/CriticalSection.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Interfaces/IPv4/IPv4Address.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"
#include "Tasks/Task.h"
#include "Templates/ValueOrError.h"
#include "UObject/StrongObjectPtr.h"

#include <atomic>

DEFINE_LOG_CATEGORY_STATIC(LogCaptureManagerDeviceBPLibrary, Log, All)

#define LOCTEXT_NAMESPACE "CaptureManagerDeviceBlueprintLibrary"

static FString ResolveDeviceName(const FString& DeviceName, const FString& IpAddress, int32 Port)
{
	return DeviceName.IsEmpty()
		? FString::Printf(TEXT("%s:%d"), *IpAddress, Port)
		: DeviceName;
}

void UCaptureManagerDeviceBlueprintLibrary::ConnectToDevice(
	FString DeviceName,
	FString IpAddress,
	int32 Port,
	int32 TimeoutSeconds,
	FCaptureManagerDeviceConnected OnSuccess,
	FCaptureManagerDeviceConnectFailed OnFailure)
{
	FString ResolvedName = ResolveDeviceName(DeviceName, IpAddress, Port);

	UCaptureManagerDeviceSession* Session = NewObject<UCaptureManagerDeviceSession>();
	Session->Name = ResolvedName;
	TStrongObjectPtr<UCaptureManagerDeviceSession> StrongSession(Session);

	UE::Tasks::Launch(UE_SOURCE_LOCATION,
		[StrongSession = MoveTemp(StrongSession), ResolvedName = MoveTemp(ResolvedName),
		IpAddress = MoveTemp(IpAddress), Port, TimeoutSeconds, OnSuccess = MoveTemp(OnSuccess), OnFailure = MoveTemp(OnFailure)]() mutable
		{
			ECaptureManagerDeviceError ErrorCode = ECaptureManagerDeviceError::NoError;
			FText ErrorMessage;
			const bool bConnected = StrongSession->Connect(
				IpAddress, Port, TimeoutSeconds, ErrorCode, ErrorMessage);

			TStrongObjectPtr<UCaptureManagerDeviceSession> ResultSession;
			if (bConnected)
			{
				ResultSession = MoveTemp(StrongSession);
			}

			ExecuteOnGameThread(UE_SOURCE_LOCATION,
				[ResultSession = MoveTemp(ResultSession), ResolvedName = MoveTemp(ResolvedName),
				ErrorCode, ErrorMessage = MoveTemp(ErrorMessage), OnSuccess, OnFailure]()
				{
					if (ResultSession.IsValid())
					{
						OnSuccess.ExecuteIfBound(ResultSession.Get());
					}
					else
					{
						OnFailure.ExecuteIfBound(ResolvedName, ErrorCode, ErrorMessage);
					}
				}
			);
		}
	);
}

void UCaptureManagerDeviceBlueprintLibrary::GetDeviceTakes(
	UCaptureManagerDeviceSession* Session,
	FCaptureManagerDeviceGetTakesResult OnSuccess,
	FCaptureManagerDeviceGetTakesFailed OnFailure)
{
	if (!Session)
	{
		ExecuteOnGameThread(UE_SOURCE_LOCATION,
			[OnFailure]()
			{
				OnFailure.ExecuteIfBound(nullptr, ECaptureManagerDeviceError::InvalidArgument, LOCTEXT("NullSessionGetTakes", "Session is null"));
			}
		);
		return;
	}

	TStrongObjectPtr<UCaptureManagerDeviceSession> StrongSession(Session);

	UE::Tasks::Launch(UE_SOURCE_LOCATION,
		[StrongSession = MoveTemp(StrongSession), OnSuccess = MoveTemp(OnSuccess), OnFailure = MoveTemp(OnFailure)]() mutable
		{
			ECaptureManagerDeviceError ErrorCode = ECaptureManagerDeviceError::NoError;
			FText ErrorMessage;
			TArray<FCaptureManagerDeviceTakeInfo> Takes = GetDeviceTakesSync(StrongSession.Get(), ErrorCode, ErrorMessage);

			ExecuteOnGameThread(UE_SOURCE_LOCATION,
				[StrongSession, ErrorCode, Takes = MoveTemp(Takes), ErrorMessage = MoveTemp(ErrorMessage), OnSuccess, OnFailure]()
				{
					if (ErrorCode == ECaptureManagerDeviceError::NoError)
					{
						OnSuccess.ExecuteIfBound(StrongSession.Get(), Takes);
					}
					else
					{
						OnFailure.ExecuteIfBound(StrongSession.Get(), ErrorCode, ErrorMessage);
					}
				}
			);
		}
	);
}

void UCaptureManagerDeviceBlueprintLibrary::DownloadDeviceTake(
	UCaptureManagerDeviceSession* Session,
	FString TakeName,
	FString DownloadRootDirectory,
	FCaptureManagerDeviceDownloadResult OnSuccess,
	FCaptureManagerDeviceDownloadFailed OnFailure,
	FCaptureManagerDeviceDownloadProgress OnProgress)
{
	if (!Session)
	{
		ExecuteOnGameThread(UE_SOURCE_LOCATION,
			[OnFailure, TakeName]()
			{
				OnFailure.ExecuteIfBound(nullptr, TakeName, ECaptureManagerDeviceError::InvalidArgument, LOCTEXT("NullSessionDownload", "Session is null"));
			}
		);
		return;
	}

	TStrongObjectPtr<UCaptureManagerDeviceSession> StrongSession(Session);

	UE::Tasks::Launch(UE_SOURCE_LOCATION,
		[StrongSession = MoveTemp(StrongSession), TakeName = MoveTemp(TakeName), DownloadRootDirectory = MoveTemp(DownloadRootDirectory), OnSuccess = MoveTemp(OnSuccess), OnFailure = MoveTemp(OnFailure), OnProgress = MoveTemp(OnProgress)]() mutable
		{
			UCaptureManagerDeviceSession::FOnDownloadProgress ProgressCallback;
			if (OnProgress.IsBound())
			{
				UCaptureManagerDeviceSession* SessionPtr = StrongSession.Get();
				ProgressCallback = [OnProgress, SessionPtr, TakeName](float Progress)
					{
						OnProgress.ExecuteIfBound(SessionPtr, TakeName, Progress);
					};
			}

			FString TakeDirectory;
			FText ErrorMessage;
			ECaptureManagerDeviceError ErrorCode = ECaptureManagerDeviceError::NoError;
			const bool bSuccess = StrongSession->DownloadTake(TakeName, DownloadRootDirectory, TakeDirectory, ErrorCode, ErrorMessage, MoveTemp(ProgressCallback));

			ExecuteOnGameThread(UE_SOURCE_LOCATION,
				[StrongSession, bSuccess, ErrorCode, TakeName = MoveTemp(TakeName), TakeDirectory = MoveTemp(TakeDirectory), ErrorMessage = MoveTemp(ErrorMessage), OnSuccess, OnFailure]()
				{
					if (bSuccess)
					{
						OnSuccess.ExecuteIfBound(StrongSession.Get(), TakeName, TakeDirectory);
					}
					else
					{
						OnFailure.ExecuteIfBound(StrongSession.Get(), TakeName, ErrorCode, ErrorMessage);
					}
				}
			);
		}
	);
}

bool UCaptureManagerDeviceBlueprintLibrary::CancelDeviceDownload(
	UCaptureManagerDeviceSession* Session,
	FString TakeName,
	FText& ErrorMessage)
{
	if (!Session)
	{
		ErrorMessage = LOCTEXT("NullSessionCancel", "Session is null");
		return false;
	}

	return Session->CancelDownload(TakeName, ErrorMessage);
}

void UCaptureManagerDeviceBlueprintLibrary::DisconnectDevice(
	UCaptureManagerDeviceSession* Session,
	FCaptureManagerDeviceDisconnected OnComplete)
{
	if (!Session)
	{
		ExecuteOnGameThread(UE_SOURCE_LOCATION,
			[OnComplete]()
			{
				OnComplete.ExecuteIfBound();
			}
		);
		return;
	}

	TStrongObjectPtr<UCaptureManagerDeviceSession> StrongSession(Session);

	UE::Tasks::Launch(UE_SOURCE_LOCATION,
		[StrongSession = MoveTemp(StrongSession), OnComplete = MoveTemp(OnComplete)]()
		{
			StrongSession->Disconnect();

			ExecuteOnGameThread(UE_SOURCE_LOCATION,
				[OnComplete]()
				{
					OnComplete.ExecuteIfBound();
				}
			);
		}
	);
}

void UCaptureManagerDeviceBlueprintLibrary::DisconnectDeviceSync(UCaptureManagerDeviceSession* Session)
{
	if (Session)
	{
		Session->Disconnect();
	}
}

UCaptureManagerDeviceSession* UCaptureManagerDeviceBlueprintLibrary::ConnectToDeviceSync(
	const FString& DeviceName,
	const FString& IpAddress,
	int32 Port,
	int32 TimeoutSeconds,
	ECaptureManagerDeviceError& ErrorCode,
	FText& ErrorMessage)
{
	ErrorCode = ECaptureManagerDeviceError::NoError;

	UCaptureManagerDeviceSession* Session = NewObject<UCaptureManagerDeviceSession>();
	Session->Name = ResolveDeviceName(DeviceName, IpAddress, Port);

	if (!Session->Connect(IpAddress, Port, TimeoutSeconds, ErrorCode, ErrorMessage))
	{
		return nullptr;
	}

	return Session;
}

TArray<FCaptureManagerDeviceTakeInfo> UCaptureManagerDeviceBlueprintLibrary::GetDeviceTakesSync(
	UCaptureManagerDeviceSession* Session,
	ECaptureManagerDeviceError& ErrorCode,
	FText& ErrorMessage)
{
	TArray<FCaptureManagerDeviceTakeInfo> Takes;
	ErrorCode = ECaptureManagerDeviceError::NoError;

	if (!Session)
	{
		ErrorCode = ECaptureManagerDeviceError::InvalidArgument;
		ErrorMessage = LOCTEXT("NullSessionGetTakesSync", "Session is null");
		return Takes;
	}

	Session->FetchTakes(Takes, ErrorCode, ErrorMessage);
	return Takes;
}

FString UCaptureManagerDeviceBlueprintLibrary::DownloadDeviceTakeSync(
	UCaptureManagerDeviceSession* Session,
	const FString& TakeName,
	const FString& DownloadRootDirectory,
	ECaptureManagerDeviceError& ErrorCode,
	FText& ErrorMessage)
{
	ErrorCode = ECaptureManagerDeviceError::NoError;

	if (!Session)
	{
		ErrorCode = ECaptureManagerDeviceError::InvalidArgument;
		ErrorMessage = LOCTEXT("NullSessionDownloadSync", "Session is null");
		return FString();
	}

	FString TakeDirectory;
	if (!Session->DownloadTake(TakeName, DownloadRootDirectory, TakeDirectory, ErrorCode, ErrorMessage))
	{
		return FString();
	}

	return TakeDirectory;
}

// ---------------------------------------------------------------------------
// AI / Python callable operations and worker helpers
// ---------------------------------------------------------------------------

namespace UE::CaptureManager::Private::DeviceOperations
{

constexpr int32 MinListenSeconds = 1;
constexpr int32 MaxListenSeconds = 10;
constexpr int32 ListTakesConnectTimeoutSeconds = 30;

/** Granularity at which a sleeping worker notices a cancellation request. */
constexpr float CancelPollSeconds = 0.1f;

FString ToolErrorName(ECaptureManagerDeviceToolError InError)
{
	return StaticEnum<ECaptureManagerDeviceToolError>()->GetNameStringByValue(static_cast<int64>(InError));
}

/** "[<ErrorCode name>] Message", the Error of a failed device call. */
FString FormatToolError(ECaptureManagerDeviceToolError InError, const FString& InMessage)
{
	return UE::CaptureManager::FormatAsyncError(*ToolErrorName(InError), InMessage);
}

FString ValidateEndpoint(const FCaptureManagerDeviceEndpoint& InEndpoint)
{
	if (InEndpoint.IpAddress.IsEmpty())
	{
		return TEXT("Endpoint.IpAddress is empty. Pass an IPv4 address from DiscoverDevices or ask the user for the device's address.");
	}

	FIPv4Address Parsed;
	if (!FIPv4Address::Parse(InEndpoint.IpAddress, Parsed))
	{
		return FString::Printf(TEXT("Endpoint.IpAddress '%s' is not an IPv4 address such as 192.168.1.40. Pass the address from DiscoverDevices."), *InEndpoint.IpAddress);
	}

	if (InEndpoint.Port <= 0 || InEndpoint.Port > 65535)
	{
		return FString::Printf(TEXT("Endpoint.Port %d is outside 1..65535. Pass the Port from DiscoverDevices, or omit it to use 14785."), InEndpoint.Port);
	}

	return FString();
}

ECaptureManagerDeviceToolError MapConnectError(ECaptureManagerDeviceError InError)
{
	switch (InError)
	{
		case ECaptureManagerDeviceError::InvalidArgument:
			return ECaptureManagerDeviceToolError::InvalidArgument;
		case ECaptureManagerDeviceError::ConnectionTimeout:
			return ECaptureManagerDeviceToolError::ConnectionTimeout;
		case ECaptureManagerDeviceError::Disconnected:
			return ECaptureManagerDeviceToolError::Disconnected;
		case ECaptureManagerDeviceError::NoError:
		case ECaptureManagerDeviceError::Unknown:
		case ECaptureManagerDeviceError::Canceled:
		case ECaptureManagerDeviceError::ProtocolError:
		case ECaptureManagerDeviceError::TakeNotFound:
		case ECaptureManagerDeviceError::DownloadFailed:
		default:
			return ECaptureManagerDeviceToolError::ConnectionFailed;
	}
}

FString DeviceErrorName(ECaptureManagerDeviceError InError)
{
	return StaticEnum<ECaptureManagerDeviceError>()->GetNameStringByValue(static_cast<int64>(InError));
}

FString MakeConnectErrorMessage(const FCaptureManagerDeviceEndpoint& InEndpoint, ECaptureManagerDeviceToolError InMapped, ECaptureManagerDeviceError InRaw, const FText& InRawMessage)
{
	const FString Where = FString::Printf(TEXT("%s:%d"), *InEndpoint.IpAddress, InEndpoint.Port);

	switch (InMapped)
	{
		case ECaptureManagerDeviceToolError::InvalidArgument:
			return FString::Printf(TEXT("The device rejected endpoint %s: %s. Fix Endpoint.IpAddress or Endpoint.Port."), *Where, *InRawMessage.ToString());
		case ECaptureManagerDeviceToolError::ConnectionTimeout:
			return FString::Printf(TEXT("Timed out connecting to %s. Check the device is on, on the same network, and its capture app is open, then retry."), *Where);
		default:
			return FString::Printf(TEXT("Could not connect to %s (%s: %s). Check the device is on, on the same network, and its capture app is open, then retry."),
				*Where, *DeviceErrorName(InRaw), *InRawMessage.ToString());
	}
}

/**
 * Whether the engine has begun exiting. A completion continuation then returns without touching its result: the exit
 * may already have destroyed it, as the worker ended its tracking before the continuation ran, and a result no longer
 * completes during the exit anyway (UAsyncFunctionResult).
 */
bool IsExitUnderway()
{
	return GExitPurge || IsEngineExitRequested();
}

/**
 * Sleeps for InSeconds while moving InProgress from InFromFraction towards InToFraction. Returns false as soon as
 * cancellation is requested.
 */
bool SleepUnlessCanceled(const UCaptureCancellableAsyncResult& InResult, float InSeconds, float InFromFraction, float InToFraction)
{
	const double Start = FPlatformTime::Seconds();
	for (;;)
	{
		if (InResult.ShouldCancel())
		{
			return false;
		}

		const double Elapsed = FPlatformTime::Seconds() - Start;
		if (Elapsed >= InSeconds)
		{
			InResult.GetProgressState()->Set(InToFraction);
			return true;
		}

		InResult.GetProgressState()->Set(FMath::Lerp(InFromFraction, InToFraction, static_cast<float>(Elapsed / InSeconds)));
		FPlatformProcess::Sleep(FMath::Min(CancelPollSeconds, static_cast<float>(InSeconds - Elapsed)));
	}
}

FString ValidateTakeName(const FString& InTakeName, const FString& InRoot)
{
	if (InTakeName.IsEmpty() || InTakeName == TEXT(".") || InTakeName == TEXT(".."))
	{
		return FString::Printf(TEXT("Take name '%s' is not a usable folder name. Use a TakeName from ListDeviceTakes."), *InTakeName);
	}

	for (const TCHAR Char : InTakeName)
	{
		if (Char == TEXT('/') || Char == TEXT('\\') || Char == TEXT(':') || Char == TCHAR(0))
		{
			return FString::Printf(TEXT("Take name '%s' contains a path separator, ':' or NUL and cannot be written safely. Use a TakeName from ListDeviceTakes; if the device reports it this way, tell the user."), *InTakeName);
		}
	}

	FString Destination = FPaths::Combine(InRoot, InTakeName);
	FPaths::CollapseRelativeDirectories(Destination);
	if (!FPaths::IsUnderDirectory(Destination, InRoot) || FPaths::IsSamePath(Destination, InRoot))
	{
		return FString::Printf(TEXT("Take name '%s' resolves outside DownloadRootDirectory. Use a TakeName from ListDeviceTakes."), *InTakeName);
	}

	return FString();
}

void MarkRemainingAborted(TArray<FCaptureManagerTakeDownloadResult>& InOutResults, const TArray<int32>& InPending, int32 InFirstPending, ECaptureManagerDeviceToolError InCode)
{
	for (int32 PendingIndex = InFirstPending; PendingIndex < InPending.Num(); ++PendingIndex)
	{
		FCaptureManagerTakeDownloadResult& Take = InOutResults[InPending[PendingIndex]];
		Take.Status = ECaptureManagerTakeDownloadStatus::Aborted;
		Take.ErrorCode = InCode;
		Take.ErrorMessage.Reset();
	}
}

void Finalize(FCaptureManagerBatchDownloadTakesResult& InOutBatch)
{
	for (const FCaptureManagerTakeDownloadResult& Take : InOutBatch.TakeResults)
	{
		switch (Take.Status)
		{
			case ECaptureManagerTakeDownloadStatus::Succeeded:
				++InOutBatch.SucceededCount;
				break;
			case ECaptureManagerTakeDownloadStatus::SkippedExisting:
				++InOutBatch.SkippedExistingCount;
				break;
			case ECaptureManagerTakeDownloadStatus::Failed:
				++InOutBatch.FailedCount;
				break;
			case ECaptureManagerTakeDownloadStatus::Aborted:
				++InOutBatch.AbortedCount;
				break;
		}
	}

	if (InOutBatch.ErrorCode == ECaptureManagerDeviceToolError::NoError && (InOutBatch.FailedCount > 0 || InOutBatch.AbortedCount > 0))
	{
		InOutBatch.ErrorCode = ECaptureManagerDeviceToolError::PartialFailure;
		InOutBatch.ErrorMessage = FString::Printf(TEXT("%d of %d takes failed. See each take's ErrorCode and ErrorMessage."),
			InOutBatch.FailedCount + InOutBatch.AbortedCount, InOutBatch.TakeResults.Num());
	}
}

struct FDiscoveryCollector
{
	FCriticalSection Mutex;
	TArray<FCaptureManagerDiscoveredDevice> Devices;
	bool bClosed = false;
};

struct FDownloadJob
{
	FCaptureManagerBatchDownloadRequest Request;
	FString Root;
	FCaptureManagerBatchDownloadTakesResult Batch;
	TArray<int32> Pending;
	TStrongObjectPtr<UCaptureManagerDeviceSession> Session;

	/** Rooted by Start() until the completion continuation calls Finish(). */
	UCaptureManagerDeviceDownloadAsyncResult* Result = nullptr;

	/** Null for commandlets and unattended runs. */
	TSharedPtr<FCaptureProgressNotifier> Toast;
	FText ToastTitle;

	/** Set by the worker when the device could not be reached; the call then settles with an Error. */
	bool bConnectFailed = false;

	/** Worker only. Whether the toast already shows that the download is being canceled. */
	bool bCancelShown = false;
};

/**
 * Worker. Whether Cancel(), the toast or the tool's cancellation token asked the download to stop; shows it on the
 * toast the first time. The session polls this while it connects and downloads, so a request stops the current take.
 */
bool ShouldCancelDownload(FDownloadJob& Job)
{
	if (!Job.Result->ShouldCancel())
	{
		return false;
	}

	if (!Job.bCancelShown)
	{
		Job.bCancelShown = true;
		if (Job.Toast)
		{
			Job.Toast->SetTitle(FText::Format(LOCTEXT("DownloadCanceling", "Canceling: {0}"), Job.ToastTitle));
		}
	}

	return true;
}

void RunDownloadOnWorker(FDownloadJob& Job)
{
	FCaptureManagerBatchDownloadTakesResult& Batch = Job.Batch;
	TArray<FCaptureManagerTakeDownloadResult>& Takes = Batch.TakeResults;
	IFileManager& FileManager = IFileManager::Get();

	TArray<int32> ToDownload;
	for (const int32 TakeIndex : Job.Pending)
	{
		const FString Destination = FPaths::Combine(Job.Root, Takes[TakeIndex].TakeName);
		if (FileManager.DirectoryExists(*Destination))
		{
			Takes[TakeIndex].Status = ECaptureManagerTakeDownloadStatus::SkippedExisting;
			Takes[TakeIndex].LocalTakeDirectory = Destination;
		}
		else
		{
			ToDownload.Add(TakeIndex);
		}
	}

	if (ToDownload.IsEmpty())
	{
		return;
	}

	if (!FileManager.MakeDirectory(*Job.Root, true))
	{
		const FString Message = FString::Printf(TEXT("Could not create DownloadRootDirectory '%s'. Check the path is writable, or ask the user for another folder."), *Job.Root);
		for (const int32 TakeIndex : ToDownload)
		{
			Takes[TakeIndex].Status = ECaptureManagerTakeDownloadStatus::Failed;
			Takes[TakeIndex].ErrorCode = ECaptureManagerDeviceToolError::DownloadFailed;
			Takes[TakeIndex].ErrorMessage = Message;
		}
		return;
	}

	UCaptureManagerDeviceSession* Session = Job.Session.Get();
	const UCaptureManagerDeviceSession::FShouldCancel ShouldCancel = [&Job]() { return ShouldCancelDownload(Job); };

	ECaptureManagerDeviceError ConnectError = ECaptureManagerDeviceError::NoError;
	FText ConnectMessage;
	const bool bConnected = Session->Connect(Job.Request.Endpoint.IpAddress, Job.Request.Endpoint.Port, Job.Request.ConnectionTimeoutSeconds, ConnectError, ConnectMessage, ShouldCancel);

	ON_SCOPE_EXIT
	{
		Session->Disconnect();
	};

	if (!bConnected)
	{
		Job.bConnectFailed = true;

		// Also when the connect failed for another reason just as cancellation was requested, so the caller is not
		// told to retry.
		if (ConnectError == ECaptureManagerDeviceError::Canceled || ShouldCancelDownload(Job))
		{
			Batch.ErrorCode = ECaptureManagerDeviceToolError::Canceled;
			Batch.ErrorMessage = TEXT("The download was canceled before the device was reached. Do not retry unless the user asks.");
		}
		else
		{
			Batch.ErrorCode = MapConnectError(ConnectError);
			Batch.ErrorMessage = MakeConnectErrorMessage(Job.Request.Endpoint, Batch.ErrorCode, ConnectError, ConnectMessage);
		}
		MarkRemainingAborted(Takes, ToDownload, 0, Batch.ErrorCode);
		return;
	}

	const FString StagingRoot = FPaths::Combine(Job.Root, FString::Printf(TEXT(".cmdownload-%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	ON_SCOPE_EXIT
	{
		if (FileManager.DirectoryExists(*StagingRoot) && !FileManager.DeleteDirectory(*StagingRoot, false, true))
		{
			UE_LOGF(LogCaptureManagerDeviceBPLibrary, Warning, "Could not delete download staging folder '%ls'", *StagingRoot);
		}
	};

	if (!FileManager.MakeDirectory(*StagingRoot, true))
	{
		const FString Message = FString::Printf(TEXT("Could not create a staging folder under '%s'. Check the folder is writable, then retry."), *Job.Root);
		for (const int32 TakeIndex : ToDownload)
		{
			Takes[TakeIndex].Status = ECaptureManagerTakeDownloadStatus::Failed;
			Takes[TakeIndex].ErrorCode = ECaptureManagerDeviceToolError::DownloadFailed;
			Takes[TakeIndex].ErrorMessage = Message;
		}
		return;
	}

	// Progress callbacks queued by the session may run after this function returns; they only touch shared state.
	TSharedPtr<FCaptureProgressNotifier> Toast = Job.Toast;
	TSharedRef<FCaptureAsyncProgress> Progress = Job.Result->GetProgressState();
	TSharedRef<std::atomic<int32>> ActiveTake = MakeShared<std::atomic<int32>>(INDEX_NONE);

	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	const int32 NumToDownload = ToDownload.Num();

	for (int32 Ordinal = 0; Ordinal < NumToDownload; ++Ordinal)
	{
		FCaptureManagerTakeDownloadResult& Take = Takes[ToDownload[Ordinal]];
		const FString Destination = FPaths::Combine(Job.Root, Take.TakeName);

		if (ShouldCancelDownload(Job))
		{
			Batch.ErrorCode = ECaptureManagerDeviceToolError::Canceled;
			Batch.ErrorMessage = TEXT("The download was canceled. Do not retry unless the user asks.");
			MarkRemainingAborted(Takes, ToDownload, Ordinal, Batch.ErrorCode);
			break;
		}

		if (!Session->IsConnected())
		{
			Batch.ErrorCode = ECaptureManagerDeviceToolError::Disconnected;
			Batch.ErrorMessage = TEXT("The device disconnected. Check the device is on and reachable, then retry the same request.");
			MarkRemainingAborted(Takes, ToDownload, Ordinal, Batch.ErrorCode);
			break;
		}

		if (FileManager.DirectoryExists(*Destination))
		{
			Take.Status = ECaptureManagerTakeDownloadStatus::SkippedExisting;
			Take.LocalTakeDirectory = Destination;
			continue;
		}

		ActiveTake->store(Ordinal);
		Progress->Set(static_cast<float>(Ordinal) / NumToDownload);
		if (Toast)
		{
			// The new take's starting progress first, so the title change does not redraw the previous take's value.
			// The percentage total is set here rather than up front, so the toast reads "Connecting..." until then.
			Toast->SetTotal(100.f);
			Toast->UpdateProgress(0.f);
			Toast->SetTitle(NumToDownload > 1
				? FText::Format(LOCTEXT("TakeTitleOfN", "Downloading {0} ({1}/{2})"), FText::FromString(Take.TakeName), FText::AsNumber(Ordinal + 1), FText::AsNumber(NumToDownload))
				: FText::Format(LOCTEXT("TakeTitle", "Downloading {0}"), FText::FromString(Take.TakeName)));
		}

		UCaptureManagerDeviceSession::FOnDownloadProgress OnProgress =
			[Toast, Progress, ActiveTake, Ordinal, NumToDownload](float InProgress)
			{
				if (ActiveTake->load() != Ordinal)
				{
					return;
				}

				Progress->Raise((Ordinal + FMath::Clamp(InProgress, 0.f, 1.f)) / NumToDownload);
				if (Toast)
				{
					Toast->UpdateProgress(InProgress * 100.f);
				}
			};

		FString StagedTakeDirectory;
		ECaptureManagerDeviceError DownloadError = ECaptureManagerDeviceError::NoError;
		FText DownloadMessage;
		const bool bDownloaded = Session->DownloadTake(Take.TakeName, StagingRoot, StagedTakeDirectory, DownloadError, DownloadMessage, MoveTemp(OnProgress), ShouldCancel);

		if (!bDownloaded)
		{
			const bool bLostConnection = DownloadError == ECaptureManagerDeviceError::Disconnected || !Session->IsConnected();
			if (bLostConnection)
			{
				Batch.ErrorCode = ECaptureManagerDeviceToolError::Disconnected;
				Batch.ErrorMessage = TEXT("The device disconnected. Check the device is on and reachable, then retry the same request.");
				MarkRemainingAborted(Takes, ToDownload, Ordinal, Batch.ErrorCode);
				break;
			}

			if (DownloadError == ECaptureManagerDeviceError::Canceled)
			{
				Batch.ErrorCode = ECaptureManagerDeviceToolError::Canceled;
				Batch.ErrorMessage = ShouldCancelDownload(Job)
					? FString::Printf(TEXT("The download of '%s' was canceled. Do not retry unless the user asks."), *Take.TakeName)
					: FString::Printf(TEXT("The device canceled the download of '%s' (%s). Do not retry unless the user asks."), *Take.TakeName, *DownloadMessage.ToString());
				MarkRemainingAborted(Takes, ToDownload, Ordinal, Batch.ErrorCode);
				break;
			}

			Take.Status = ECaptureManagerTakeDownloadStatus::Failed;
			switch (DownloadError)
			{
				case ECaptureManagerDeviceError::TakeNotFound:
					Take.ErrorCode = ECaptureManagerDeviceToolError::TakeNotFound;
					Take.ErrorMessage = FString::Printf(TEXT("Take '%s' is not on the device (%s). Re-run ListDeviceTakes and use a listed TakeName."), *Take.TakeName, *DownloadMessage.ToString());
					break;
				case ECaptureManagerDeviceError::InvalidArgument:
					Take.ErrorCode = ECaptureManagerDeviceToolError::InvalidArgument;
					Take.ErrorMessage = FString::Printf(TEXT("Take '%s' could not be downloaded as named (%s). Check the name is unique in this request and is not being downloaded by another call."), *Take.TakeName, *DownloadMessage.ToString());
					break;
				case ECaptureManagerDeviceError::DownloadFailed:
				case ECaptureManagerDeviceError::ProtocolError:
				case ECaptureManagerDeviceError::ConnectionTimeout:
				case ECaptureManagerDeviceError::Unknown:
				case ECaptureManagerDeviceError::NoError:
				default:
					Take.ErrorCode = ECaptureManagerDeviceToolError::DownloadFailed;
					Take.ErrorMessage = FString::Printf(TEXT("Download of take '%s' failed (%s: %s). Retry once; if it fails again, report it to the user."),
						*Take.TakeName, *DeviceErrorName(DownloadError), *DownloadMessage.ToString());
					break;
			}
			continue;
		}

		if (PlatformFile.MoveFile(*Destination, *StagedTakeDirectory))
		{
			Take.Status = ECaptureManagerTakeDownloadStatus::Succeeded;
			Take.LocalTakeDirectory = Destination;
			continue;
		}

		FileManager.DeleteDirectory(*StagedTakeDirectory, false, true);

		Take.Status = ECaptureManagerTakeDownloadStatus::Failed;
		Take.ErrorCode = ECaptureManagerDeviceToolError::DownloadFailed;
		Take.ErrorMessage = FString::Printf(TEXT("Take '%s' downloaded but could not be moved to '%s'. Check the folder is writable and not open in another program, then retry."), *Take.TakeName, *Destination);
	}

	ActiveTake->store(INDEX_NONE);
}

TValueOrError<FCaptureManagerDiscoverDevicesResult, FString> RunDiscoveryOnWorker(const UCaptureCancellableAsyncResult& InResult, int32 ListenTimeoutSeconds, int32 MaxResults)
{
	const int32 ListenSeconds = FMath::Clamp(ListenTimeoutSeconds, MinListenSeconds, MaxListenSeconds);
	const int32 Limit = FMath::Max(MaxResults, 0);

	TSharedRef<FDiscoveryCollector> Collector = MakeShared<FDiscoveryCollector>();
	TUniquePtr<FDiscoveryMessenger> Messenger = MakeUnique<FDiscoveryMessenger>();

	Messenger->SetResponseHandler(FDiscoveryMessenger::FOnResponseArrived::CreateLambda(
		[Collector](FString InServerIp, FDiscoveryResponse InResponse)
		{
			FScopeLock Lock(&Collector->Mutex);
			if (Collector->bClosed)
			{
				return;
			}

			const int32 Port = static_cast<int32>(InResponse.GetControlPort());
			const bool bKnown = Collector->Devices.ContainsByPredicate(
				[&InServerIp, Port](const FCaptureManagerDiscoveredDevice& InDevice)
				{
					return InDevice.IpAddress == InServerIp && InDevice.Port == Port;
				});

			if (!bKnown)
			{
				FCaptureManagerDiscoveredDevice& Device = Collector->Devices.AddDefaulted_GetRef();
				Device.DeviceName = InResponse.GetServerName();
				Device.IpAddress = MoveTemp(InServerIp);
				Device.Port = Port;
			}
		}));

	TProtocolResult<void> StartResult = Messenger->Start();
	if (StartResult.HasError())
	{
		return MakeError(FormatToolError(ECaptureManagerDeviceToolError::ConnectionFailed, FString::Printf(
			TEXT("Could not start listening for devices (%s). Check a network adapter is connected and UDP port 27838 is not blocked, then retry, or ask the user for the device's IP address."),
			*StartResult.GetError().GetMessage())));
	}

	ON_SCOPE_EXIT
	{
		Messenger->Stop();
		FScopeLock Lock(&Collector->Mutex);
		Collector->bClosed = true;
	};

	TProtocolResult<void> SendResult = Messenger->SendRequest();
	if (SendResult.HasError())
	{
		UE_LOGF(LogCaptureManagerDeviceBPLibrary, Warning, "Discovery request failed: %ls", *SendResult.GetError().GetMessage());
	}

	// A second request halfway through catches devices that missed the first one.
	const float HalfListen = ListenSeconds * 0.5f;
	bool bListened = SleepUnlessCanceled(InResult, HalfListen, 0.0f, 0.5f);
	if (bListened)
	{
		SendResult = Messenger->SendRequest();
		if (SendResult.HasError())
		{
			UE_LOGF(LogCaptureManagerDeviceBPLibrary, Warning, "Discovery request failed: %ls", *SendResult.GetError().GetMessage());
		}

		bListened = SleepUnlessCanceled(InResult, ListenSeconds - HalfListen, 0.5f, 1.0f);
	}

	if (!bListened)
	{
		return MakeError(FormatToolError(ECaptureManagerDeviceToolError::Canceled,
			TEXT("Device discovery was canceled before it finished. Do not retry unless asked.")));
	}

	TArray<FCaptureManagerDiscoveredDevice> Devices;
	{
		FScopeLock Lock(&Collector->Mutex);
		Collector->bClosed = true;
		Devices = MoveTemp(Collector->Devices);
	}

	FCaptureManagerDiscoverDevicesResult Result;
	Result.TotalFound = Devices.Num();
	if (Limit > 0 && Devices.Num() > Limit)
	{
		Devices.SetNum(Limit);
	}
	Result.Devices = MoveTemp(Devices);
	Result.bTruncated = Result.TotalFound > Result.Devices.Num();

	return MakeValue(MoveTemp(Result));
}

TValueOrError<FCaptureManagerListDeviceTakesResult, FString> RunListTakesOnWorker(
	const UCaptureCancellableAsyncResult& InResult,
	UCaptureManagerDeviceSession* Session,
	const FCaptureManagerDeviceEndpoint& Endpoint,
	int32 MaxResults,
	int32 Offset)
{
	const int32 SafeOffset = FMath::Max(Offset, 0);
	const int32 Limit = FMath::Max(MaxResults, 0);
	const FString CanceledMessage = FormatToolError(ECaptureManagerDeviceToolError::Canceled,
		TEXT("Listing the device's takes was canceled before it finished. Do not retry unless asked."));

	InResult.GetProgressState()->Set(0.0f);

	ECaptureManagerDeviceError ConnectError = ECaptureManagerDeviceError::NoError;
	FText ConnectMessage;
	if (!Session->Connect(Endpoint.IpAddress, Endpoint.Port, ListTakesConnectTimeoutSeconds, ConnectError, ConnectMessage,
		[&InResult]() { return InResult.ShouldCancel(); }))
	{
		if (ConnectError == ECaptureManagerDeviceError::Canceled || InResult.ShouldCancel())
		{
			return MakeError(CanceledMessage);
		}

		const ECaptureManagerDeviceToolError Mapped = MapConnectError(ConnectError);
		return MakeError(FormatToolError(Mapped, MakeConnectErrorMessage(Endpoint, Mapped, ConnectError, ConnectMessage)));
	}

	ON_SCOPE_EXIT
	{
		Session->Disconnect();
	};

	if (InResult.ShouldCancel())
	{
		return MakeError(CanceledMessage);
	}

	InResult.GetProgressState()->Set(0.5f);

	TArray<FCaptureManagerDeviceTakeInfo> DeviceTakes;
	ECaptureManagerDeviceError FetchError = ECaptureManagerDeviceError::NoError;
	FText FetchMessage;
	if (!Session->FetchTakes(DeviceTakes, FetchError, FetchMessage))
	{
		if (FetchError == ECaptureManagerDeviceError::Disconnected)
		{
			return MakeError(FormatToolError(ECaptureManagerDeviceToolError::Disconnected,
				TEXT("The device disconnected while listing takes. Check the device is on and reachable, then retry.")));
		}

		return MakeError(FormatToolError(ECaptureManagerDeviceToolError::ConnectionFailed, FString::Printf(
			TEXT("The device did not return its take list (%s: %s). Retry; if it fails again, ask the user to restart the capture app."),
			*DeviceErrorName(FetchError), *FetchMessage.ToString())));
	}

	FCaptureManagerListDeviceTakesResult Result;
	Result.TotalTakesOnDevice = DeviceTakes.Num();

	DeviceTakes.Sort([](const FCaptureManagerDeviceTakeInfo& A, const FCaptureManagerDeviceTakeInfo& B)
	{
		return A.TakeName.Compare(B.TakeName, ESearchCase::CaseSensitive) < 0;
	});

	const int32 StartIndex = FMath::Min(SafeOffset, Result.TotalTakesOnDevice);
	const int32 Available = Result.TotalTakesOnDevice - StartIndex;
	const int32 NumToReturn = Limit > 0 ? FMath::Min(Limit, Available) : Available;

	Result.Takes.Reserve(NumToReturn);

	for (int32 Index = 0; Index < NumToReturn; ++Index)
	{
		const FCaptureManagerDeviceTakeInfo& Info = DeviceTakes[StartIndex + Index];
		FCaptureManagerDeviceTakeMetadata& Take = Result.Takes.AddDefaulted_GetRef();
		Take.TakeName = Info.TakeName;
		Take.Slate = Info.Slate;
		Take.TakeNumber = Info.TakeNumber;
		Take.RecordedTimestamp = Info.DateTime.GetTicks() != 0 ? Info.DateTime.ToIso8601() : FString();
		Take.TotalSizeBytes = Info.TotalSizeBytes;
	}

	Result.bTruncated = NumToReturn < Available;
	InResult.GetProgressState()->Set(1.0f);
	return MakeValue(MoveTemp(Result));
}

} // namespace UE::CaptureManager::Private::DeviceOperations

UCaptureManagerDeviceDiscoverAsyncResult* UCaptureManagerDeviceBlueprintLibrary::DiscoverDevices(int32 ListenTimeoutSeconds, int32 MaxResults)
{
	using namespace UE::CaptureManager::Private::DeviceOperations;

	check(IsInGameThread());

	UCaptureManagerDeviceDiscoverAsyncResult* Result = NewObject<UCaptureManagerDeviceDiscoverAsyncResult>();
	Result->Start();

	using FOutcome = TValueOrError<FCaptureManagerDiscoverDevicesResult, FString>;
	TSharedRef<TOptional<FOutcome>> Outcome = MakeShared<TOptional<FOutcome>>();

	UE::Tasks::FTask Task = UE::Tasks::Launch(UE_SOURCE_LOCATION, [Result, Outcome, ListenTimeoutSeconds, MaxResults]()
	{
		Outcome->Emplace(RunDiscoveryOnWorker(*Result, ListenTimeoutSeconds, MaxResults));

		// Here rather than in the continuation: the exit waits for this on the game thread.
		Result->EndWork();
	}, UE::Tasks::ETaskPriority::BackgroundNormal);

	UE::Tasks::Launch(UE_SOURCE_LOCATION, [Result, Outcome]()
	{
		if (IsExitUnderway())
		{
			return;
		}

		FOutcome& Settled = Outcome->GetValue();
		if (Settled.HasError())
		{
			Result->SetError(Settled.GetError());
		}
		else
		{
			Result->SetValue(Settled.StealValue());
		}
		Result->Finish();
	}, Task, UE::Tasks::ETaskPriority::Normal, UE::Tasks::EExtendedTaskPriority::GameThreadNormalPri);

	return Result;
}

UCaptureManagerDeviceListTakesAsyncResult* UCaptureManagerDeviceBlueprintLibrary::ListDeviceTakes(const FCaptureManagerDeviceEndpoint& Endpoint, int32 MaxResults, int32 Offset)
{
	using namespace UE::AsyncFunctionResult;
	using namespace UE::CaptureManager::Private::DeviceOperations;

	check(IsInGameThread());

	const FString EndpointError = ValidateEndpoint(Endpoint);
	if (!EndpointError.IsEmpty())
	{
		return MakeErrorResult<UCaptureManagerDeviceListTakesAsyncResult>(FormatToolError(ECaptureManagerDeviceToolError::InvalidArgument, EndpointError));
	}

	UCaptureManagerDeviceListTakesAsyncResult* Result = NewObject<UCaptureManagerDeviceListTakesAsyncResult>();

	using FOutcome = TValueOrError<FCaptureManagerListDeviceTakesResult, FString>;

	struct FListJob
	{
		TStrongObjectPtr<UCaptureManagerDeviceSession> Session;
		TOptional<FOutcome> Outcome;
	};

	TSharedRef<FListJob> Job = MakeShared<FListJob>();
	Job->Session.Reset(NewObject<UCaptureManagerDeviceSession>());
	Result->Start();

	UE::Tasks::FTask Task = UE::Tasks::Launch(UE_SOURCE_LOCATION, [Result, Job, Endpoint, MaxResults, Offset]()
	{
		Job->Outcome.Emplace(RunListTakesOnWorker(*Result, Job->Session.Get(), Endpoint, MaxResults, Offset));

		// Here rather than in the continuation: the exit waits for this on the game thread.
		Result->EndWork();
	}, UE::Tasks::ETaskPriority::BackgroundNormal);

	UE::Tasks::Launch(UE_SOURCE_LOCATION, [Result, Job]()
	{
		if (IsExitUnderway())
		{
			return;
		}

		FOutcome& Settled = Job->Outcome.GetValue();
		if (Settled.HasError())
		{
			Result->SetError(Settled.GetError());
		}
		else
		{
			Result->SetValue(Settled.StealValue());
		}
		Job->Session.Reset();
		Result->Finish();
	}, Task, UE::Tasks::ETaskPriority::Normal, UE::Tasks::EExtendedTaskPriority::GameThreadNormalPri);

	return Result;
}

UCaptureManagerDeviceDownloadAsyncResult* UCaptureManagerDeviceBlueprintLibrary::DownloadDeviceTakes(const FCaptureManagerBatchDownloadRequest& Request)
{
	using namespace UE::AsyncFunctionResult;
	using namespace UE::CaptureManager::Private::DeviceOperations;

	check(IsInGameThread());

	// Cheap checks first; a rejection settles the result before it is returned, without a toast.
	FString RequestError = ValidateEndpoint(Request.Endpoint);
	if (RequestError.IsEmpty())
	{
		if (Request.TakeNames.IsEmpty())
		{
			RequestError = TEXT("TakeNames is empty. Pass the TakeNames to download from ListDeviceTakes.");
		}
		else if (Request.DownloadRootDirectory.IsEmpty())
		{
			RequestError = TEXT("DownloadRootDirectory is empty. Pass an absolute folder path on the local filesystem.");
		}
		else if (FPaths::IsRelative(Request.DownloadRootDirectory))
		{
			RequestError = FString::Printf(TEXT("DownloadRootDirectory '%s' is not absolute. Pass a full path such as D:/Footage."), *Request.DownloadRootDirectory);
		}
		else if (Request.ConnectionTimeoutSeconds <= 0)
		{
			RequestError = FString::Printf(TEXT("ConnectionTimeoutSeconds %d must be positive. Pass seconds to wait, or omit it to use 30."), Request.ConnectionTimeoutSeconds);
		}
	}

	if (!RequestError.IsEmpty())
	{
		return MakeErrorResult<UCaptureManagerDeviceDownloadAsyncResult>(FormatToolError(ECaptureManagerDeviceToolError::InvalidArgument, RequestError));
	}

	UCaptureManagerDeviceDownloadAsyncResult* Result = NewObject<UCaptureManagerDeviceDownloadAsyncResult>();

	TSharedRef<FDownloadJob> Job = MakeShared<FDownloadJob>();
	Job->Request = Request;
	Job->Root = Request.DownloadRootDirectory;
	FPaths::NormalizeDirectoryName(Job->Root);

	FCaptureManagerBatchDownloadTakesResult& Batch = Job->Batch;
	Batch.TakeResults.Reserve(Request.TakeNames.Num());

	TSet<FString> SeenLower;
	for (int32 Index = 0; Index < Request.TakeNames.Num(); ++Index)
	{
		const FString& TakeName = Request.TakeNames[Index];
		FCaptureManagerTakeDownloadResult& Take = Batch.TakeResults.AddDefaulted_GetRef();
		Take.TakeName = TakeName;

		const FString NameError = ValidateTakeName(TakeName, Job->Root);
		if (!NameError.IsEmpty())
		{
			Take.Status = ECaptureManagerTakeDownloadStatus::Failed;
			Take.ErrorCode = ECaptureManagerDeviceToolError::InvalidArgument;
			Take.ErrorMessage = NameError;
			continue;
		}

		bool bAlreadySeen = false;
		SeenLower.Add(TakeName.ToLower(), &bAlreadySeen);
		if (bAlreadySeen)
		{
			Take.Status = ECaptureManagerTakeDownloadStatus::Failed;
			Take.ErrorCode = ECaptureManagerDeviceToolError::InvalidArgument;
			Take.ErrorMessage = FString::Printf(TEXT("Take name '%s' repeats an earlier name in TakeNames (names differing only by case are duplicates). The earlier entry is downloaded; remove the repeat."), *TakeName);
			continue;
		}

		Job->Pending.Add(Index);
	}

	Job->Session.Reset(NewObject<UCaptureManagerDeviceSession>());
	Job->Result = Result;
	Result->Start();

	Job->ToastTitle = FText::Format(LOCTEXT("DownloadTitle", "Downloading takes from {0}"), FText::FromString(Request.Endpoint.IpAddress));
	FCaptureProgressNotifier::FFormatConfig FormatConfig;
	FormatConfig.StartingSubText = LOCTEXT("DownloadStarting", "Connecting...");
	FormatConfig.ProgressRatioFormat = LOCTEXT("DownloadProgress", "Progress {0}%");
	FormatConfig.ProgressFormat = LOCTEXT("DownloadProgressNoTotal", "Progress {0}%");
	Job->Toast = Result->OpenProgressToast(Job->ToastTitle, FormatConfig);

	UE::Tasks::FTask Task = UE::Tasks::Launch(UE_SOURCE_LOCATION, [Job]()
	{
		RunDownloadOnWorker(*Job);
		Finalize(Job->Batch);

		// Here rather than in the continuation: the exit waits for this on the game thread.
		Job->Result->EndWork();
	}, UE::Tasks::ETaskPriority::BackgroundNormal);

	UE::Tasks::Launch(UE_SOURCE_LOCATION, [Job]()
	{
		if (IsExitUnderway())
		{
			return;
		}

		const FCaptureManagerBatchDownloadTakesResult& Outcome = Job->Batch;
		UCaptureManagerDeviceDownloadAsyncResult* Result = Job->Result;

		if (Job->Toast)
		{
			if (Outcome.ErrorCode == ECaptureManagerDeviceToolError::Canceled)
			{
				Job->Toast->FinishFailure(FText::Format(LOCTEXT("DownloadCanceledFmt", "{0}: canceled"), Job->ToastTitle));
			}
			else if (Job->bConnectFailed)
			{
				Job->Toast->FinishFailure(FText::Format(LOCTEXT("DownloadFailedFmt", "{0} failed: {1}"), Job->ToastTitle, FText::FromString(Outcome.ErrorMessage)));
			}
			else
			{
				const FText Summary = FText::Format(
					LOCTEXT("DownloadSummary", "{0} downloaded, {1} already present, {2} failed, {3} aborted"),
					FText::AsNumber(Outcome.SucceededCount), FText::AsNumber(Outcome.SkippedExistingCount),
					FText::AsNumber(Outcome.FailedCount), FText::AsNumber(Outcome.AbortedCount));

				if (Outcome.ErrorCode == ECaptureManagerDeviceToolError::NoError)
				{
					Job->Toast->FinishSuccess(Summary);
				}
				else
				{
					Job->Toast->FinishFailure(Summary);
				}
			}
		}

		if (Job->bConnectFailed)
		{
			Result->SetError(FormatToolError(Outcome.ErrorCode, Outcome.ErrorMessage));
		}
		else
		{
			Result->GetProgressState()->Set(1.0f);
			Result->SetValue(MoveTemp(Job->Batch));
		}

		Job->Session.Reset();
		Job->Toast.Reset();
		Job->Result = nullptr;
		Result->Finish();
	}, Task, UE::Tasks::ETaskPriority::Normal, UE::Tasks::EExtendedTaskPriority::GameThreadNormalPri);

	return Result;
}

#undef LOCTEXT_NAMESPACE
