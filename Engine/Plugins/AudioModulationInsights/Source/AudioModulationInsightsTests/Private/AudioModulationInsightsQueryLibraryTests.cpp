// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioInsightsQuerySubsystem.h"
#include "Blueprint/BlueprintExceptionInfo.h"
#include "Editor.h"
#include "Misc/AutomationTest.h"
#include "UObject/Class.h"
#include "UObject/Script.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace AudioModulationInsights::QueryLibraryTestsPrivate
{
	// The library header is private to its module, so the class is found by path and its functions by name
	const TCHAR* const LibraryClassPath = TEXT("/Script/AudioModulationInsightsEditor.AudioModulationInsightsQueryLibrary");

	const FName FindModulatorsName = "FindModulators";
	const FName GetModulatorHistoryName = "GetModulatorHistory";

	// Library functions are static, so they are called on the class default object.
	UObject* FindLibraryObject()
	{
		const UClass* const LibraryClass = FindObject<UClass>(nullptr, LibraryClassPath);

		return LibraryClass ? LibraryClass->GetDefaultObject() : nullptr;
	}

	// Calls the UFunction through ProcessEvent so RaiseScriptError has a script frame to report into. Returns the raised message, empty if none.
	FString CallCapturingScriptError(UObject* InObject, const FName InFunctionName, TFunctionRef<void(UFunction&, uint8*)> InSetParams)
	{
		UFunction* const Function = InObject->FindFunctionChecked(InFunctionName);

		TArray<uint8> Params;
		Params.SetNumZeroed(FMath::Max<int32>(Function->ParmsSize, 1));

		Function->InitializeStruct(Params.GetData());
		InSetParams(*Function, Params.GetData());

		FString Error;
		{
			FScopedClaimScriptException Claim;
			const FDelegateHandle Handle = FBlueprintCoreDelegates::OnScriptException.AddLambda([&Error](const UObject*, const FFrame&, const FBlueprintExceptionInfo& InInfo)
			{
				Error = InInfo.GetDescription().ToString();
			});

			InObject->ProcessEvent(Function, Params.GetData());

			FBlueprintCoreDelegates::OnScriptException.Remove(Handle);
		}

		Function->DestroyStruct(Params.GetData());

		return Error;
	}

	void SetSubsystemParam(UFunction& InFunction, uint8* InParams, UAudioInsightsQuerySubsystem* InSubsystem)
	{
		const FObjectProperty* const Property = CastFieldChecked<FObjectProperty>(InFunction.FindPropertyByName(TEXT("Subsystem")));
		Property->SetObjectPropertyValue_InContainer(InParams, InSubsystem);
	}

	void SetTimeRangeParams(UFunction& InFunction, uint8* InParams, const double InStartTime, const double InEndTime)
	{
		CastFieldChecked<FDoubleProperty>(InFunction.FindPropertyByName(TEXT("StartTime")))->SetPropertyValue_InContainer(InParams, InStartTime);
		CastFieldChecked<FDoubleProperty>(InFunction.FindPropertyByName(TEXT("EndTime")))->SetPropertyValue_InContainer(InParams, InEndTime);
	}

	void SetFilterDeviceIdParam(UFunction& InFunction, uint8* InParams, const int64 InDeviceId)
	{
		const FStructProperty* const FilterProperty  = CastFieldChecked<FStructProperty>(InFunction.FindPropertyByName(TEXT("Filter")));
		const FInt64Property* const DeviceIdProperty = CastFieldChecked<FInt64Property>(FilterProperty->Struct->FindPropertyByName(TEXT("DeviceId")));

		DeviceIdProperty->SetPropertyValue_InContainer(FilterProperty->ContainerPtrToValuePtr<void>(InParams), InDeviceId);
	}
} // namespace AudioModulationInsights::QueryLibraryTestsPrivate


BEGIN_DEFINE_SPEC(FAudioModulationInsightsQueryLibrarySpec, "Audio.ModulationInsights.Queries.Library", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	UAudioInsightsQuerySubsystem* Subsystem = nullptr;
	UObject* Library = nullptr;
END_DEFINE_SPEC(FAudioModulationInsightsQueryLibrarySpec)

void FAudioModulationInsightsQueryLibrarySpec::Define()
{
	using namespace AudioModulationInsights::QueryLibraryTestsPrivate;

	BeforeEach([this]()
	{
		Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAudioInsightsQuerySubsystem>() : nullptr;
		TestNotNull(TEXT("subsystem"), Subsystem);

		Library = FindLibraryObject();
		TestNotNull(TEXT("query library"), Library);

		// The script-error tests raise these on purpose and check the captured message themselves, so the logged warnings are not test warnings
		AddExpectedMessagePlain(TEXT("Audio Insights trace analysis is not running"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		AddExpectedMessagePlain(TEXT("must not be later than EndTime"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		AddExpectedMessagePlain(TEXT("No audio device has id"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		AddExpectedMessagePlain(TEXT("Subsystem must be the Audio Insights query subsystem"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	});

	It("raises from every query while analysis is not running", [this]()
	{
		if (Subsystem == nullptr || Library == nullptr)
		{
			return;
		}

		if (Subsystem->IsAnalysisActive())
		{
			AddInfo(TEXT("Skipped: trace analysis is running."));

			return;
		}

		const FName Queries[] = { FindModulatorsName, GetModulatorHistoryName };

		for (const FName Query : Queries)
		{
			const FString Error = CallCapturingScriptError(Library, Query, [this](UFunction& InFunction, uint8* InParams)
			{
				SetSubsystemParam(InFunction, InParams, Subsystem);
			});

			TestTrue(FString::Printf(TEXT("%s raises"), *Query.ToString()), Error.Contains(TEXT("is not running")));
		}
	});

	It("raises for a reversed time range before checking the device and analysis", [this]()
	{
		if (Subsystem == nullptr || Library == nullptr)
		{
			return;
		}

		const FName Queries[] = { GetModulatorHistoryName };

		for (const FName Query : Queries)
		{
			const FString Error = CallCapturingScriptError(Library, Query, [this](UFunction& InFunction, uint8* InParams)
			{
				SetSubsystemParam(InFunction, InParams, Subsystem);
				SetTimeRangeParams(InFunction, InParams, 2.0, 1.0);
				SetFilterDeviceIdParam(InFunction, InParams, -2);
			});

			TestTrue(FString::Printf(TEXT("%s reversed range raises"), *Query.ToString()), Error.Contains(TEXT("must not be later")));
		}
	});

	It("raises for an unknown filter device before checking analysis", [this]()
	{
		if (Subsystem == nullptr || Library == nullptr)
		{
			return;
		}

		const FName Queries[] = { FindModulatorsName, GetModulatorHistoryName };

		for (const FName Query : Queries)
		{
			const FString Error = CallCapturingScriptError(Library, Query, [this](UFunction& InFunction, uint8* InParams)
			{
				SetSubsystemParam(InFunction, InParams, Subsystem);
				SetFilterDeviceIdParam(InFunction, InParams, -2);
			});

			TestTrue(FString::Printf(TEXT("%s unknown device raises"), *Query.ToString()), Error.Contains(TEXT("No audio device")));
		}
	});

	It("raises for a null subsystem", [this]()
	{
		if (Library == nullptr)
		{
			return;
		}

		const FName Queries[] = { FindModulatorsName, GetModulatorHistoryName };

		for (const FName Query : Queries)
		{
			const FString Error = CallCapturingScriptError(Library, Query, [](UFunction&, uint8*) {});

			TestTrue(FString::Printf(TEXT("%s null subsystem raises"), *Query.ToString()), Error.Contains(TEXT("not null")));
		}
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
