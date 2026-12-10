// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "Blueprint/BlueprintExceptionInfo.h"
#include "Containers/Ticker.h"
#include "CoreGlobals.h"
#include "Engine/Engine.h"
#include "HAL/FileManager.h"
#include "IStageMonitorSession.h"
#include "IStageMonitorSessionManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "StageMessages.h"
#include "StageMonitorModule.h"
#include "StageMonitoringSettings.h"
#include "StageMonitorSubsystem.h"
#include "StageMonitorUtils.h"
#include "UObject/Script.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::StageMonitor::Script::Tests
{
	/** Friendly name of the provider the tests inject into the live session */
	static const TCHAR* const TestProviderName = TEXT("StageMonitorScriptTestProvider");

	/**
	 * Calls a UFunction of Target through ProcessEvent, as Python does, and captures the script error it raises.
	 * SetParams fills the parameter block. Returns whether it raised; OutError receives the message.
	 */
	bool CallAndCaptureScriptError(UObject* Target, FName FunctionName, TFunctionRef<void(UFunction&, void*)> SetParams, FString& OutError)
	{
		OutError.Reset();

		UFunction* Function = Target ? Target->FindFunction(FunctionName) : nullptr;
		if (Function == nullptr)
		{
			UE_LOGF(LogStageMonitor, Error, "CallAndCaptureScriptError: %ls has no function %ls", *GetNameSafe(Target), *FunctionName.ToString());
			return false;
		}

		FStructOnScope Params(Function);
		SetParams(*Function, Params.GetStructMemory());

		bool bRaised = false;
		const FDelegateHandle Handle = FBlueprintCoreDelegates::OnScriptException.AddLambda(
			[&bRaised, &OutError](const UObject* ActiveObject, const FFrame& StackFrame, const FBlueprintExceptionInfo& Info)
			{
				const EBlueprintExceptionType::Type Type = Info.GetType();
				const bool bIsDebuggerEvent = Type == EBlueprintExceptionType::Breakpoint
					|| Type == EBlueprintExceptionType::Tracepoint
					|| Type == EBlueprintExceptionType::WireTracepoint;
				if (!bRaised && !bIsDebuggerEvent)
				{
					bRaised = true;
					OutError = Info.GetDescription().ToString();
				}
			});

		// Each raise also prints a LogScript warning, which automation would report as a test error
		const ELogVerbosity::Type PreviousVerbosity = LogScript.GetVerbosity();
		LogScript.SetVerbosity(ELogVerbosity::Error);
		{
			FEditorScriptExecutionGuard ScriptGuard;
			Target->ProcessEvent(Function, Params.GetStructMemory());
		}
		LogScript.SetVerbosity(PreviousVerbosity);

		FBlueprintCoreDelegates::OnScriptException.Remove(Handle);
		return bRaised;
	}

	/** Sets a parameter of a UFunction parameter block by name */
	template <typename T>
	void SetParam(UFunction& Function, void* Params, FName Name, const T& Value)
	{
		const FProperty* Property = Function.FindPropertyByName(Name);
		if (Property == nullptr || Params == nullptr)
		{
			UE_LOGF(LogStageMonitor, Error, "SetParam: %ls has no parameter %ls", *Function.GetName(), *Name.ToString());
			return;
		}

		*Property->ContainerPtrToValuePtr<T>(Params) = Value;
	}

	/** Calls OnComplete once every result is complete, then stops polling */
	void WhenComplete(TArray<TStrongObjectPtr<UAsyncFunctionResultVoid>> Results, TFunction<void()> OnComplete)
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Results = MoveTemp(Results), OnComplete = MoveTemp(OnComplete)](float)
		{
			for (const TStrongObjectPtr<UAsyncFunctionResultVoid>& Result : Results)
			{
				if (Result.IsValid() && !Result->bIsComplete)
				{
					return true;
				}
			}

			OnComplete();
			return false;
		}));
	}
}

