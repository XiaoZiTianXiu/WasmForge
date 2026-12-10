// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FileSystemToolset.h"
#include "FileSystemToolsetAsync.h"
#include "FileSystemToolsetUtils.h"

#include "AddressInfoTypes.h"
#include "Algo/AllOf.h"
#include "Async/Async.h"
#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "Containers/StringConv.h"
#include "Containers/Ticker.h"
#include "HAL/CriticalSection.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Http/HttpClient.h"
#include "IPAddress.h"
#include "Memory/MemoryView.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"
#include "SocketSubsystem.h"
#include "Templates/SharedPointer.h"
#include "UObject/StrongObjectPtr.h"

#include <atomic>

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <ws2tcpip.h>
#include "Windows/HideWindowsPlatformTypes.h"
#else
#include <arpa/inet.h>
#endif

namespace UE::FileSystemToolset::Private
{
	struct FDownloadHttpClient
	{
		FDownloadHttpClient()
		{
			FHttpConnectionPoolParams ConnectionPoolParams;
			ConnectionPool = IHttpManager::Get().CreateConnectionPool(ConnectionPoolParams);
			Client = ConnectionPool->CreateClient(MakeDownloadHttpClientParams());
		}

		THttpUniquePtr<IHttpConnectionPool> ConnectionPool;
		THttpUniquePtr<IHttpClient> Client;
	};

	TUniquePtr<FDownloadHttpClient> DownloadHttpClient;
	std::atomic<bool> bDownloadHttpClientInitialized{false};
	FCriticalSection ActiveDownloadMonitorsMutex;
	TArray<TRefCountPtr<IHttpResponseMonitor>> ActiveDownloadMonitors;

#if WITH_DEV_AUTOMATION_TESTS
	IHttpClient* DownloadHttpClientForTesting = nullptr;
	const FAddressInfoResult* DownloadAddressInfoForTesting = nullptr;
#endif

	FHttpClientParams MakeDownloadHttpClientParams()
	{
		FHttpClientParams ClientParams;
		ClientParams.TotalTimeoutMs = DownloadTimeoutMilliseconds;
		ClientParams.TlsLevel = EHttpTlsLevel::All;
		ClientParams.bFollowRedirects = false;
		return ClientParams;
	}

	IHttpClient& GetDownloadHttpClient()
	{
#if WITH_DEV_AUTOMATION_TESTS
		if (DownloadHttpClientForTesting)
		{
			return *DownloadHttpClientForTesting;
		}
#endif
		check(DownloadHttpClient.IsValid());
		return *DownloadHttpClient->Client;
	}

	void AddActiveDownloadMonitor(const TRefCountPtr<IHttpResponseMonitor>& Monitor)
	{
		FScopeLock Lock(&ActiveDownloadMonitorsMutex);
		ActiveDownloadMonitors.Add(Monitor);
	}

	void RemoveActiveDownloadMonitor(const TRefCountPtr<IHttpResponseMonitor>& Monitor)
	{
		FScopeLock Lock(&ActiveDownloadMonitorsMutex);
		ActiveDownloadMonitors.RemoveSingleSwap(Monitor);
	}

	FString GetUrlHost(const FString& Url)
	{
		const int32 SchemeEnd = Url.Find(TEXT("://"), ESearchCase::CaseSensitive);
		const int32 AuthorityStart = SchemeEnd == INDEX_NONE ? 0 : SchemeEnd + 3;
		int32 AuthorityEnd = Url.Len();
		for (const TCHAR Delimiter : { TEXT('/'), TEXT('?'), TEXT('#') })
		{
			const int32 DelimiterIndex = Url.Find(FString::Chr(Delimiter), ESearchCase::CaseSensitive, ESearchDir::FromStart, AuthorityStart);
			if (DelimiterIndex != INDEX_NONE && DelimiterIndex < AuthorityEnd)
			{
				AuthorityEnd = DelimiterIndex;
			}
		}
		const FString Authority = Url.Mid(AuthorityStart, AuthorityEnd - AuthorityStart);
		if (Authority.Contains(TEXT("@"), ESearchCase::CaseSensitive))
		{
			return {};
		}
		if (Authority.StartsWith(TEXT("["), ESearchCase::CaseSensitive))
		{
			const int32 ClosingBracket = Authority.Find(TEXT("]"), ESearchCase::CaseSensitive, ESearchDir::FromStart, 1);
			return ClosingBracket == INDEX_NONE ? FString() : Authority.Mid(1, ClosingBracket - 1);
		}
		int32 PortDelimiter = INDEX_NONE;
		return Authority.FindChar(TEXT(':'), PortDelimiter) ? Authority.Left(PortDelimiter) : Authority;
	}

