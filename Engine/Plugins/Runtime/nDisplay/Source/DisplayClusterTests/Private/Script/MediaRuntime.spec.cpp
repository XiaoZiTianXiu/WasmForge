// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterEnums.h"
#include "DisplayClusterMediaSubsystem.h"
#include "DisplayClusterScriptTestUtils.h"
#include "Engine/Engine.h"
#include "IDisplayCluster.h"
#include "IDisplayClusterMediaDevices.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FMediaRuntimeScriptSpec, "DisplayCluster.Script.MediaRuntime", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	UDisplayClusterMediaSubsystem* Subsystem = nullptr;

	/** Whether this process is an nDisplay cluster node; the editor-mode expectations don't hold there. */
	bool IsClusterSession() const;

	/** Calls Stop/StartMediaDevice and checks that it raises with a message containing ExpectedText, adding no transaction. */
	void ExpectDeviceRequestRaises(FName FunctionName, const FString& MediaId, const FString& ExpectedText);

END_DEFINE_SPEC(FMediaRuntimeScriptSpec)

bool FMediaRuntimeScriptSpec::IsClusterSession() const
{
	return IDisplayCluster::IsAvailable() && IDisplayCluster::Get().GetOperationMode() == EDisplayClusterOperationMode::Cluster;
}

void FMediaRuntimeScriptSpec::ExpectDeviceRequestRaises(FName FunctionName, const FString& MediaId, const FString& ExpectedText)
{
	DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, FunctionName);
	if (Params.GetFunction() == nullptr)
	{
		AddError(FString::Printf(TEXT("%s is not a UFunction of UDisplayClusterMediaSubsystem"), *FunctionName.ToString()));
		return;
	}

	Params.Set<FString>(TEXT("MediaId"), MediaId);

	const int32 NumTransactionsBefore = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();

	FString Error;
	const bool bRaised = DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error);
	TestTrue(FString::Printf(TEXT("%s raises"), *FunctionName.ToString()), bRaised);
	TestTrue(FString::Printf(TEXT("%s's error '%s' contains '%s'"), *FunctionName.ToString(), *Error, *ExpectedText), Error.Contains(ExpectedText));
	TestEqual(FString::Printf(TEXT("%s adds no transaction"), *FunctionName.ToString()), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactionsBefore);
}

void FMediaRuntimeScriptSpec::Define()
{
	BeforeEach([this]()
	{
		Subsystem = GEngine ? GEngine->GetEngineSubsystem<UDisplayClusterMediaSubsystem>() : nullptr;
		if (Subsystem == nullptr)
		{
			AddError(TEXT("The nDisplay media engine subsystem doesn't exist"));
		}
	});

	AfterEach([this]()
	{
		Subsystem = nullptr;
	});

	Describe("Outside a cluster session", [this]()
	{
		It("lists no media devices", [this]()
		{
			if (Subsystem == nullptr)
			{
				return;
			}

			if (IsClusterSession())
			{
				AddWarning(TEXT("Running in an nDisplay cluster session; skipped the editor-mode check"));
				return;
			}

			DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, TEXT("GetMediaDevices"));
			FString Error;
			TestFalse(TEXT("GetMediaDevices doesn't raise"), DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error));
			TestTrue(TEXT("No error message"), Error.IsEmpty());

			const TArray<FDisplayClusterMediaDeviceInfo>* Devices = Params.Find<TArray<FDisplayClusterMediaDeviceInfo>>(TEXT("ReturnValue"));
			if (Devices == nullptr)
			{
				AddError(TEXT("GetMediaDevices has no return value"));
				return;
			}

			TestEqual(TEXT("GetMediaDevices is empty"), Devices->Num(), 0);
		});

		It("raises from StopMediaDevice and StartMediaDevice", [this]()
		{
			if (Subsystem == nullptr)
			{
				return;
			}

			if (IsClusterSession())
			{
				AddWarning(TEXT("Running in an nDisplay cluster session; skipped the editor-mode check"));
				return;
			}

			const FString ExpectedText = TEXT("not in an nDisplay cluster session");
			ExpectDeviceRequestRaises(TEXT("StopMediaDevice"), TEXT("Node_0_Backbuffer"), ExpectedText);
			ExpectDeviceRequestRaises(TEXT("StartMediaDevice"), TEXT("Node_0_Backbuffer"), ExpectedText);
			ExpectDeviceRequestRaises(TEXT("StopMediaDevice"), FString(), ExpectedText);
		});
	});

	Describe("IDisplayClusterMediaDevices", [this]()
	{
		It("is implemented by the loaded media module and reports unknown ids", [this]()
		{
			IDisplayClusterMediaDevices* const MediaDevices = IDisplayClusterMediaDevices::Get();
			if (MediaDevices == nullptr)
			{
				AddError(TEXT("IDisplayClusterMediaDevices::Get() is null while DisplayClusterMedia is loaded"));
				return;
			}

			const FString UnknownId = TEXT("MediaRuntimeSpec_NoSuchDevice");
			TestFalse(TEXT("An unknown id isn't a device"), MediaDevices->HasDevice(UnknownId));
			TestFalse(TEXT("An unknown id isn't a synchronized capture"), MediaDevices->IsSynchronizedCapture(UnknownId));
			TestFalse(TEXT("Stopping an unknown id reports false"), MediaDevices->SetDeviceStoppedByRequest(UnknownId, true));
			TestFalse(TEXT("Starting an unknown id reports false"), MediaDevices->SetDeviceStoppedByRequest(UnknownId, false));

			if (!IsClusterSession())
			{
				TArray<FDisplayClusterMediaDeviceInfo> Devices;
				MediaDevices->GetDevices(Devices);
				TestEqual(TEXT("No devices outside a cluster session"), Devices.Num(), 0);
			}
		});
	});

	Describe("FDisplayClusterMediaDeviceInfo", [this]()
	{
		It("defaults to a stopped full-frame device", [this]()
		{
			FDisplayClusterMediaDeviceInfo Info;
			TestTrue(TEXT("Tile is (-1,-1)"), Info.Tile == FIntPoint(-1, -1));
			TestEqual(TEXT("State is Stopped"), static_cast<int32>(Info.State), static_cast<int32>(EDisplayClusterMediaDeviceState::Stopped));
			TestTrue(TEXT("No media object"), Info.MediaObject == nullptr);
		});
	});

	Describe("Python", [this]()
	{
		It("exposes the media subsystem, its functions and types", [this]()
		{
			const FString Expression = TEXT("[n for n in ('DisplayClusterMediaSubsystem', 'DisplayClusterMediaDeviceInfo', 'DisplayClusterMediaDeviceKind', ")
				TEXT("'DisplayClusterMediaDeviceOwner', 'DisplayClusterMediaDeviceState') if not hasattr(__import__('unreal'), n)] + ")
				TEXT("[f for f in ('get_media_devices', 'stop_media_device', 'start_media_device') ")
				TEXT("if not hasattr(getattr(__import__('unreal'), 'DisplayClusterMediaSubsystem', None), f)]");

			FString Result;
			bool bPythonAvailable = false;
			const bool bSucceeded = DisplayClusterScriptTestUtils::EvaluatePython(Expression, Result, bPythonAvailable);
			if (!bPythonAvailable)
			{
				AddWarning(TEXT("Python isn't available; skipped the Python exposure check"));
				return;
			}

			if (TestTrue(TEXT("The Python check ran"), bSucceeded))
			{
				TestEqual(TEXT("Nothing is missing in Python"), Result, FString(TEXT("[]")));
			}
		});
	});
}

#endif
