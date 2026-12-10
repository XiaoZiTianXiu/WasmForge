// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "AudioDeviceManager.h"
#include "AudioInsightsQuerySubsystem.h"
#include "Blueprint/BlueprintExceptionInfo.h"
#include "Editor.h"
#include "Math/NumericLimits.h"
#include "Misc/AutomationTest.h"
#include "UObject/Script.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::Audio::Insights::QuerySubsystemTestsPrivate
{
	// Calls the UFunction through ProcessEvent so RaiseScriptError has a script frame to report into. Returns the raised message, empty if none.
	FString CallCapturingScriptError(UObject* InObject, const FName InFunctionName, TFunctionRef<void(UFunction&, uint8*)> InSetParams = [](UFunction&, uint8*) {})
	{
		UFunction* const Function = InObject->FindFunctionChecked(InFunctionName);

		// One byte minimum so functions without parameters (e.g. StopAnalysis) still get a valid buffer; InitializeStruct checks for null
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

	void SetDoubleParam(UFunction& InFunction, uint8* InParams, const FName InName, const double InValue)
	{
		const FDoubleProperty* const Property = CastFieldChecked<FDoubleProperty>(InFunction.FindPropertyByName(InName));
		Property->SetPropertyValue_InContainer(InParams, InValue);
	}

	void SetTimeRangeParams(UFunction& InFunction, uint8* InParams, const double InStartTime, const double InEndTime)
	{
		SetDoubleParam(InFunction, InParams, TEXT("StartTime"), InStartTime);
		SetDoubleParam(InFunction, InParams, TEXT("EndTime"), InEndTime);
	}

	// Not every filter derives from FAudioInsightsQueryFilter (e.g. FAudioInsightsOutputLoudnessFilter), so DeviceId is found by name
	void SetFilterDeviceIdParam(UFunction& InFunction, uint8* InParams, const int64 InDeviceId)
	{
		const FStructProperty* const FilterProperty = CastFieldChecked<FStructProperty>(InFunction.FindPropertyByName(TEXT("Filter")));
		const FInt64Property* const DeviceIdProperty = CastFieldChecked<FInt64Property>(FilterProperty->Struct->FindPropertyByName(TEXT("DeviceId")));

		DeviceIdProperty->SetPropertyValue_InContainer(FilterProperty->ContainerPtrToValuePtr<void>(InParams), InDeviceId);
	}
} // namespace UE::Audio::Insights::QuerySubsystemTestsPrivate


BEGIN_DEFINE_SPEC(FAudioInsightsQuerySubsystemSpec, "Audio.Insights.Queries.Subsystem", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	UAudioInsightsQuerySubsystem* Subsystem = nullptr;
END_DEFINE_SPEC(FAudioInsightsQuerySubsystemSpec)

void FAudioInsightsQuerySubsystemSpec::Define()
{
	using namespace UE::Audio::Insights::QuerySubsystemTestsPrivate;

	BeforeEach([this]()
	{
		Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAudioInsightsQuerySubsystem>() : nullptr;
		TestNotNull(TEXT("subsystem"), Subsystem);

		// The script-error tests raise these on purpose and check the captured message themselves, so the logged warnings are not test warnings
		AddExpectedMessagePlain(TEXT("Audio Insights trace analysis is not running"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		AddExpectedMessagePlain(TEXT("must not be later than EndTime"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		AddExpectedMessagePlain(TEXT("No audio device has id"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	});

	Describe("while analysis is not running", [this]()
	{
		It("raises from every query that needs trace data", [this]()
		{
			if (Subsystem == nullptr || Subsystem->IsAnalysisActive())
			{
				AddInfo(TEXT("Skipped: trace analysis is running."));

				return;
			}

			const FName Queries[] =
			{
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, GetTimeInfo),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, AddBookmark),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, FindBookmarks),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, FindSounds),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, GetSoundHistory),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, FindVirtualLoops),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, GetVirtualLoopHistory),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, FindSubmixes),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, GetSubmixHistory),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, FindAudioBuses),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, GetAudioBusHistory),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, FindOutputLoudness),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, GetOutputLoudnessHistory),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, FindAudioEvents),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, FindSignalFlow),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, StopAnalysis),
			};

			for (const FName Query : Queries)
			{
				const FString Error = CallCapturingScriptError(Subsystem, Query);
				
				TestTrue(FString::Printf(TEXT("%s raises"), *Query.ToString()), Error.Contains(TEXT("is not running")));
			}
		});
	});

	Describe("argument checks", [this]()
	{
		It("raises for a reversed time range before checking analysis", [this]()
		{
			if (Subsystem == nullptr)
			{
				return;
			}

			const FName Queries[] =
			{
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, FindBookmarks),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, GetSoundHistory),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, GetVirtualLoopHistory),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, GetSubmixHistory),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, GetAudioBusHistory),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, GetOutputLoudnessHistory),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, FindAudioEvents),
			};

			for (const FName Query : Queries)
			{
				const FString Error = CallCapturingScriptError(Subsystem, Query, [](UFunction& InFunction, uint8* InParams)
				{
					SetTimeRangeParams(InFunction, InParams, 2.0, 1.0);
				});

				TestTrue(FString::Printf(TEXT("%s reversed range raises"), *Query.ToString()), Error.Contains(TEXT("must not be later")));
			}
		});

		It("raises for an unknown filter device before checking analysis", [this]()
		{
			if (Subsystem == nullptr)
			{
				return;
			}

			const FName Queries[] =
			{
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, FindSounds),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, GetSoundHistory),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, FindVirtualLoops),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, GetVirtualLoopHistory),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, FindSubmixes),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, GetSubmixHistory),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, FindAudioBuses),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, GetAudioBusHistory),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, FindOutputLoudness),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, GetOutputLoudnessHistory),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, FindAudioEvents),
				GET_FUNCTION_NAME_CHECKED(UAudioInsightsQuerySubsystem, FindSignalFlow),
			};

			for (const FName Query : Queries)
			{
				const FString Error = CallCapturingScriptError(Subsystem, Query, [](UFunction& InFunction, uint8* InParams)
				{
					SetFilterDeviceIdParam(InFunction, InParams, -2);
				});

				TestTrue(FString::Printf(TEXT("%s unknown device raises"), *Query.ToString()), Error.Contains(TEXT("No audio device")));
			}
		});

		// RaiseScriptError is silent without a script frame, so the helpers are checked through their return value.
		It("rejects unknown device ids and accepts INDEX_NONE", [this]()
		{
			if (Subsystem == nullptr)
			{
				return;
			}

			TestTrue(TEXT("INDEX_NONE"), Subsystem->RequireKnownDevice(INDEX_NONE));
			
			TestFalse(TEXT("negative"), Subsystem->RequireKnownDevice(-2));
			TestFalse(TEXT("above uint32"), Subsystem->RequireKnownDevice(static_cast<int64>(MAX_uint32) + 1));
			TestFalse(TEXT("max uint32"), Subsystem->RequireKnownDevice(static_cast<int64>(MAX_uint32)));

			if (const FAudioDeviceManager* const DeviceManager = FAudioDeviceManager::Get())
			{
				TestTrue(TEXT("main device"), Subsystem->RequireKnownDevice(static_cast<int64>(DeviceManager->GetMainAudioDeviceID())));
			}
		});

		It("accepts ids of devices that do not exist for history, within the device id range", [this]()
		{
			if (Subsystem == nullptr)
			{
				return;
			}

			TestTrue(TEXT("INDEX_NONE"), Subsystem->RequireDeviceIdInRange(INDEX_NONE));
			TestTrue(TEXT("max uint32"), Subsystem->RequireDeviceIdInRange(static_cast<int64>(MAX_uint32)));
			
			TestFalse(TEXT("negative"), Subsystem->RequireDeviceIdInRange(-2));
			TestFalse(TEXT("above uint32"), Subsystem->RequireDeviceIdInRange(static_cast<int64>(MAX_uint32) + 1));
		});

		It("accepts an ordered time range", [this]()
		{
			if (Subsystem == nullptr)
			{
				return;
			}

			TestTrue(TEXT("ordered"), Subsystem->RequireTimeRange(1.0, 2.0));
			TestTrue(TEXT("equal"), Subsystem->RequireTimeRange(2.0, 2.0));
			
			TestFalse(TEXT("reversed"), Subsystem->RequireTimeRange(2.0, 1.0));
		});
	});

	Describe("audio devices", [this]()
	{
		It("lists the main device without needing analysis", [this]()
		{
			const FAudioDeviceManager* const DeviceManager = FAudioDeviceManager::Get();
			
			if (Subsystem == nullptr || DeviceManager == nullptr)
			{
				AddInfo(TEXT("Skipped: no audio device manager."));

				return;
			}

			const TArray<FAudioInsightsAudioDevice> Devices = Subsystem->GetAudioDevices();
			const int64 MainDeviceId = static_cast<int64>(DeviceManager->GetMainAudioDeviceID());
			
			TestNotNull(TEXT("main device listed"), Devices.FindByPredicate([MainDeviceId](const FAudioInsightsAudioDevice& InDevice) { return InDevice.DeviceId == MainDeviceId; }));

			const int32 NumSelected = Devices.FilterByPredicate([](const FAudioInsightsAudioDevice& InDevice) { return InDevice.bIsSelected; }).Num();
			
			TestTrue(TEXT("at most one selected"), NumSelected <= 1);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
