// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "NDIMediaAPI.h"
#include "NDIMediaModule.h"
#include "Player/NDISourceSettings.h"
#include "Player/NDIStreamReceiver.h"
#include "Tests/NDIMediaTestRuntime.h"

namespace UE::NDIMedia::StreamReceiver::Tests
{
	/** Number of recv_create_v3 calls that still succeed before every later one fails. INDEX_NONE never fails. */
	int32 CreatesBeforeFailure = INDEX_NONE;

	NDIlib_recv_instance_t (*RealRecvCreate)(const NDIlib_recv_create_v3_t*) = nullptr;

	NDIlib_recv_instance_t FailingRecvCreate(const NDIlib_recv_create_v3_t* InSettings)
	{
		if (CreatesBeforeFailure == 0)
		{
			return nullptr;
		}

		if (CreatesBeforeFailure > 0)
		{
			--CreatesBeforeFailure;
		}

		return RealRecvCreate(InSettings);
	}

	/**
	 * A runtime library sharing the loaded one's function table, except that recv_create_v3 can be made to fail.
	 * Must outlive every receiver created with it.
	 */
	class FFaultInjectedLibrary
	{
	public:
		explicit FFaultInjectedLibrary(const FNDIMediaRuntimeLibrary& InLoadedLibrary)
			: Library(MakeShared<FNDIMediaRuntimeLibrary>(FString()))
			, Table(*InLoadedLibrary.Lib)
		{
			RealRecvCreate = Table.recv_create_v3;
			Table.recv_create_v3 = &FailingRecvCreate;
			Library->Lib = &Table;
		}

		~FFaultInjectedLibrary()
		{
			// The loaded library owns the runtime, so this copy must not destroy it.
			Library->Lib = nullptr;
			CreatesBeforeFailure = INDEX_NONE;
		}

		TSharedPtr<FNDIMediaRuntimeLibrary> Library;

	private:
		NDIlib_v5 Table;
	};

	FNDISourceSettings MakeSourceSettings(const TCHAR* InSourceName)
	{
		FNDISourceSettings Settings;
		Settings.SourceName = InSourceName;
		return Settings;
	}

	/** Returns the loaded runtime library, or null if the test should skip. */
	TSharedPtr<FNDIMediaRuntimeLibrary> GetLoadedLibrary(FAutomationTestBase& InTest)
	{
		TSharedPtr<FNDIMediaRuntimeLibrary> LoadedLibrary = UE::NDIMedia::Tests::GetLoadedRuntimeOrSkip(InTest);
		if (!LoadedLibrary)
		{
			return nullptr;
		}

		// Constructing the injected library from an empty path is what keeps it from loading a second runtime.
		InTest.AddExpectedMessage(TEXT("Specified Path is empty"), ELogVerbosity::Warning);
		return LoadedLibrary;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNDIStreamReceiverSwitchFailureTest, "System.Plugins.NDIMedia.StreamReceiver.SwitchFailure", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNDIStreamReceiverSwitchFailureTest::RunTest(const FString& Parameters)
{
	using namespace UE::NDIMedia::StreamReceiver::Tests;

	const TSharedPtr<FNDIMediaRuntimeLibrary> LoadedLibrary = GetLoadedLibrary(*this);
	if (!LoadedLibrary)
	{
		return true;
	}

	const FFaultInjectedLibrary InjectedLibrary(*LoadedLibrary);
	const TSharedRef<FNDIStreamReceiver> Receiver = MakeShared<FNDIStreamReceiver>(InjectedLibrary.Library);

	// One create for the unconnected receiver, one for the connection to A, then the switch to B fails.
	CreatesBeforeFailure = 2;
	AddExpectedError(TEXT("Failed to create NDI receiver for source"));

	if (!TestTrue(TEXT("Receiver connects to A"), Receiver->Initialize(MakeSourceSettings(TEXT("UE NDIMedia Test A")), FNDIStreamReceiver::ECaptureMode::Manual)))
	{
		return false;
	}

	TestFalse(TEXT("Switching to B reports the failure"), Receiver->ChangeConnection(MakeSourceSettings(TEXT("UE NDIMedia Test B"))));
	TestEqual(TEXT("The receiver still reports A, which it is still connected to"), Receiver->GetCurrentSourceSettings().SourceName, FString(TEXT("UE NDIMedia Test A")));

	CreatesBeforeFailure = INDEX_NONE;

	TestTrue(TEXT("Retrying B succeeds once creation works"), Receiver->ChangeConnection(MakeSourceSettings(TEXT("UE NDIMedia Test B"))));
	TestEqual(TEXT("The receiver reports B after the retry"), Receiver->GetCurrentSourceSettings().SourceName, FString(TEXT("UE NDIMedia Test B")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNDIStreamReceiverInitializeFailureTest, "System.Plugins.NDIMedia.StreamReceiver.InitializeFailure", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNDIStreamReceiverInitializeFailureTest::RunTest(const FString& Parameters)
{
	using namespace UE::NDIMedia::StreamReceiver::Tests;

	const TSharedPtr<FNDIMediaRuntimeLibrary> LoadedLibrary = GetLoadedLibrary(*this);
	if (!LoadedLibrary)
	{
		return true;
	}

	const FFaultInjectedLibrary InjectedLibrary(*LoadedLibrary);
	const TSharedRef<FNDIStreamReceiver> Receiver = MakeShared<FNDIStreamReceiver>(InjectedLibrary.Library);

	// The unconnected receiver is created, then the connection to A fails.
	CreatesBeforeFailure = 1;
	AddExpectedError(TEXT("Failed to create NDI receiver for source"));

	TestFalse(TEXT("Initialize reports the failed connection"), Receiver->Initialize(MakeSourceSettings(TEXT("UE NDIMedia Test A")), FNDIStreamReceiver::ECaptureMode::Manual));
	TestTrue(TEXT("The receiver does not claim a source it never connected to"), Receiver->GetCurrentSourceSettings().SourceName.IsEmpty());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