	/// Rejects a host name that must not be resolved at all. Costs nothing and needs no socket subsystem.
	FString ValidateHostName(const FString& Host)
	{
		if (Host.IsEmpty())
		{
			return TEXT("URL must contain a host.");
		}
		if (Host.Equals(TEXT("localhost"), ESearchCase::IgnoreCase) || Host.EndsWith(TEXT(".localhost"), ESearchCase::IgnoreCase))
		{
			return TEXT("URL host resolves to a blocked address.");
		}
		return {};
	}

	// This pre-flight check cannot prevent DNS rebinding because the HTTP client resolves the host again.
	FString ValidateResolvedAddresses(const FString& Host, const FAddressInfoResult& AddressInfo)
	{
		if (AddressInfo.ReturnCode != SE_NO_ERROR || AddressInfo.Results.IsEmpty())
		{
			return FString::Printf(TEXT("Could not resolve URL host '%s'."), *Host);
		}
		for (const FAddressInfoResultData& Result : AddressInfo.Results)
		{
			if (IsBlockedAddressBytes(Result.Address->GetRawIp()))
			{
				return TEXT("URL host resolves to a blocked address.");
			}
		}
		return {};
	}

	bool TryClaimDownloadCompletion(const TSharedRef<std::atomic<bool>, ESPMode::ThreadSafe>& CompletionClaimed)
	{
		return !CompletionClaimed->exchange(true);
	}

