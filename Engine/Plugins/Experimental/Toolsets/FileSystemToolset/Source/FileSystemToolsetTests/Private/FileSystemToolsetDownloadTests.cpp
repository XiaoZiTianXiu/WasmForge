// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "FileSystemToolset.h"
#include "FileSystemToolsetUtils.h"

#include "AddressInfoTypes.h"
#include "Async/Async.h"
#include "Async/TaskGraphInterfaces.h"
#include "Containers/AnsiString.h"
#include "Containers/StringConv.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Http/HttpClient.h"
#include "IPAddress.h"
#include "Memory/MemoryView.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "SocketSubsystem.h"
#include "Tasks/Task.h"
#include "Templates/Function.h"
#include "Templates/RefCounting.h"
#include "UObject/StrongObjectPtr.h"

#include "ToolsetRegistry/ToolCallContext.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::FileSystemToolset::Tests::Download
{
	const auto TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter | EAutomationTestFlags::CriticalPriority;

	static FString MakeDestinationPath()
	{
		const FString DestinationPath = FPaths::Combine(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()), TEXT("Temp"), FString::Printf(TEXT("FileSystemToolsetDownload-%s.bin"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(DestinationPath), true);
		return DestinationPath;
	}

	class FFakeDownloadHttpResponseMonitor final : public UE::IHttpResponseMonitor, public FRefCountedObject
	{
	public:
		virtual void Cancel() override {}
		virtual void Wait() const override {}
		virtual bool Poll() const override { return true; }
		virtual void AddRef() const override { FRefCountedObject::AddRef(); }
		virtual void Release() const override { FRefCountedObject::Release(); }
	};

	class FFakeDownloadHttpResponse final : public UE::IHttpResponse
	{
	public:
		FFakeDownloadHttpResponse(const FAnsiString& InUrl, UE::EHttpMethod InMethod) : Url(InUrl), Method(InMethod), Monitor(new FFakeDownloadHttpResponseMonitor) {}
		virtual TRefCountPtr<UE::IHttpResponseMonitor> GetMonitor() override { return Monitor; }
		virtual void Cancel() override {}
		virtual void Wait() const override {}
		virtual bool Poll() const override { return true; }
		virtual FAnsiStringView GetUri() const override { return Url; }
		virtual UE::EHttpMethod GetMethod() const override { return Method; }
		virtual int32 GetStatusCode() const override { return 200; }
		virtual UE::EHttpErrorCode GetErrorCode() const override { return UE::EHttpErrorCode::None; }
		virtual FAnsiStringView GetError() const override { return {}; }
		virtual const UE::FHttpResponseStats& GetStats() const override { return Stats; }
		virtual TConstArrayView<FAnsiStringView> GetAllHeaders() const override { return {}; }

	protected:
		virtual void Destroy() override { delete this; }

	private:
		FAnsiString Url;
		UE::EHttpMethod Method;
		TRefCountPtr<UE::IHttpResponseMonitor> Monitor;
		UE::FHttpResponseStats Stats;
	};

	class FFakeDownloadHttpClient;

	class FFakeDownloadHttpRequest final : public UE::IHttpRequest
	{
	public:
		FFakeDownloadHttpRequest(FFakeDownloadHttpClient& InClient, const TArray<uint8>& InResponseBytes) : Client(InClient), ResponseBytes(InResponseBytes) {}
		virtual void Reset() override {}
		virtual void SetUri(FAnsiStringView InUrl) override { Url = FAnsiString(InUrl); }
		virtual void SetUnixSocketPath(FAnsiStringView SocketPath) override {}
		virtual void SetMethod(UE::EHttpMethod InMethod) override { Method = InMethod; }
		virtual void SetBody(const FCompositeBuffer& Body) override {}
		virtual void AddHeader(FAnsiStringView Name, FAnsiStringView Value) override {}
		virtual void Send(TNotNull<UE::IHttpReceiver*> Receiver, UE::THttpUniquePtr<UE::IHttpResponse>& OutResponse) override { SendAsync(Receiver, OutResponse); }
		virtual void SendAsync(TNotNull<UE::IHttpReceiver*> Receiver, UE::THttpUniquePtr<UE::IHttpResponse>& OutResponse) override;

	protected:
		virtual void Destroy() override { delete this; }

	private:
		FFakeDownloadHttpClient& Client;
		TArray<uint8> ResponseBytes;
		FAnsiString Url;
		UE::EHttpMethod Method = UE::EHttpMethod::Get;
	};

	class FFakeDownloadHttpClient final : public UE::IHttpClient
	{
	public:
		explicit FFakeDownloadHttpClient(const TArray<uint8>& InResponseBytes) : ResponseBytes(InResponseBytes) {}
		virtual ~FFakeDownloadHttpClient() override = default;
		virtual UE::THttpUniquePtr<UE::IHttpRequest> TryCreateRequest(const UE::FHttpRequestParams& Params) override { return UE::THttpUniquePtr<UE::IHttpRequest>(new FFakeDownloadHttpRequest(*this, ResponseBytes)); }

		bool bRequestSent = false;
		FString RequestedUrl;
		UE::EHttpMethod RequestedMethod = UE::EHttpMethod::Get;

	protected:
		virtual void Destroy() override { delete this; }

	private:
		TArray<uint8> ResponseBytes;
	};

	void FFakeDownloadHttpRequest::SendAsync(TNotNull<UE::IHttpReceiver*> Receiver, UE::THttpUniquePtr<UE::IHttpResponse>& OutResponse)
	{
		const FUTF8ToTCHAR ConvertedUrl(*Url, Url.Len());
		Client.bRequestSent = true;
		Client.RequestedUrl = FString::ConstructFromPtrSize(ConvertedUrl.Get(), ConvertedUrl.Length());
		Client.RequestedMethod = Method;
		OutResponse = UE::THttpUniquePtr<UE::IHttpResponse>(new FFakeDownloadHttpResponse(Url, Method));
		TNotNull<UE::IHttpReceiver*> CurrentReceiver = Receiver->OnCreate(*OutResponse);
		CurrentReceiver = CurrentReceiver->OnHeaders(*OutResponse);
		FMemoryView ResponseBody = MakeMemoryView(ResponseBytes);
		CurrentReceiver = CurrentReceiver->OnBody(*OutResponse, ResponseBody);
		CurrentReceiver->OnComplete(*OutResponse);
	}

	struct FDownloadSuccessState
	{
		FDownloadSuccessState(FAutomationTestBase* InTest, UAsyncFunctionResultVoid* InResult, const FString& InDestinationPath, const TArray<uint8>& InExpectedBytes) : Test(InTest), Result(InResult), DestinationPath(InDestinationPath), ExpectedBytes(InExpectedBytes), Deadline(FPlatformTime::Seconds() + 5.0) {}
		FAutomationTestBase* Test;
		TStrongObjectPtr<UAsyncFunctionResultVoid> Result;
		FString DestinationPath;
		TArray<uint8> ExpectedBytes;
		double Deadline;
	};

	using FDownloadSuccessStateRef = TSharedRef<FDownloadSuccessState>;

	struct FDownloadHostCase
	{
		const TCHAR* Name;
		const TCHAR* Url;
		TArray<uint8> Address;
		const TCHAR* ExpectedError;
		bool bNumericHost;
	};

	const TArray<FDownloadHostCase> DownloadHostCases = {
		{ TEXT("Hostname"), TEXT("https://download.example/download"), { 100, 64, 1, 2 }, TEXT(""), false },
		{ TEXT("IPv4"), TEXT("https://8.8.8.8/download"), { 8, 8, 8, 8 }, TEXT(""), true },
		{ TEXT("IPv6"), TEXT("https://[2001:4860:4860::8888]/download"), { 0x20, 0x01, 0x48, 0x60, 0x48, 0x60, 0, 0, 0, 0, 0, 0, 0, 0, 0x88, 0x88 }, TEXT(""), true },
		{ TEXT("MappedSharedIPv4"), TEXT("https://[::ffff:100.64.1.2]/download"), { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 100, 64, 1, 2 }, TEXT(""), true },
		{ TEXT("LoopbackIPv4"), TEXT("https://127.0.0.1/download"), { 127, 0, 0, 1 }, TEXT("URL host resolves to a blocked address."), true },
		{ TEXT("LoopbackIPv6"), TEXT("https://[::1]/download"), { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 }, TEXT("URL host resolves to a blocked address."), true },
		{ TEXT("MappedLoopbackIPv4"), TEXT("https://[::ffff:127.0.0.1]/download"), { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 127, 0, 0, 1 }, TEXT("URL host resolves to a blocked address."), true },
		{ TEXT("PrivateHostname"), TEXT("https://internal.example/download"), { 10, 0, 0, 1 }, TEXT("URL host resolves to a blocked address."), false },
		{ TEXT("UnresolvedHostname"), TEXT("https://missing.example/download"), {}, TEXT("Could not resolve URL host 'missing.example'."), false },
		{ TEXT("MalformedNumericHost"), TEXT("https://999.999.999.999/download"), {}, TEXT("Could not resolve URL host '999.999.999.999'."), true },
		{ TEXT("MalformedIPv6"), TEXT("https://[2001:::1]/download"), {}, TEXT("Could not resolve URL host '2001:::1'."), true },
	};
}

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FVerifyFileSystemToolsetDownloadSuccess, UE::FileSystemToolset::Tests::Download::FDownloadSuccessStateRef, State);