BEGIN_DEFINE_SPEC(FStageMonitorSubsystemSpec, "StageMonitor.Script.StageMonitorSubsystem", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	UStageMonitorSubsystem* Subsystem = nullptr;
	TSharedPtr<IStageMonitorSession> LiveSession;

	/** Provider injected by a test; removed in AfterEach */
	FGuid TestProviderId;

	/** Live session entry count before a test injected messages */
	int32 NumEntriesBefore = 0;

	/** Files written by a test; deleted in AfterEach */
	TArray<FString> TempFiles;

	/** Adds a provider and one FFramePerformanceProviderMessage carrying Marker to the live session */
	void InjectTestEvent(const FString& Marker);

	/** A unique file path under Saved/Automation */
	FString MakeTempFilePath();

END_DEFINE_SPEC(FStageMonitorSubsystemSpec)

void FStageMonitorSubsystemSpec::InjectTestEvent(const FString& Marker)
{
	TArray<TSharedPtr<FStageDataEntry>> Entries;
	LiveSession->GetAllEntries(Entries);
	NumEntriesBefore = Entries.Num();

	TestProviderId = FGuid::NewGuid();
	FStageInstanceDescriptor Descriptor = StageMonitorUtils::GetInstanceDescriptor();
	Descriptor.FriendlyName = UE::StageMonitor::Script::Tests::TestProviderName;
	LiveSession->AddProvider(TestProviderId, Descriptor, FMessageAddress::NewAddress());

	FFramePerformanceProviderMessage Message;
	Message.Identifier = TestProviderId;
	Message.FrameTime = FQualifiedFrameTime(FFrameTime(42), FFrameRate(24, 1));
	Message.AssetInStatus = Marker;
	LiveSession->AddProviderMessage(FFramePerformanceProviderMessage::StaticStruct(), &Message);
}

FString FStageMonitorSubsystemSpec::MakeTempFilePath()
{
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::CreateTempFilename(*(FPaths::ProjectSavedDir() / TEXT("Automation")), TEXT("StageMonitorScriptTest"), TEXT(".json")));
	TempFiles.Add(Path);
	return Path;
}