	FString WriteDownloadFile(const FString& FullPath, TArray<uint8>&& ContentBytes, bool bOverwrite, const TSharedRef<std::atomic<bool>, ESPMode::ThreadSafe>& CompletionClaimed, bool& bOutCompletionClaimed)
	{
		bOutCompletionClaimed = false;
		if (CompletionClaimed->load())
		{
			return {};
		}

		const FString ParentDirectory = FPaths::GetPath(FullPath);
		if (!IFileManager::Get().MakeDirectory(*ParentDirectory, true))
		{
			return FString::Printf(TEXT("Could not create destination directory '%s'."), *ParentDirectory);
		}

		const FString TemporaryPath = FPaths::Combine(FPaths::GetPath(FullPath), FString::Printf(TEXT("%s.%s.download"), *FPaths::GetCleanFilename(FullPath), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		bool bDeleteTemporaryFile = true;
		ON_SCOPE_EXIT
		{
			if (bDeleteTemporaryFile)
			{
				IFileManager::Get().Delete(*TemporaryPath, false, true, true);
			}
		};
		if (!FFileHelper::SaveArrayToFile(ContentBytes, *TemporaryPath))
		{
			return FString::Printf(TEXT("Could not write temporary download file '%s'."), *TemporaryPath);
		}
		if (!TryClaimDownloadCompletion(CompletionClaimed))
		{
			return {};
		}
		bOutCompletionClaimed = true;
		IFileManager& FileManager = IFileManager::Get();
		const bool bFileExists = FileManager.FileExists(*FullPath);
		if (bFileExists && !bOverwrite)
		{
			return FString::Printf(TEXT("File '%s' already exists. Set bOverwrite to true to replace it."), *FullPath);
		}
		FString MoveError;
		if (!MoveTemporaryFile(FullPath, TemporaryPath, bFileExists, MoveError))
		{
			return MoveError;
		}
		bDeleteTemporaryFile = false;
		return {};
	}

	void QueueDownloadResult(const TSharedRef<TStrongObjectPtr<UAsyncFunctionResultVoid>, ESPMode::ThreadSafe>& Result, const TSharedRef<FTrackedAsyncWork, ESPMode::ThreadSafe>& Work, FString Error)
	{
		AsyncTask(ENamedThreads::GameThread, [Result, Work, Error = MoveTemp(Error)]()
		{
			(void)Work;
			if (Error.IsEmpty())
			{
				(*Result)->SetCompleted();
			}
			else
			{
				(*Result)->SetError(Error);
			}
		});
	}

#if WITH_DEV_AUTOMATION_TESTS
	void QueueDownloadResultForTesting(UAsyncFunctionResultVoid& Result, FString Error)
	{
		QueueDownloadResult(MakeShared<TStrongObjectPtr<UAsyncFunctionResultVoid>, ESPMode::ThreadSafe>(&Result), MakeShared<FTrackedAsyncWork, ESPMode::ThreadSafe>(), MoveTemp(Error));
	}
#endif

	void TryCompleteDownloadResult(const TSharedRef<TStrongObjectPtr<UAsyncFunctionResultVoid>, ESPMode::ThreadSafe>& Result, const TSharedRef<FTrackedAsyncWork, ESPMode::ThreadSafe>& Work, const TSharedRef<std::atomic<bool>, ESPMode::ThreadSafe>& CompletionClaimed, FString Error)
	{
		if (!TryClaimDownloadCompletion(CompletionClaimed))
		{
			return;
		}
		QueueDownloadResult(Result, Work, MoveTemp(Error));
	}

	class FDownloadOperation final : public IHttpReceiver
	{
	public:
		FDownloadOperation(const FDownloadOperation&) = delete;
		FDownloadOperation& operator=(const FDownloadOperation&) = delete;

		static void Start(const FString& Url, const FString& FullPath, bool bOverwrite, const TSharedRef<TStrongObjectPtr<UAsyncFunctionResultVoid>, ESPMode::ThreadSafe>& Result, const TSharedRef<FTrackedAsyncWork, ESPMode::ThreadSafe>& Work)
		{
			TSharedRef<FDownloadOperation, ESPMode::ThreadSafe> Operation = MakeShared<FDownloadOperation, ESPMode::ThreadSafe>(FullPath, bOverwrite, Result, Work);
			Operation->Request = GetDownloadHttpClient().TryCreateRequest(FHttpRequestParams());
			if (!Operation->Request)
			{
				TryCompleteDownloadResult(Result, Work, Operation->CompletionClaimed, TEXT("Could not create HTTPS request."));
				return;
			}

			FTCHARToUTF8 UrlUTF8(*Url);
			Operation->Request->SetUri(FAnsiStringView(UrlUTF8.Get(), UrlUTF8.Length()));
			Operation->Request->SetMethod(EHttpMethod::Get);
			Operation->SelfReference = Operation;
			Operation->Request->SendAsync(&Operation.Get(), Operation->Response);
			if (!Operation->Response)
			{
				Operation->SelfReference.Reset();
				TryCompleteDownloadResult(Result, Work, Operation->CompletionClaimed, TEXT("Could not start HTTPS request."));
				return;
			}
		}

		FDownloadOperation(const FString& InFullPath, bool bInOverwrite, const TSharedRef<TStrongObjectPtr<UAsyncFunctionResultVoid>, ESPMode::ThreadSafe>& InResult, const TSharedRef<FTrackedAsyncWork, ESPMode::ThreadSafe>& InWork) : FullPath(InFullPath), Result(InResult), Work(InWork), CompletionClaimed(MakeShared<std::atomic<bool>, ESPMode::ThreadSafe>(false)), bOverwrite(bInOverwrite)
		{
		}

	private:
		virtual TNotNull<IHttpReceiver*> OnCreate(IHttpResponse& InResponse) override
		{
			Monitor = InResponse.GetMonitor();
			AddActiveDownloadMonitor(Monitor);
			const TRefCountPtr<IHttpResponseMonitor> RequestMonitor = Monitor;
			Work->SetTickerHandle(FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([CompletionClaimed = CompletionClaimed, WeakResult = TWeakObjectPtr<UAsyncFunctionResultVoid>(Result->Get()), WeakWork = Work.ToWeakPtr(), RequestMonitor](float)
			{
				const TSharedPtr<FTrackedAsyncWork, ESPMode::ThreadSafe> PinnedWork = WeakWork.Pin();
				UAsyncFunctionResultVoid* PinnedResult = WeakResult.Get();
				if (!PinnedWork.IsValid() || !PinnedResult)
				{
					return false;
				}
				if (PinnedWork->IsCancellationRequested())
				{
					if (!CompletionClaimed->exchange(true))
					{
						RequestMonitor->Cancel();
						PinnedResult->SetError(TEXT("HTTPS request was canceled."));
					}
					return false;
				}
				return PollRequestCancellation(CompletionClaimed, [&RequestMonitor]() { RequestMonitor->Cancel(); }, *PinnedResult);
			}), 0.05f));
			return this;
		}

		virtual TNotNull<IHttpReceiver*> OnHeaders(IHttpResponse& InResponse) override
		{
			if (ExceedsDeclaredDownloadResponseLimit(InResponse.GetContentLength()))
			{
				bLimitExceeded.store(true);
				InResponse.Cancel();
			}
			return this;
		}

		virtual TNotNull<IHttpReceiver*> OnBody(IHttpResponse& InResponse, FMemoryView& Data) override
		{
			if (Data.GetSize() > MAX_int64 || ExceedsDownloadResponseLimit(Bytes.Num(), static_cast<int64>(Data.GetSize())))
			{
				bLimitExceeded.store(true);
				InResponse.Cancel();
				return this;
			}
			Bytes.Append(static_cast<const uint8*>(Data.GetData()), static_cast<int32>(Data.GetSize()));
			return this;
		}

		virtual IHttpReceiver* OnComplete(IHttpResponse& InResponse) override
		{
			TSharedPtr<FDownloadOperation, ESPMode::ThreadSafe> KeepAlive = MoveTemp(SelfReference);
			RemoveActiveDownloadMonitor(Monitor);
			if (CompletionClaimed->load())
			{
				return nullptr;
			}

			FString Error;
			if (bLimitExceeded.load())
			{
				Error = TEXT("HTTPS response exceeds 1 GiB.");
			}
			else if (InResponse.GetErrorCode() != EHttpErrorCode::None)
			{
				Error = TEXT("HTTPS request failed.");
			}
			else if (InResponse.GetStatusCode() >= 300 && InResponse.GetStatusCode() < 400)
			{
				Error = TEXT("Redirected HTTPS responses are not downloaded.");
			}
			else if (InResponse.GetStatusCode() != 200)
			{
				Error = FString::Printf(TEXT("HTTPS request failed with status %d."), InResponse.GetStatusCode());
			}

			if (!Error.IsEmpty())
			{
				TryCompleteDownloadResult(Result, Work, CompletionClaimed, MoveTemp(Error));
				return nullptr;
			}
			AsyncTask(ENamedThreads::GameThread, [FullPath = MoveTemp(FullPath), Result = Result, Work = Work, CompletionClaimed = CompletionClaimed, bOverwrite = bOverwrite, ContentBytes = MoveTemp(Bytes)]() mutable
			{
				if (CompletionClaimed->load() || Work->IsCancellationRequested() || (*Result)->IsCanceled())
				{
					TryCompleteDownloadResult(Result, Work, CompletionClaimed, TEXT("HTTPS request was canceled."));
					return;
				}
				FString PreparationError;
				if (bOverwrite && !TryPrepareFileForWrite(FullPath, PreparationError))
				{
					TryCompleteDownloadResult(Result, Work, CompletionClaimed, MoveTemp(PreparationError));
					return;
				}
				Async(EAsyncExecution::ThreadPool, [FullPath = MoveTemp(FullPath), Result = Result, Work = Work, CompletionClaimed = CompletionClaimed, bOverwrite = bOverwrite, ContentBytes = MoveTemp(ContentBytes)]() mutable
				{
					if (Work->IsCancellationRequested() || (*Result)->IsCanceled())
					{
						TryCompleteDownloadResult(Result, Work, CompletionClaimed, TEXT("HTTPS request was canceled."));
						return;
					}
					bool bWriteClaimedCompletion = false;
					FString WriteError = WriteDownloadFile(FullPath, MoveTemp(ContentBytes), bOverwrite, CompletionClaimed, bWriteClaimedCompletion);
					if (bWriteClaimedCompletion)
					{
						QueueDownloadResult(Result, Work, MoveTemp(WriteError));
					}
					else
					{
						TryCompleteDownloadResult(Result, Work, CompletionClaimed, MoveTemp(WriteError));
					}
				});
			});
			return nullptr;
		}

		FString FullPath;
		TSharedRef<TStrongObjectPtr<UAsyncFunctionResultVoid>, ESPMode::ThreadSafe> Result;
		TSharedRef<FTrackedAsyncWork, ESPMode::ThreadSafe> Work;
		TSharedRef<std::atomic<bool>, ESPMode::ThreadSafe> CompletionClaimed;
		bool bOverwrite;
		THttpUniquePtr<IHttpRequest> Request;
		THttpUniquePtr<IHttpResponse> Response;
		TRefCountPtr<IHttpResponseMonitor> Monitor;
		TArray<uint8> Bytes;
		std::atomic<bool> bLimitExceeded{false};
		TSharedPtr<FDownloadOperation, ESPMode::ThreadSafe> SelfReference;
	};

void InitializeDownloadHttpClient()
{
	check(!DownloadHttpClient.IsValid());
	DownloadHttpClient = MakeUnique<FDownloadHttpClient>();
	bDownloadHttpClientInitialized = true;
}

void ShutdownDownloadHttpClient()
{
	bDownloadHttpClientInitialized = false;
	TArray<TRefCountPtr<IHttpResponseMonitor>> Monitors;
	{
		FScopeLock Lock(&ActiveDownloadMonitorsMutex);
		Monitors = ActiveDownloadMonitors;
	}
	for (const TRefCountPtr<IHttpResponseMonitor>& Monitor : Monitors)
	{
		Monitor->Cancel();
	}
	for (const TRefCountPtr<IHttpResponseMonitor>& Monitor : Monitors)
	{
		Monitor->Wait();
	}
	{
		FScopeLock Lock(&ActiveDownloadMonitorsMutex);
		ActiveDownloadMonitors.Reset();
	}
	DownloadHttpClient.Reset();
}

#if WITH_DEV_AUTOMATION_TESTS
void SetDownloadHttpClientForTesting(IHttpClient* HttpClient)
{
	DownloadHttpClientForTesting = HttpClient;
}

void SetDownloadAddressInfoForTesting(const FAddressInfoResult* AddressInfo)
{
	DownloadAddressInfoForTesting = AddressInfo;
}
#endif

bool ExceedsDeclaredDownloadResponseLimit(uint64 ContentLength)
{
	return ContentLength != MAX_uint64 && ContentLength > MaximumDownloadResponseBytes;
}

bool ExceedsDownloadResponseLimit(int64 ExistingBytes, int64 AdditionalBytes)
{
	return ExistingBytes < 0 || AdditionalBytes < 0 || ExistingBytes > MaximumDownloadResponseBytes || AdditionalBytes > MaximumDownloadResponseBytes - ExistingBytes;
}

bool IsBlockedAddressBytes(TConstArrayView<uint8> Address)
{
	auto IsBlockedIPv4 = [](TConstArrayView<uint8> IPv4)
	{
		return IPv4[0] == 0 || IPv4[0] == 10 || IPv4[0] == 127 || (IPv4[0] == 169 && IPv4[1] == 254) || (IPv4[0] == 172 && (IPv4[1] & 0xf0) == 16) || (IPv4[0] == 192 && IPv4[1] == 168) || IPv4[0] >= 224;
	};
	if (Address.Num() == 4)
	{
		return IsBlockedIPv4(Address);
	}
	if (Address.Num() != 16)
	{
		return true;
	}
	const bool bFirstEightZero = Algo::AllOf(Address.Left(8), [](uint8 Byte) { return Byte == 0; });
	const bool bFirstTenZero = bFirstEightZero && Address[8] == 0 && Address[9] == 0;
	const bool bFirstTwelveZero = bFirstTenZero && Address[10] == 0 && Address[11] == 0;
	const bool bIPv4Mapped = bFirstTenZero && Address[10] == 0xff && Address[11] == 0xff;
	if (bIPv4Mapped)
	{
		return IsBlockedIPv4(Address.Right(4));
	}
	const bool bIPv4Compatible = bFirstTwelveZero;
	const bool bIPv4Translated = bFirstEightZero && Address[8] == 0xff && Address[9] == 0xff && Address[10] == 0 && Address[11] == 0;
	const bool bNAT64 = Address[0] == 0x00 && Address[1] == 0x64 && Address[2] == 0xff && Address[3] == 0x9b && Algo::AllOf(Address.Slice(4, 8), [](uint8 Byte) { return Byte == 0; });
	const bool bLocalNAT64 = Address[0] == 0x00 && Address[1] == 0x64 && Address[2] == 0xff && Address[3] == 0x9b && Address[4] == 0x00 && Address[5] == 0x01;
	const bool bSixToFour = Address[0] == 0x20 && Address[1] == 0x02;
	const bool bSiteLocal = Address[0] == 0xfe && (Address[1] & 0xc0) == 0xc0;
	const bool bUniqueLocal = (Address[0] & 0xfe) == 0xfc;
	const bool bLinkLocal = Address[0] == 0xfe && (Address[1] & 0xc0) == 0x80;
	const bool bMulticast = Address[0] == 0xff;
	return bIPv4Compatible || bIPv4Translated || bNAT64 || bLocalNAT64 || bSixToFour || bSiteLocal || bUniqueLocal || bLinkLocal || bMulticast;
}

bool PollAddressResolution(const TSharedRef<std::atomic<bool>, ESPMode::ThreadSafe>& CompletionClaimed, double DeadlineSeconds, UAsyncFunctionResult& InOutResult)
{
	if (!PollRequestCancellation(CompletionClaimed, []() {}, InOutResult))
	{
		return false;
	}
	if (FPlatformTime::Seconds() < DeadlineSeconds)
	{
		return true;
	}
	if (!CompletionClaimed->exchange(true))
	{
		InOutResult.SetError(TEXT("HTTPS host resolution timed out."));
	}
	return false;
}

bool PollRequestCancellation(const TSharedRef<std::atomic<bool>, ESPMode::ThreadSafe>& CompletionClaimed, TFunctionRef<void()> CancelRequest, UAsyncFunctionResult& InOutResult)
{
	if (CompletionClaimed->load())
	{
		return false;
	}
	if (!InOutResult.IsCanceled())
	{
		return true;
	}
	if (!CompletionClaimed->exchange(true))
	{
		CancelRequest();
		InOutResult.SetError(TEXT("HTTPS request was canceled."));
	}
	return false;
}

}

UAsyncFunctionResultVoid* UFileSystemToolset::DownloadUrl(const FString& Url, const FString& DestinationPath, bool bOverwrite)
{
	using namespace UE::AsyncFunctionResult;

	FString FullPath;
	if (!UE::FileSystemToolset::Private::TryResolvePath(DestinationPath, true, FullPath))
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("Destination path is invalid."));
	}
	if (!bOverwrite && IFileManager::Get().FileExists(*FullPath))
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(FString::Printf(TEXT("File '%s' already exists. Set bOverwrite to true to replace it."), *FullPath));
	}
	if (!Url.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase))
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("URL must use HTTPS."));
	}

	const FString Host = UE::FileSystemToolset::Private::GetUrlHost(Url);
	const FString HostNameError = UE::FileSystemToolset::Private::ValidateHostName(Host);
	if (!HostNameError.IsEmpty())
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(HostNameError);
	}

	// ISocketSubsystem::Get() can load the Sockets module, so call it on the game thread before asynchronous resolution.
	ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	if (!SocketSubsystem)
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("The socket subsystem is unavailable."));
	}
	// inet_pton is called directly because ISocketSubsystem::GetAddressFromString translates whatever socket
	// error happens to be pending when the parse fails, and an unrelated error hits check(0) on Windows.
	const bool bIPv6 = Host.Contains(TEXT(":"));
	const bool bNumericHost = bIPv6 || Algo::AllOf(Host, [](TCHAR Character) { return (Character >= TEXT('0') && Character <= TEXT('9')) || Character == TEXT('.'); });
	if (bNumericHost)
	{
		uint8 AddressBytes[16] = {};
		if (inet_pton(bIPv6 ? AF_INET6 : AF_INET, TCHAR_TO_ANSI(*Host), AddressBytes) != 1)
		{
			return MakeErrorResult<UAsyncFunctionResultVoid>(FString::Printf(TEXT("Could not resolve URL host '%s'."), *Host));
		}
		if (UE::FileSystemToolset::Private::IsBlockedAddressBytes(MakeArrayView(AddressBytes, bIPv6 ? 16 : 4)))
		{
			return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("URL host resolves to a blocked address."));
		}
		TSharedPtr<UE::FileSystemToolset::Private::FTrackedAsyncWork, ESPMode::ThreadSafe> Work = UE::FileSystemToolset::Private::BeginTrackedAsyncWork();
		if (!Work.IsValid() || !UE::FileSystemToolset::Private::bDownloadHttpClientInitialized.load())
		{
			return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("File system work is shutting down."));
		}
		UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
		TSharedRef<TStrongObjectPtr<UAsyncFunctionResultVoid>, ESPMode::ThreadSafe> StrongResult = MakeShared<TStrongObjectPtr<UAsyncFunctionResultVoid>, ESPMode::ThreadSafe>(Result);
		UE::FileSystemToolset::Private::FDownloadOperation::Start(Url, FullPath, bOverwrite, StrongResult, Work.ToSharedRef());
		return Result;
	}

	// The resolver callback must dispatch to the game thread before touching UObject or HTTP state.
	TSharedPtr<UE::FileSystemToolset::Private::FTrackedAsyncWork, ESPMode::ThreadSafe> Work = UE::FileSystemToolset::Private::BeginTrackedAsyncWork();
	if (!Work.IsValid())
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("File system work is shutting down."));
	}
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	TSharedRef<TStrongObjectPtr<UAsyncFunctionResultVoid>, ESPMode::ThreadSafe> StrongResult = MakeShared<TStrongObjectPtr<UAsyncFunctionResultVoid>, ESPMode::ThreadSafe>(Result);
	TSharedRef<std::atomic<bool>, ESPMode::ThreadSafe> CompletionClaimed = MakeShared<std::atomic<bool>, ESPMode::ThreadSafe>(false);
	const double AddressResolutionDeadline = FPlatformTime::Seconds() + UE::FileSystemToolset::Private::DownloadTimeoutSeconds;
	Work->SetTickerHandle(FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([CompletionClaimed, AddressResolutionDeadline, StrongResult, Work](float)
	{
		if (Work->IsCancellationRequested())
		{
			if (!CompletionClaimed->exchange(true))
			{
				(*StrongResult)->SetError(TEXT("HTTPS request was canceled."));
			}
			Work->ClearTickerHandle();
			return false;
		}
		const bool bContinuePolling = UE::FileSystemToolset::Private::PollAddressResolution(CompletionClaimed, AddressResolutionDeadline, **StrongResult);
		if (!bContinuePolling)
		{
			Work->ClearTickerHandle();
		}
		return bContinuePolling;
	}), 0.05f));
	FAsyncGetAddressInfoCallback OnAddressResolved = [Host, Url, FullPath, CompletionClaimed, bOverwrite, WeakResult = TWeakPtr<TStrongObjectPtr<UAsyncFunctionResultVoid>, ESPMode::ThreadSafe>(StrongResult), WeakWork = Work.ToWeakPtr()](FAddressInfoResult AddressInfo)
	{
		const FString ValidationError = UE::FileSystemToolset::Private::ValidateResolvedAddresses(Host, AddressInfo);
		const TSharedPtr<TStrongObjectPtr<UAsyncFunctionResultVoid>, ESPMode::ThreadSafe> PinnedResult = WeakResult.Pin();
		const TSharedPtr<UE::FileSystemToolset::Private::FTrackedAsyncWork, ESPMode::ThreadSafe> PinnedWork = WeakWork.Pin();
		if (!PinnedResult.IsValid() || !PinnedWork.IsValid())
		{
			return;
		}
		AsyncTask(ENamedThreads::GameThread, [Url, FullPath, CompletionClaimed, bOverwrite, StrongResult = PinnedResult, Work = PinnedWork, ValidationError]()
		{
			if (Work->IsCancellationRequested())
			{
				UE::FileSystemToolset::Private::TryCompleteDownloadResult(StrongResult.ToSharedRef(), Work.ToSharedRef(), CompletionClaimed, TEXT("HTTPS request was canceled."));
				return;
			}
			if (!UE::FileSystemToolset::Private::PollRequestCancellation(CompletionClaimed, []() {}, **StrongResult) || CompletionClaimed->exchange(true))
			{
				return;
			}
			if (!UE::FileSystemToolset::Private::bDownloadHttpClientInitialized.load())
			{
				(*StrongResult)->SetError(TEXT("File system work is shutting down."));
				return;
			}
			if (!ValidationError.IsEmpty())
			{
				(*StrongResult)->SetError(ValidationError);
				return;
			}
			UE::FileSystemToolset::Private::FDownloadOperation::Start(Url, FullPath, bOverwrite, StrongResult.ToSharedRef(), Work.ToSharedRef());
		});
	};
#if WITH_DEV_AUTOMATION_TESTS
	if (UE::FileSystemToolset::Private::DownloadAddressInfoForTesting)
	{
		OnAddressResolved(*UE::FileSystemToolset::Private::DownloadAddressInfoForTesting);
		return Result;
	}
#endif
	SocketSubsystem->GetAddressInfoAsync(MoveTemp(OnAddressResolved), *Host, nullptr, EAddressInfoFlags::AllResultsWithMapping | EAddressInfoFlags::OnlyUsableAddresses, NAME_None);
	return Result;
}