bool FVerifyFileSystemToolsetDownloadSuccess::Update()
{
	if (!State->Result->bIsComplete && FPlatformTime::Seconds() < State->Deadline)
	{
		return false;
	}
	State->Test->TestTrue(TEXT("Download completed"), State->Result->bIsComplete);
	State->Test->TestTrue(TEXT("Download succeeded"), State->Result->Error.IsEmpty());
	TArray<uint8> ActualBytes;
	State->Test->TestTrue(TEXT("Destination read"), FFileHelper::LoadFileToArray(ActualBytes, *State->DestinationPath));
	State->Test->TestTrue(TEXT("Destination contents"), ActualBytes == State->ExpectedBytes);
	IFileManager::Get().Delete(*State->DestinationPath);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFileSystemToolsetDownloadUrlResponseLimitTest, "AIAssistant.Toolsets.FileSystemToolset.DownloadUrl.LimitsResponseSize", UE::FileSystemToolset::Tests::Download::TestFlags)

bool FFileSystemToolsetDownloadUrlResponseLimitTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("Response limit is 1 GiB"), UE::FileSystemToolset::Private::MaximumDownloadResponseBytes, 1024 * 1024 * 1024);
	TestFalse(TEXT("Missing response length accepted"), UE::FileSystemToolset::Private::ExceedsDeclaredDownloadResponseLimit(MAX_uint64));
	TestFalse(TEXT("Exact declared response limit accepted"), UE::FileSystemToolset::Private::ExceedsDeclaredDownloadResponseLimit(UE::FileSystemToolset::Private::MaximumDownloadResponseBytes));
	TestTrue(TEXT("Declared response above limit rejected"), UE::FileSystemToolset::Private::ExceedsDeclaredDownloadResponseLimit(UE::FileSystemToolset::Private::MaximumDownloadResponseBytes + 1));
	TestFalse(TEXT("Exact response limit accepted"), UE::FileSystemToolset::Private::ExceedsDownloadResponseLimit(0, UE::FileSystemToolset::Private::MaximumDownloadResponseBytes));
	TestTrue(TEXT("Response above limit rejected"), UE::FileSystemToolset::Private::ExceedsDownloadResponseLimit(0, UE::FileSystemToolset::Private::MaximumDownloadResponseBytes + 1));
	TestFalse(TEXT("Accumulated response at limit accepted"), UE::FileSystemToolset::Private::ExceedsDownloadResponseLimit(UE::FileSystemToolset::Private::MaximumDownloadResponseBytes - 1, 1));
	TestTrue(TEXT("Accumulated response above limit rejected"), UE::FileSystemToolset::Private::ExceedsDownloadResponseLimit(UE::FileSystemToolset::Private::MaximumDownloadResponseBytes, 1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFileSystemToolsetDownloadUrlSchemeTest, "AIAssistant.Toolsets.FileSystemToolset.DownloadUrl.RejectsHttpUrl", UE::FileSystemToolset::Tests::Download::TestFlags)

bool FFileSystemToolsetDownloadUrlSchemeTest::RunTest(const FString& Parameters)
{
	const UAsyncFunctionResultVoid* Result = UFileSystemToolset::DownloadUrl(TEXT("http://example.com/"), UE::FileSystemToolset::Tests::Download::MakeDestinationPath(), false);
	TestTrue(TEXT("Result is complete"), Result->bIsComplete);
	TestEqual(TEXT("Error"), Result->Error, FString(TEXT("URL must use HTTPS.")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFileSystemToolsetDownloadUrlLocalhostTest, "AIAssistant.Toolsets.FileSystemToolset.DownloadUrl.RejectsLocalhost", UE::FileSystemToolset::Tests::Download::TestFlags)

bool FFileSystemToolsetDownloadUrlLocalhostTest::RunTest(const FString& Parameters)
{
	const UAsyncFunctionResultVoid* Result = UFileSystemToolset::DownloadUrl(TEXT("https://localhost/"), UE::FileSystemToolset::Tests::Download::MakeDestinationPath(), false);
	TestTrue(TEXT("Result is complete"), Result->bIsComplete);
	TestEqual(TEXT("Error"), Result->Error, FString(TEXT("URL host resolves to a blocked address.")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFileSystemToolsetDownloadUrlExistingDestinationTest, "AIAssistant.Toolsets.FileSystemToolset.DownloadUrl.RequiresOverwriteIntent", UE::FileSystemToolset::Tests::Download::TestFlags)

bool FFileSystemToolsetDownloadUrlExistingDestinationTest::RunTest(const FString& Parameters)
{
	const FString DestinationPath = UE::FileSystemToolset::Tests::Download::MakeDestinationPath();
	TestTrue(TEXT("Destination written"), FFileHelper::SaveStringToFile(TEXT("original"), *DestinationPath));
	const UAsyncFunctionResultVoid* Result = UFileSystemToolset::DownloadUrl(TEXT("https://8.8.8.8/download"), DestinationPath, false);
	TestTrue(TEXT("Overwrite rejected"), Result->Error.Contains(TEXT("Set bOverwrite to true"), ESearchCase::CaseSensitive));
	IFileManager::Get().Delete(*DestinationPath);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFileSystemToolsetDownloadUrlIPv4ClassificationTest, "AIAssistant.Toolsets.FileSystemToolset.DownloadUrl.ClassifiesIPv4Addresses", UE::FileSystemToolset::Tests::Download::TestFlags)

bool FFileSystemToolsetDownloadUrlIPv4ClassificationTest::RunTest(const FString& Parameters)
{
	struct FAddressCase
	{
		const TCHAR* Description;
		TArray<uint8> Address;
		bool bExpectedBlocked;
	};
	const TArray<FAddressCase> AddressCases = {
		{ TEXT("Zero network first address"), { 0, 0, 0, 0 }, true },
		{ TEXT("Zero network last address"), { 0, 255, 255, 255 }, true },
		{ TEXT("Zero network upper neighbor"), { 1, 0, 0, 0 }, false },
		{ TEXT("Private 10 lower neighbor"), { 9, 255, 255, 255 }, false },
		{ TEXT("Private 10 first address"), { 10, 0, 0, 0 }, true },
		{ TEXT("Private 10 last address"), { 10, 255, 255, 255 }, true },
		{ TEXT("Private 10 upper neighbor"), { 11, 0, 0, 0 }, false },
		{ TEXT("Loopback lower neighbor"), { 126, 255, 255, 255 }, false },
		{ TEXT("Loopback first address"), { 127, 0, 0, 0 }, true },
		{ TEXT("Loopback last address"), { 127, 255, 255, 255 }, true },
		{ TEXT("Loopback upper neighbor"), { 128, 0, 0, 0 }, false },
		{ TEXT("Shared lower neighbor"), { 100, 63, 255, 255 }, false },
		{ TEXT("Shared first address"), { 100, 64, 0, 0 }, false },
		{ TEXT("Shared interior address"), { 100, 64, 1, 2 }, false },
		{ TEXT("Shared last address"), { 100, 127, 255, 255 }, false },
		{ TEXT("Shared upper neighbor"), { 100, 128, 0, 0 }, false },
		{ TEXT("Link-local lower neighbor"), { 169, 253, 255, 255 }, false },
		{ TEXT("Link-local first address"), { 169, 254, 0, 0 }, true },
		{ TEXT("Link-local last address"), { 169, 254, 255, 255 }, true },
		{ TEXT("Link-local upper neighbor"), { 169, 255, 0, 0 }, false },
		{ TEXT("Private 172 lower neighbor"), { 172, 15, 255, 255 }, false },
		{ TEXT("Private 172 first address"), { 172, 16, 0, 0 }, true },
		{ TEXT("Private 172 last address"), { 172, 31, 255, 255 }, true },
		{ TEXT("Private 172 upper neighbor"), { 172, 32, 0, 0 }, false },
		{ TEXT("Private 192 lower neighbor"), { 192, 167, 255, 255 }, false },
		{ TEXT("Private 192 first address"), { 192, 168, 0, 0 }, true },
		{ TEXT("Private 192 last address"), { 192, 168, 255, 255 }, true },
		{ TEXT("Private 192 upper neighbor"), { 192, 169, 0, 0 }, false },
		{ TEXT("Special-use lower neighbor"), { 223, 255, 255, 255 }, false },
		{ TEXT("Special-use first address"), { 224, 0, 0, 0 }, true },
		{ TEXT("Special-use last address"), { 255, 255, 255, 255 }, true },
	};
	for (const FAddressCase& AddressCase : AddressCases)
	{
		TestEqual(AddressCase.Description, UE::FileSystemToolset::Private::IsBlockedAddressBytes(AddressCase.Address), AddressCase.bExpectedBlocked);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFileSystemToolsetDownloadUrlIPv6ClassificationTest, "AIAssistant.Toolsets.FileSystemToolset.DownloadUrl.ClassifiesIPv6Addresses", UE::FileSystemToolset::Tests::Download::TestFlags)

bool FFileSystemToolsetDownloadUrlIPv6ClassificationTest::RunTest(const FString& Parameters)
{
	TestFalse(TEXT("Public IPv6 address"), UE::FileSystemToolset::Private::IsBlockedAddressBytes(TArray<uint8>{0x20, 0x01, 0x48, 0x60, 0x48, 0x60, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x88, 0x88}));
	TestTrue(TEXT("Site-local IPv6 address"), UE::FileSystemToolset::Private::IsBlockedAddressBytes(TArray<uint8>{0xfe, 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01}));
	TestTrue(TEXT("IPv4-compatible address"), UE::FileSystemToolset::Private::IsBlockedAddressBytes(TArray<uint8>{0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc0, 0x00, 0x02, 0x01}));
	TestTrue(TEXT("IPv4-translated address"), UE::FileSystemToolset::Private::IsBlockedAddressBytes(TArray<uint8>{0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0xff, 0x00, 0x00, 0xc0, 0x00, 0x02, 0x01}));
	TestTrue(TEXT("NAT64 address"), UE::FileSystemToolset::Private::IsBlockedAddressBytes(TArray<uint8>{0x00, 0x64, 0xff, 0x9b, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc0, 0x00, 0x02, 0x01}));
	TestTrue(TEXT("6to4 address"), UE::FileSystemToolset::Private::IsBlockedAddressBytes(TArray<uint8>{0x20, 0x02, 0xc0, 0x00, 0x02, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01}));
	TestFalse(TEXT("Public IPv4-mapped address"), UE::FileSystemToolset::Private::IsBlockedAddressBytes(TArray<uint8>{0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0xff, 0x08, 0x08, 0x08, 0x08}));
	TestFalse(TEXT("Shared IPv4-mapped address"), UE::FileSystemToolset::Private::IsBlockedAddressBytes(TArray<uint8>{0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0xff, 100, 64, 1, 2}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFileSystemToolsetDownloadUrlRedirectConfigurationTest, "AIAssistant.Toolsets.FileSystemToolset.DownloadUrl.DoesNotFollowRedirects", UE::FileSystemToolset::Tests::Download::TestFlags)

bool FFileSystemToolsetDownloadUrlRedirectConfigurationTest::RunTest(const FString& Parameters)
{
	TestFalse(TEXT("Redirects followed"), UE::FileSystemToolset::Private::MakeDownloadHttpClientParams().bFollowRedirects);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFileSystemToolsetDownloadUrlCancellationTest, "AIAssistant.Toolsets.FileSystemToolset.DownloadUrl.CancelsRequest", UE::FileSystemToolset::Tests::Download::TestFlags)

bool FFileSystemToolsetDownloadUrlCancellationTest::RunTest(const FString& Parameters)
{
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	UE::ToolsetRegistry::FToolCancellationSource CancellationSource = MakeShared<UE::Tasks::FCancellationToken>();
	UE::ToolsetRegistry::FToolCallContext Context;
	Context.CancellationToken = CancellationSource;
	Result->SetToolCallContext(Context);
	CancellationSource->Cancel();
	bool bCancelRequestCalled = false;
	TSharedRef<std::atomic<bool>, ESPMode::ThreadSafe> CompletionClaimed = MakeShared<std::atomic<bool>, ESPMode::ThreadSafe>(false);
	TestFalse(TEXT("Cancellation stops polling"), UE::FileSystemToolset::Private::PollRequestCancellation(CompletionClaimed, [&bCancelRequestCalled]() { bCancelRequestCalled = true; }, *Result));
	TestTrue(TEXT("HTTP request canceled"), bCancelRequestCalled);
	TestTrue(TEXT("Completion claimed"), CompletionClaimed->load());
	TestEqual(TEXT("Download error"), Result->Error, FString(TEXT("HTTPS request was canceled.")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFileSystemToolsetDownloadUrlCancellationBeforeReplacementTest, "AIAssistant.Toolsets.FileSystemToolset.DownloadUrl.CancellationWinsBeforeReplacement", UE::FileSystemToolset::Tests::Download::TestFlags)

bool FFileSystemToolsetDownloadUrlCancellationBeforeReplacementTest::RunTest(const FString& Parameters)
{
	const FString DestinationPath = UE::FileSystemToolset::Tests::Download::MakeDestinationPath();
	TestTrue(TEXT("Original destination written"), FFileHelper::SaveStringToFile(TEXT("original"), *DestinationPath));
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	UE::ToolsetRegistry::FToolCancellationSource CancellationSource = MakeShared<UE::Tasks::FCancellationToken>();
	UE::ToolsetRegistry::FToolCallContext Context;
	Context.CancellationToken = CancellationSource;
	Result->SetToolCallContext(Context);
	CancellationSource->Cancel();
	TSharedRef<std::atomic<bool>, ESPMode::ThreadSafe> CompletionClaimed = MakeShared<std::atomic<bool>, ESPMode::ThreadSafe>(false);
	TestFalse(TEXT("Cancellation stops polling"), UE::FileSystemToolset::Private::PollRequestCancellation(CompletionClaimed, []() {}, *Result));
	bool bWriteClaimedCompletion = false;
	const FString WriteError = UE::FileSystemToolset::Private::WriteDownloadFile(DestinationPath, TArray<uint8>{'n', 'e', 'w'}, true, CompletionClaimed, bWriteClaimedCompletion);
	TestTrue(TEXT("Write skipped without error"), WriteError.IsEmpty());
	TestFalse(TEXT("Write did not claim completion"), bWriteClaimedCompletion);
	FString Contents;
	TestTrue(TEXT("Destination read"), FFileHelper::LoadFileToString(Contents, *DestinationPath));
	TestEqual(TEXT("Destination unchanged"), Contents, FString(TEXT("original")));
	IFileManager::Get().Delete(*DestinationPath);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFileSystemToolsetDownloadUrlSuccessfulWriteTest, "AIAssistant.Toolsets.FileSystemToolset.DownloadUrl.WritesSuccessfulDownload", UE::FileSystemToolset::Tests::Download::TestFlags)

bool FFileSystemToolsetDownloadUrlSuccessfulWriteTest::RunTest(const FString& Parameters)
{
	const FString DestinationPath = UE::FileSystemToolset::Tests::Download::MakeDestinationPath();
	TSharedRef<std::atomic<bool>, ESPMode::ThreadSafe> CompletionClaimed = MakeShared<std::atomic<bool>, ESPMode::ThreadSafe>(false);
	bool bWriteClaimedCompletion = false;
	const TArray<uint8> ExpectedBytes = { 'd', 'a', 't', 'a' };
	const FString WriteError = Async(EAsyncExecution::ThreadPool, [DestinationPath, CompletionClaimed, ContentBytes = ExpectedBytes, &bWriteClaimedCompletion]() mutable
	{
		return UE::FileSystemToolset::Private::WriteDownloadFile(DestinationPath, MoveTemp(ContentBytes), false, CompletionClaimed, bWriteClaimedCompletion);
	}).Get();
	TestTrue(TEXT("Write succeeded"), WriteError.IsEmpty());
	TestTrue(TEXT("Write claimed completion"), bWriteClaimedCompletion);
	TArray<uint8> ActualBytes;
	TestTrue(TEXT("Destination read"), FFileHelper::LoadFileToArray(ActualBytes, *DestinationPath));
	TestTrue(TEXT("Destination contents"), ActualBytes == ExpectedBytes);
	IFileManager::Get().Delete(*DestinationPath);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFileSystemToolsetDownloadUrlCancellationAfterReplacementClaimTest, "AIAssistant.Toolsets.FileSystemToolset.DownloadUrl.ReplacementWinsBeforeCancellation", UE::FileSystemToolset::Tests::Download::TestFlags)

bool FFileSystemToolsetDownloadUrlCancellationAfterReplacementClaimTest::RunTest(const FString& Parameters)
{
	const FString DestinationPath = UE::FileSystemToolset::Tests::Download::MakeDestinationPath();
	TestTrue(TEXT("Original destination written"), FFileHelper::SaveStringToFile(TEXT("original"), *DestinationPath));
	TSharedRef<std::atomic<bool>, ESPMode::ThreadSafe> CompletionClaimed = MakeShared<std::atomic<bool>, ESPMode::ThreadSafe>(false);
	bool bWriteClaimedCompletion = false;
	const FString WriteError = Async(EAsyncExecution::ThreadPool, [DestinationPath, CompletionClaimed, &bWriteClaimedCompletion]()
	{
		return UE::FileSystemToolset::Private::WriteDownloadFile(DestinationPath, TArray<uint8>{'n', 'e', 'w'}, true, CompletionClaimed, bWriteClaimedCompletion);
	}).Get();
	TestTrue(TEXT("Replacement succeeded"), WriteError.IsEmpty());
	TestTrue(TEXT("Write claimed completion"), bWriteClaimedCompletion);
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	UE::ToolsetRegistry::FToolCancellationSource CancellationSource = MakeShared<UE::Tasks::FCancellationToken>();
	UE::ToolsetRegistry::FToolCallContext Context;
	Context.CancellationToken = CancellationSource;
	Result->SetToolCallContext(Context);
	UE::FileSystemToolset::Private::QueueDownloadResultForTesting(*Result, WriteError);
	CancellationSource->Cancel();
	FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
	TestTrue(TEXT("Queued write result completed"), Result->bIsComplete);
	TestTrue(TEXT("Queued write result stayed successful"), Result->Error.IsEmpty());
	TArray<uint8> Contents;
	TestTrue(TEXT("Destination read"), FFileHelper::LoadFileToArray(Contents, *DestinationPath));
	TestEqual(TEXT("Destination byte count"), Contents.Num(), 3);
	if (Contents.Num() == 3)
	{
		TestEqual(TEXT("First destination byte"), Contents[0], static_cast<uint8>('n'));
		TestEqual(TEXT("Second destination byte"), Contents[1], static_cast<uint8>('e'));
		TestEqual(TEXT("Third destination byte"), Contents[2], static_cast<uint8>('w'));
	}
	IFileManager::Get().Delete(*DestinationPath);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFileSystemToolsetDownloadUrlDnsTimeoutTest, "AIAssistant.Toolsets.FileSystemToolset.DownloadUrl.TimesOutDnsResolution", UE::FileSystemToolset::Tests::Download::TestFlags)

bool FFileSystemToolsetDownloadUrlDnsTimeoutTest::RunTest(const FString& Parameters)
{
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	TSharedRef<std::atomic<bool>, ESPMode::ThreadSafe> CompletionClaimed = MakeShared<std::atomic<bool>, ESPMode::ThreadSafe>(false);
	TestFalse(TEXT("Timeout stops polling"), UE::FileSystemToolset::Private::PollAddressResolution(CompletionClaimed, FPlatformTime::Seconds() - 1.0, *Result));
	TestTrue(TEXT("Completion claimed"), CompletionClaimed->load());
	TestEqual(TEXT("Download error"), Result->Error, FString(TEXT("HTTPS host resolution timed out.")));
	return true;
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FFileSystemToolsetDownloadUrlAddressResolutionTest, "AIAssistant.Toolsets.FileSystemToolset.DownloadUrl.AddressResolution", UE::FileSystemToolset::Tests::Download::TestFlags)

void FFileSystemToolsetDownloadUrlAddressResolutionTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	for (const UE::FileSystemToolset::Tests::Download::FDownloadHostCase& HostCase : UE::FileSystemToolset::Tests::Download::DownloadHostCases)
	{
		OutBeautifiedNames.Add(HostCase.Name);
		OutTestCommands.Add(HostCase.Name);
	}
}

bool FFileSystemToolsetDownloadUrlAddressResolutionTest::RunTest(const FString& Parameters)
{
	const UE::FileSystemToolset::Tests::Download::FDownloadHostCase* HostCase = UE::FileSystemToolset::Tests::Download::DownloadHostCases.FindByPredicate(
		[&Parameters](const UE::FileSystemToolset::Tests::Download::FDownloadHostCase& Candidate)
		{
			return Parameters == Candidate.Name;
		});
	if (!TestNotNull(TEXT("Known host case"), HostCase))
	{
		return false;
	}
	ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	if (!TestNotNull(TEXT("Socket subsystem"), SocketSubsystem))
	{
		return false;
	}
	FAddressInfoResult AddressInfo(TEXT("test"), TEXT(""));
	if (!HostCase->bNumericHost && !HostCase->Address.IsEmpty())
	{
		TSharedRef<FInternetAddr> Address = SocketSubsystem->CreateInternetAddr();
		Address->SetRawIp(HostCase->Address);
		AddressInfo.Results.Emplace(Address, 0, Address->GetProtocolType(), ESocketType::SOCKTYPE_Streaming);
		AddressInfo.ReturnCode = SE_NO_ERROR;
	}
	else
	{
		AddressInfo.ReturnCode = SE_HOST_NOT_FOUND;
	}

	const TArray<uint8> ExpectedBytes = { 'd', 'a', 't', 'a' };
	UE::FileSystemToolset::Tests::Download::FFakeDownloadHttpClient HttpClient(ExpectedBytes);
	UE::FileSystemToolset::Private::SetDownloadHttpClientForTesting(&HttpClient);
	UE::FileSystemToolset::Private::SetDownloadAddressInfoForTesting(&AddressInfo);
	ON_SCOPE_EXIT
	{
		UE::FileSystemToolset::Private::SetDownloadAddressInfoForTesting(nullptr);
		UE::FileSystemToolset::Private::SetDownloadHttpClientForTesting(nullptr);
	};
	const FString DestinationPath = UE::FileSystemToolset::Tests::Download::MakeDestinationPath();
	TStrongObjectPtr<UAsyncFunctionResultVoid> Result;
	{
#if PLATFORM_WINDOWS
		// A non-numeric hostname must not translate an unrelated prior Win32/Winsock error.
		const uint32 PreviousError = FPlatformMisc::GetLastError();
		ON_SCOPE_EXIT
		{
			FPlatformMisc::SetLastError(PreviousError);
		};
		FPlatformMisc::SetLastError(3);
#endif
		Result.Reset(UFileSystemToolset::DownloadUrl(HostCase->Url, DestinationPath, false));
	}
	if (HostCase->bNumericHost)
	{
		if (HostCase->ExpectedError[0] != 0)
		{
			TestTrue(TEXT("Numeric address rejected before returning"), Result->bIsComplete);
			TestEqual(TEXT("Immediate resolution error"), Result->Error, FString(HostCase->ExpectedError));
			TestFalse(TEXT("HTTP request not sent"), HttpClient.bRequestSent);
		}
		else
		{
			TestTrue(TEXT("Numeric address starts HTTP before returning"), HttpClient.bRequestSent);
		}
	}
	// Hostname resolution posts request creation to the game thread, even in these network-free tests.
	FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
	if (HostCase->ExpectedError[0] != 0)
	{
		TestTrue(TEXT("Result completed"), Result->bIsComplete);
		TestEqual(TEXT("Resolution error"), Result->Error, FString(HostCase->ExpectedError));
		TestFalse(TEXT("HTTP request not sent"), HttpClient.bRequestSent);
		TestFalse(TEXT("Destination not created"), IFileManager::Get().FileExists(*DestinationPath));
		return true;
	}
	TestTrue(TEXT("HTTP request sent"), HttpClient.bRequestSent);
	TestEqual(TEXT("Request URL"), HttpClient.RequestedUrl, FString(HostCase->Url));
	TestEqual(TEXT("Request method"), HttpClient.RequestedMethod, UE::EHttpMethod::Get);
	ADD_LATENT_AUTOMATION_COMMAND(FVerifyFileSystemToolsetDownloadSuccess(MakeShared<UE::FileSystemToolset::Tests::Download::FDownloadSuccessState>(this, Result.Get(), DestinationPath, ExpectedBytes)));
	return true;
}

#endif
