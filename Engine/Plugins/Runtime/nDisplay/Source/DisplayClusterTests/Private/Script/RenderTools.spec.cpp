// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "DisplayClusterScriptTestUtils.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "EditorSubsystem.h"
#include "HAL/PlatformProperties.h"
#include "Misc/AutomationTest.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::DisplayCluster::Script::Tests
{
	/**
	 * The Fill Derived Data Cache subsystem, found by name: DisplayClusterTests doesn't depend on the
	 * DisplayClusterFillDerivedDataCache module, and the specs call script functions through reflection anyway.
	 * The worker, cancellation and one-run-at-a-time tests are in that module (DisplayCluster.Script.RenderTools.FillDerivedDataCacheWorker),
	 * and the Movie Render Queue/Graph tests in DisplayClusterMoviePipeline (DisplayCluster.Script.RenderTools.MovieRenderQueue).
	 */
	UObject* FindFillDerivedDataCacheSubsystem()
	{
		UClass* SubsystemClass = FindObject<UClass>(nullptr, TEXT("/Script/DisplayClusterFillDerivedDataCache.DisplayClusterFillDerivedDataCacheSubsystem"));
		if (SubsystemClass == nullptr || GEditor == nullptr || !SubsystemClass->IsChildOf(UEditorSubsystem::StaticClass()))
		{
			return nullptr;
		}

		return GEditor->GetEditorSubsystemBase(SubsystemClass);
	}
}

BEGIN_DEFINE_SPEC(FRenderToolsScriptSpec, "DisplayCluster.Script.RenderTools.FillDerivedDataCache", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	UObject* Subsystem = nullptr;

	/** Calls IsFillDerivedDataCacheRunning through reflection; false (with an error) if the call fails. */
	bool IsFillRunning();

END_DEFINE_SPEC(FRenderToolsScriptSpec)

bool FRenderToolsScriptSpec::IsFillRunning()
{
	DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, TEXT("IsFillDerivedDataCacheRunning"));
	FString Error;
	const bool bRaised = DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error);
	const bool* bRunning = Params.Find<bool>(TEXT("ReturnValue"));
	if (bRaised || bRunning == nullptr)
	{
		AddError(FString::Printf(TEXT("IsFillDerivedDataCacheRunning failed: %s"), *Error));
		return false;
	}

	return *bRunning;
}

void FRenderToolsScriptSpec::Define()
{
	BeforeEach([this]()
	{
		Subsystem = UE::DisplayCluster::Script::Tests::FindFillDerivedDataCacheSubsystem();
		if (Subsystem == nullptr)
		{
			AddError(TEXT("The DisplayClusterFillDerivedDataCacheSubsystem doesn't exist"));
		}
	});

	It("GetFillDerivedDataCachePlatforms lists the host platform", [this]()
	{
		if (Subsystem == nullptr)
		{
			return;
		}

		DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, TEXT("GetFillDerivedDataCachePlatforms"));
		FString Error;
		TestFalse(TEXT("GetFillDerivedDataCachePlatforms doesn't raise"), DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error));

		const TArray<FString>* Platforms = Params.Find<TArray<FString>>(TEXT("ReturnValue"));
		if (Platforms == nullptr)
		{
			AddError(TEXT("GetFillDerivedDataCachePlatforms has no return value"));
			return;
		}

		TestTrue(TEXT("At least one platform is listed"), Platforms->Num() > 0);
		TestTrue(TEXT("The host platform is listed"), Platforms->Contains(FString(ANSI_TO_TCHAR(FPlatformProperties::IniPlatformName()))));
	});

	It("FillDerivedDataCache completes with an error for an unsupported platform", [this]()
	{
		if (Subsystem == nullptr)
		{
			return;
		}

		const bool bWasRunning = IsFillRunning();

		DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, TEXT("FillDerivedDataCache"));
		Params.Set<TArray<FString>>(TEXT("Platforms"), { TEXT("NotAPlatform") });

		FString Error;
		TestFalse(TEXT("FillDerivedDataCache reports the error through its result, not by raising"), DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error));

		UObject* const* ReturnValue = Params.Find<UObject*>(TEXT("ReturnValue"));
		const UAsyncFunctionResultVoid* Result = ReturnValue ? Cast<UAsyncFunctionResultVoid>(*ReturnValue) : nullptr;
		if (Result == nullptr)
		{
			AddError(TEXT("FillDerivedDataCache returned no UAsyncFunctionResultVoid"));
			return;
		}

		TestTrue(TEXT("The result is complete at once"), Result->bIsComplete);
		TestTrue(TEXT("The error names the platform"), Result->Error.Contains(TEXT("NotAPlatform")));
		TestEqual(TEXT("No fill was started"), IsFillRunning(), bWasRunning);
	});

	It("CancelFillDerivedDataCache raises when no fill is running", [this]()
	{
		if (Subsystem == nullptr)
		{
			return;
		}

		if (IsFillRunning())
		{
			AddWarning(TEXT("A Fill Derived Data Cache run is in progress; skipped"));
			return;
		}

		DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, TEXT("CancelFillDerivedDataCache"));
		FString Error;
		TestTrue(TEXT("CancelFillDerivedDataCache raises"), DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error));
		TestTrue(TEXT("The error says no fill is running"), Error.Contains(TEXT("no Fill Derived Data Cache run is in progress")));
	});

	It("is visible to Python", [this]()
	{
		FString Result;
		bool bPythonAvailable = false;
		const bool bSucceeded = DisplayClusterScriptTestUtils::EvaluatePython(
			TEXT("[f for f in 'get_fill_derived_data_cache_platforms fill_derived_data_cache is_fill_derived_data_cache_running cancel_fill_derived_data_cache'.split() ")
			TEXT("if not hasattr(getattr(__import__('unreal'), 'DisplayClusterFillDerivedDataCacheSubsystem', None), f)]"),
			Result, bPythonAvailable);
		if (!bPythonAvailable)
		{
			AddWarning(TEXT("Python isn't available; skipped"));
			return;
		}

		if (TestTrue(TEXT("The Python check ran"), bSucceeded))
		{
			TestEqual(TEXT("No subsystem function is missing in Python"), Result, FString(TEXT("[]")));
		}
	});
}

#endif