void FStageMonitorSubsystemSpec::Define()
{
	using namespace UE::StageMonitor::Script::Tests;

	BeforeEach([this]()
	{
		Subsystem = GEngine ? GEngine->GetEngineSubsystem<UStageMonitorSubsystem>() : nullptr;
		FStageMonitorModule* Module = static_cast<FStageMonitorModule*>(FModuleManager::GetModulePtr<IStageMonitorModule>(TEXT("StageMonitor")));
		LiveSession.Reset();
		if (Module && Module->IsInitialized())
		{
			LiveSession = Module->GetStageMonitorSessionManager().GetActiveSession();
		}
		if (Subsystem == nullptr || !LiveSession.IsValid())
		{
			AddError(TEXT("The Stage Monitor subsystem or its live session doesn't exist"));
		}
	});

	AfterEach([this]()
	{
		if (LiveSession.IsValid() && TestProviderId.IsValid())
		{
			LiveSession->SetProviderState(TestProviderId, EStageDataProviderState::Closed);
			LiveSession->ClearUnresponsiveProviders();

			// Drop the injected messages, unless the session had real ones too
			if (NumEntriesBefore == 0)
			{
				LiveSession->ClearAll();
			}
		}

		for (const FString& File : TempFiles)
		{
			IFileManager::Get().Delete(*File, false, false, true);
		}

		TempFiles.Reset();
		TestProviderId.Invalidate();
		LiveSession.Reset();
		Subsystem = nullptr;
	});

	It("starts and stops the monitor", [this]()
	{
		if (Subsystem == nullptr)
		{
			return;
		}

		const bool bWasActive = Subsystem->IsStageMonitorActive();

		Subsystem->StartStageMonitor();
		TestTrue(TEXT("Active after start_stage_monitor"), Subsystem->IsStageMonitorActive());

		Subsystem->StopStageMonitor();
		TestFalse(TEXT("Inactive after stop_stage_monitor"), Subsystem->IsStageMonitorActive());

		if (bWasActive)
		{
			Subsystem->StartStageMonitor();
		}
	});

	It("lists an injected event with its provider and JSON payload", [this]()
	{
		if (Subsystem == nullptr || !LiveSession.IsValid())
		{
			return;
		}

		const FString Marker = FString::Printf(TEXT("StageMonitorScriptTest_%s"), *FGuid::NewGuid().ToString());
		InjectTestEvent(Marker);

		const TArray<FStageMonitorEventInfo> Events = Subsystem->GetStageMonitorEvents(TEXT("FramePerformanceProviderMessage"));
		const FStageMonitorEventInfo* Event = Events.FindByPredicate([&Marker](const FStageMonitorEventInfo& Info) { return Info.PayloadJson.Contains(Marker); });
		if (Event == nullptr)
		{
			AddError(TEXT("The injected event isn't listed"));
			return;
		}

		TestEqual(TEXT("Event type"), Event->EventType, FString(TEXT("FramePerformanceProviderMessage")));
		TestEqual(TEXT("Provider name"), Event->ProviderName, FString(TestProviderName));
		TestTrue(TEXT("Payload is a JSON object"), Event->PayloadJson.StartsWith(TEXT("{")));
		TestEqual(TEXT("Frame time"), Event->FrameTime.Time.GetFrame().Value, 42);

		const TArray<FStageMonitorEventInfo> WithPrefix = Subsystem->GetStageMonitorEvents(TEXT("FFramePerformanceProviderMessage"));
		TestTrue(TEXT("The F prefix is accepted"), WithPrefix.ContainsByPredicate([&Marker](const FStageMonitorEventInfo& Info) { return Info.PayloadJson.Contains(Marker); }));

		const TArray<FStageMonitorEventInfo> All = Subsystem->GetStageMonitorEvents();
		TestTrue(TEXT("An empty filter lists it"), All.ContainsByPredicate([&Marker](const FStageMonitorEventInfo& Info) { return Info.PayloadJson.Contains(Marker); }));

		const TArray<FStageMonitorEventInfo> Other = Subsystem->GetStageMonitorEvents(TEXT("NvidiaSyncEvent"));
		TestFalse(TEXT("Another type filter excludes it"), Other.ContainsByPredicate([&Marker](const FStageMonitorEventInfo& Info) { return Info.PayloadJson.Contains(Marker); }));
	});

	It("reports the stage's critical state", [this]()
	{
		if (Subsystem == nullptr || !LiveSession.IsValid())
		{
			return;
		}

		InjectTestEvent(TEXT("CriticalStateTest"));

		FCriticalStateProviderMessage Enter;
		Enter.Identifier = TestProviderId;
		Enter.State = EStageCriticalStateEvent::Enter;
		Enter.SourceName = TEXT("StageMonitorScriptTest");
		LiveSession->AddProviderMessage(FCriticalStateProviderMessage::StaticStruct(), &Enter);
		TestTrue(TEXT("Critical after an Enter event"), Subsystem->IsStageInCriticalState());

		FCriticalStateProviderMessage Exit = Enter;
		Exit.State = EStageCriticalStateEvent::Exit;
		LiveSession->AddProviderMessage(FCriticalStateProviderMessage::StaticStruct(), &Exit);
		TestFalse(TEXT("Not critical after the Exit event"), Subsystem->IsStageInCriticalState());
	});

	LatentIt("saves the live session and reads it back as the loaded session", FTimespan::FromSeconds(30), [this](const FDoneDelegate& Done)
	{
		if (Subsystem == nullptr || !LiveSession.IsValid())
		{
			Done.Execute();
			return;
		}

		const FString Marker = FString::Printf(TEXT("StageMonitorScriptTest_%s"), *FGuid::NewGuid().ToString());
		InjectTestEvent(Marker);
		const FString FilePath = MakeTempFilePath();

		// The project may exclude message types from exports; the save request copies the settings
		UStageMonitoringSettings* Settings = GetMutableDefault<UStageMonitoringSettings>();
		const TArray<FStageMessageTypeWrapper> ExcludedTypes = Settings->ExportSettings.ExcludedMessageTypes;
		Settings->ExportSettings.ExcludedMessageTypes.Reset();
		TStrongObjectPtr<UAsyncFunctionResultVoid> SaveResult(Subsystem->SaveStageMonitorSession(FilePath));
		Settings->ExportSettings.ExcludedMessageTypes = ExcludedTypes;

		if (!SaveResult.IsValid())
		{
			AddError(TEXT("save_stage_monitor_session returned no result"));
			Done.Execute();
			return;
		}

		// The engine subsystem outlives the test, so the callbacks use the instance checked above
		WhenComplete({ SaveResult }, [this, SaveResult, FilePath, Marker, Done, StageMonitor = Subsystem]()
		{
			TestEqual(TEXT("The save succeeded"), SaveResult->Error, FString());
			TestTrue(TEXT("The file exists"), IFileManager::Get().FileExists(*FilePath));

			TStrongObjectPtr<UAsyncFunctionResultVoid> LoadResult(StageMonitor->LoadStageMonitorSession(FilePath));
			if (!LoadResult.IsValid())
			{
				AddError(TEXT("load_stage_monitor_session returned no result"));
				Done.Execute();
				return;
			}

			WhenComplete({ LoadResult }, [this, LoadResult, Marker, Done, StageMonitor]()
			{
				TestEqual(TEXT("The load succeeded"), LoadResult->Error, FString());

				const TArray<FStageMonitorEventInfo> Events = StageMonitor->GetStageMonitorEvents(TEXT("FramePerformanceProviderMessage"), true);
				const FStageMonitorEventInfo* Event = Events.FindByPredicate([&Marker](const FStageMonitorEventInfo& Info) { return Info.PayloadJson.Contains(Marker); });
				if (TestNotNull(TEXT("The loaded session has the event"), Event) && Event != nullptr)
				{
					TestEqual(TEXT("The loaded event keeps its provider"), Event->ProviderName, FString(TestProviderName));
				}

				Done.Execute();
			});
		});
	});

	LatentIt("reports a load error through the result, then has no loaded session", FTimespan::FromSeconds(30), [this](const FDoneDelegate& Done)
	{
		if (Subsystem == nullptr)
		{
			Done.Execute();
			return;
		}

		const FString MissingFile = MakeTempFilePath();
		TStrongObjectPtr<UAsyncFunctionResultVoid> LoadResult(Subsystem->LoadStageMonitorSession(MissingFile));
		if (!LoadResult.IsValid())
		{
			AddError(TEXT("load_stage_monitor_session returned no result"));
			Done.Execute();
			return;
		}

		// The session manager logs the failure as an error
		AddExpectedError(TEXT("Error loading file"), EAutomationExpectedErrorFlags::Contains, 1);

		WhenComplete({ LoadResult }, [this, LoadResult, Done]()
		{
			TestFalse(TEXT("The result has an error"), LoadResult->Error.IsEmpty());

			FString Error;
			const bool bRaised = CallAndCaptureScriptError(Subsystem, GET_FUNCTION_NAME_CHECKED(UStageMonitorSubsystem, GetStageMonitorEvents),
				[](UFunction& Function, void* Params)
				{
					SetParam<bool>(Function, Params, TEXT("bLoadedSession"), true);
				}, Error);
			TestTrue(TEXT("Reading the loaded session raises when none is loaded"), bRaised);
			TestTrue(TEXT("The error says no session is loaded"), Error.Contains(TEXT("no Stage Monitor session is loaded")));

			Done.Execute();
		});
	});

	It("raises for an empty file path", [this]()
	{
		if (Subsystem == nullptr)
		{
			return;
		}

		for (const FName FunctionName : { GET_FUNCTION_NAME_CHECKED(UStageMonitorSubsystem, SaveStageMonitorSession), GET_FUNCTION_NAME_CHECKED(UStageMonitorSubsystem, LoadStageMonitorSession) })
		{
			FString Error;
			const bool bRaised = CallAndCaptureScriptError(Subsystem, FunctionName, [](UFunction&, void*) {}, Error);
			TestTrue(FString::Printf(TEXT("%s raises"), *FunctionName.ToString()), bRaised);
			TestTrue(FString::Printf(TEXT("%s names the empty path"), *FunctionName.ToString()), Error.Contains(TEXT("FilePath is empty")));
		}
	});
}

#endif
