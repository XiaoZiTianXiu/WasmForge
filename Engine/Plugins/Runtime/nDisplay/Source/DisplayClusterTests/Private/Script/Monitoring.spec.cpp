// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Ticker.h"
#include "DisplayClusterEnums.h"
#include "DisplayClusterMonitorEditorSubsystem.h"
#include "DisplayClusterRemoteControlInterceptionSubsystem.h"
#include "DisplayClusterRemoteControlInterceptorSettings.h"
#include "DisplayClusterScriptTestUtils.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/IConsoleManager.h"
#include "IDisplayCluster.h"
#include "LevelEditor.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Modules/ModuleManager.h"
#include "Subsystems/EngineSubsystem.h"
#include "Widgets/Docking/SDockTab.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::DisplayCluster::Script::Tests::Monitoring
{
	/** Tab id of the nDisplay Monitor panel (SClusterMonitorPanel) */
	static const FName ClusterMonitorTabId(TEXT("ClusterMonitorTab"));

	/** Path of the MessageBus interception subsystem class; its module is Windows-only, so the spec reaches it by reflection */
	static const TCHAR* const MessageInterceptionSubsystemPath = TEXT("/Script/DisplayClusterMessageInterception.DisplayClusterMessageInterceptionSubsystem");

	/** Name of the CVar that overrides UDisplayClusterRemoteControlInterceptorSettings::bInterceptOnPrimaryOnly */
	static const TCHAR* const PrimaryOnlyCVarName = TEXT("nDisplay.RemoteControlInterceptor.PrimaryOnly");

	/** The level editor's tab manager, or null without a level editor */
	TSharedPtr<FTabManager> GetLevelEditorTabManager()
	{
		if (FLevelEditorModule* LevelEditor = FModuleManager::GetModulePtr<FLevelEditorModule>(TEXT("LevelEditor")))
		{
			return LevelEditor->GetLevelEditorTabManager();
		}

		return nullptr;
	}

	/** Calls Done once Condition holds, or after TimeoutSeconds (failing Test) */
	void WhenTrue(FAutomationTestBase& Test, const FString& What, float TimeoutSeconds, TFunction<bool()> Condition, FDoneDelegate Done)
	{
		const double Deadline = FPlatformTime::Seconds() + TimeoutSeconds;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([&Test, What, Deadline, Condition = MoveTemp(Condition), Done](float)
		{
			if (Condition())
			{
				Done.Execute();
				return false;
			}

			if (FPlatformTime::Seconds() > Deadline)
			{
				Test.AddError(FString::Printf(TEXT("Timed out waiting until %s"), *What));
				Done.Execute();
				return false;
			}

			return true;
		}));
	}
}

BEGIN_DEFINE_SPEC(FMonitoringScriptSpec, "DisplayCluster.Script.Monitoring", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	UDisplayClusterMonitorEditorSubsystem* Monitor = nullptr;

	/** Whether monitoring ran before the test (e.g. the panel is open); tests that need it stopped are skipped then */
	bool bWasMonitoring = false;

	/** Calls a function of Target through script and checks that it raises an error containing Expected */
	void ExpectRaises(UObject* Target, FName FunctionName, const FString& Expected, TFunction<void(DisplayClusterScriptTestUtils::FScriptCallParams&)> SetParams = nullptr);

	/** Calls a function of Target through script and checks that it doesn't raise */
	void ExpectNoRaise(DisplayClusterScriptTestUtils::FScriptCallParams& Params);

END_DEFINE_SPEC(FMonitoringScriptSpec)

void FMonitoringScriptSpec::ExpectRaises(UObject* Target, FName FunctionName, const FString& Expected, TFunction<void(DisplayClusterScriptTestUtils::FScriptCallParams&)> SetParams)
{
	DisplayClusterScriptTestUtils::FScriptCallParams Params(Target, FunctionName);
	if (Params.GetFunction() == nullptr)
	{
		AddError(FString::Printf(TEXT("%s is not a UFunction of %s"), *FunctionName.ToString(), *GetNameSafe(Target)));
		return;
	}

	if (SetParams)
	{
		SetParams(Params);
	}

	FString Error;
	const bool bRaised = DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error);
	TestTrue(FString::Printf(TEXT("%s raises"), *FunctionName.ToString()), bRaised);
	TestTrue(FString::Printf(TEXT("%s's error '%s' contains '%s'"), *FunctionName.ToString(), *Error, *Expected), Error.Contains(Expected));
}

void FMonitoringScriptSpec::ExpectNoRaise(DisplayClusterScriptTestUtils::FScriptCallParams& Params)
{
	if (Params.GetFunction() == nullptr)
	{
		AddError(TEXT("No function to call"));
		return;
	}

	FString Error;
	const bool bRaised = DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error);
	TestFalse(FString::Printf(TEXT("%s doesn't raise (%s)"), *Params.GetFunction()->GetName(), *Error), bRaised);
}

void FMonitoringScriptSpec::Define()
{
	using namespace UE::DisplayCluster::Script::Tests::Monitoring;
	using DisplayClusterScriptTestUtils::FScriptCallParams;

	Describe("nDisplay Monitor", [this]()
	{
		BeforeEach([this]()
		{
			Monitor = GEditor ? GEditor->GetEditorSubsystem<UDisplayClusterMonitorEditorSubsystem>() : nullptr;
			if (Monitor == nullptr)
			{
				AddError(TEXT("The nDisplay Monitor editor subsystem doesn't exist"));
				return;
			}

			bWasMonitoring = Monitor->IsMonitoring();
		});

		AfterEach([this]()
		{
			if (Monitor != nullptr && !bWasMonitoring)
			{
				Monitor->StopMonitoring();
			}

			Monitor = nullptr;
		});

		It("starts, rescans and stops monitoring", [this]()
		{
			if (Monitor == nullptr)
			{
				return;
			}

			FScriptCallParams Start(Monitor, GET_FUNCTION_NAME_CHECKED(UDisplayClusterMonitorEditorSubsystem, StartMonitoring));
			ExpectNoRaise(Start);
			TestTrue(TEXT("Monitoring after start_monitoring"), Monitor->IsMonitoring());

			// Discovery is asynchronous: nothing can have been found within this frame
			if (!bWasMonitoring)
			{
				FScriptCallParams GetNodes(Monitor, GET_FUNCTION_NAME_CHECKED(UDisplayClusterMonitorEditorSubsystem, GetObservedNodes));
				ExpectNoRaise(GetNodes);
				const TArray<FDisplayClusterMonitorNodeInfo>* Nodes = GetNodes.Find<TArray<FDisplayClusterMonitorNodeInfo>>(TEXT("ReturnValue"));
				if (Nodes == nullptr)
				{
					AddError(TEXT("get_observed_nodes has no return value"));
					return;
				}
				TestEqual(TEXT("No node is observed right after starting"), Nodes->Num(), 0);
			}

			FScriptCallParams Rescan(Monitor, GET_FUNCTION_NAME_CHECKED(UDisplayClusterMonitorEditorSubsystem, Rescan));
			ExpectNoRaise(Rescan);
			TestTrue(TEXT("Still monitoring while the rescan restarts discovery"), Monitor->IsMonitoring());

			FScriptCallParams Stop(Monitor, GET_FUNCTION_NAME_CHECKED(UDisplayClusterMonitorEditorSubsystem, StopMonitoring));
			ExpectNoRaise(Stop);
			if (bWasMonitoring)
			{
				AddWarning(TEXT("Monitoring ran before the test (is the nDisplay Monitor panel open?); skipped the check that stop_monitoring stops it"));
			}
			else
			{
				TestFalse(TEXT("Not monitoring after stop_monitoring, even with a rescan pending"), Monitor->IsMonitoring());
			}
		});

		It("raises for unknown nodes, empty commands and when not monitoring", [this]()
		{
			if (Monitor == nullptr)
			{
				return;
			}

			Monitor->StartMonitoring();

			const FString UnknownNode = TEXT("NoSuchNode");
			ExpectRaises(Monitor, GET_FUNCTION_NAME_CHECKED(UDisplayClusterMonitorEditorSubsystem, StartStreamSession), UnknownNode, [&UnknownNode](FScriptCallParams& Params)
			{
				Params.Set<FString>(TEXT("NodeId"), UnknownNode);
			});
			ExpectRaises(Monitor, GET_FUNCTION_NAME_CHECKED(UDisplayClusterMonitorEditorSubsystem, StopStreamSession), UnknownNode, [&UnknownNode](FScriptCallParams& Params)
			{
				Params.Set<FString>(TEXT("NodeId"), UnknownNode);
			});
			ExpectRaises(Monitor, GET_FUNCTION_NAME_CHECKED(UDisplayClusterMonitorEditorSubsystem, ExecuteConsoleCommand), UnknownNode, [&UnknownNode](FScriptCallParams& Params)
			{
				Params.Set<FString>(TEXT("Command"), TEXT("stat fps"));
				Params.Set<TArray<FString>>(TEXT("NodeIds"), { UnknownNode });
			});
			ExpectRaises(Monitor, GET_FUNCTION_NAME_CHECKED(UDisplayClusterMonitorEditorSubsystem, ExecuteConsoleCommand), TEXT("empty"));

			// With no node id, the command goes to every observed node (none here) without raising
			FScriptCallParams Broadcast(Monitor, GET_FUNCTION_NAME_CHECKED(UDisplayClusterMonitorEditorSubsystem, ExecuteConsoleCommand));
			Broadcast.Set<FString>(TEXT("Command"), TEXT("stat fps"));
			ExpectNoRaise(Broadcast);

			if (bWasMonitoring)
			{
				AddWarning(TEXT("Monitoring ran before the test (is the nDisplay Monitor panel open?); skipped the not-monitoring raise checks"));
				return;
			}

			Monitor->StopMonitoring();
			const FString NotMonitoring = TEXT("isn't monitoring");
			ExpectRaises(Monitor, GET_FUNCTION_NAME_CHECKED(UDisplayClusterMonitorEditorSubsystem, GetObservedNodes), NotMonitoring);
			ExpectRaises(Monitor, GET_FUNCTION_NAME_CHECKED(UDisplayClusterMonitorEditorSubsystem, Rescan), NotMonitoring);
			ExpectRaises(Monitor, GET_FUNCTION_NAME_CHECKED(UDisplayClusterMonitorEditorSubsystem, StartStreamSession), NotMonitoring, [&UnknownNode](FScriptCallParams& Params)
			{
				Params.Set<FString>(TEXT("NodeId"), UnknownNode);
			});
			ExpectRaises(Monitor, GET_FUNCTION_NAME_CHECKED(UDisplayClusterMonitorEditorSubsystem, ExecuteConsoleCommand), NotMonitoring, [](FScriptCallParams& Params)
			{
				Params.Set<FString>(TEXT("Command"), TEXT("stat fps"));
			});
		});

		LatentIt("shares one monitor with the nDisplay Monitor panel", FTimespan::FromSeconds(20), [this](const FDoneDelegate& Done)
		{
			const TSharedPtr<FTabManager> TabManager = GetLevelEditorTabManager();
			if (Monitor == nullptr || !TabManager.IsValid() || bWasMonitoring || TabManager->FindExistingLiveTab(FTabId(ClusterMonitorTabId)).IsValid())
			{
				AddWarning(TEXT("Needs the level editor, and the nDisplay Monitor not running yet; skipped"));
				Done.Execute();
				return;
			}

			const TSharedPtr<SDockTab> Tab = TabManager->TryInvokeTab(FTabId(ClusterMonitorTabId));
			if (!Tab.IsValid())
			{
				AddError(TEXT("Couldn't open the nDisplay Monitor panel"));
				Done.Execute();
				return;
			}

			TestTrue(TEXT("Opening the panel starts monitoring for scripts too"), Monitor->IsMonitoring());

			// A script's stop doesn't stop the panel's monitoring
			Monitor->StartMonitoring();
			Monitor->StopMonitoring();
			TestTrue(TEXT("stop_monitoring keeps the open panel's monitoring"), Monitor->IsMonitoring());

			Tab->RequestCloseTab();
			// The editor subsystem outlives the test, so the condition uses the instance checked above
			WhenTrue(*this, TEXT("closing the panel stops monitoring"), 10.f, [MonitorSubsystem = Monitor]()
			{
				return !MonitorSubsystem->IsMonitoring();
			}, Done);
		});
	});

	Describe("MessageBus sync", [this]()
	{
		It("raises outside a cluster session and reports no interception", [this]()
		{
			UClass* SubsystemClass = FindObject<UClass>(nullptr, MessageInterceptionSubsystemPath);
			if (SubsystemClass == nullptr)
			{
				AddWarning(TEXT("The DisplayClusterMessageInterception module isn't loaded (it is Windows-only); skipped"));
				return;
			}

			UEngineSubsystem* Subsystem = GEngine ? GEngine->GetEngineSubsystemBase(SubsystemClass) : nullptr;
			if (Subsystem == nullptr)
			{
				AddError(TEXT("The MessageBus interception engine subsystem doesn't exist"));
				return;
			}

			ExpectRaises(Subsystem, TEXT("StartMessageBusSync"), TEXT("cluster session"));
			ExpectRaises(Subsystem, TEXT("StopMessageBusSync"), TEXT("cluster session"));

			FScriptCallParams IsActive(Subsystem, TEXT("IsMessageBusInterceptionActive"));
			ExpectNoRaise(IsActive);
			const bool* bActive = IsActive.Find<bool>(TEXT("ReturnValue"));
			if (bActive == nullptr)
			{
				AddError(TEXT("is_message_bus_interception_active has no return value"));
				return;
			}
			TestFalse(TEXT("No interception in the editor"), *bActive);

			FScriptCallParams QueueCount(Subsystem, TEXT("GetQueuedMessageBusMessageCount"));
			ExpectNoRaise(QueueCount);
			const int32* Count = QueueCount.Find<int32>(TEXT("ReturnValue"));
			if (Count == nullptr)
			{
				AddError(TEXT("get_queued_message_bus_message_count has no return value"));
				return;
			}
			TestEqual(TEXT("No queued messages in the editor"), *Count, 0);
		});
	});

	Describe("Remote Control interceptor settings", [this]()
	{
		It("are read by nodes, and the PrimaryOnly CVar overrides them", [this]()
		{
			UDisplayClusterRemoteControlInterceptorSettings* Settings = GetMutableDefault<UDisplayClusterRemoteControlInterceptorSettings>();
			IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(PrimaryOnlyCVarName);
			if (Settings == nullptr || CVar == nullptr)
			{
				AddError(TEXT("The Remote Control interceptor settings or its PrimaryOnly CVar don't exist"));
				return;
			}

			const bool bOriginalPrimaryOnly = Settings->bInterceptOnPrimaryOnly;
			const bool bOriginalForceApply = Settings->bForceApplyResponse;
			const FString OriginalCVarValue = CVar->GetString();

			// Settings are read while nothing set the CVar
			const uint32 SetBy = static_cast<uint32>(CVar->GetFlags()) & static_cast<uint32>(ECVF_SetByMask);
			if (SetBy == static_cast<uint32>(ECVF_SetByConstructor))
			{
				Settings->bInterceptOnPrimaryOnly = false;
				TestFalse(TEXT("bInterceptOnPrimaryOnly=false is used"), UDisplayClusterRemoteControlInterceptorSettings::GetEffectiveInterceptOnPrimaryOnly());
				Settings->bInterceptOnPrimaryOnly = true;
				TestTrue(TEXT("bInterceptOnPrimaryOnly=true is used"), UDisplayClusterRemoteControlInterceptorSettings::GetEffectiveInterceptOnPrimaryOnly());
			}
			else
			{
				AddWarning(TEXT("nDisplay.RemoteControlInterceptor.PrimaryOnly was set before the test; skipped the check that the setting is read"));
			}

			if (!FParse::Param(FCommandLine::Get(), TEXT("ClusterForceApplyResponse")))
			{
				Settings->bForceApplyResponse = true;
				TestTrue(TEXT("bForceApplyResponse=true is used"), UDisplayClusterRemoteControlInterceptorSettings::GetEffectiveForceApplyResponse());
				Settings->bForceApplyResponse = false;
				TestFalse(TEXT("bForceApplyResponse=false is used"), UDisplayClusterRemoteControlInterceptorSettings::GetEffectiveForceApplyResponse());
			}

			// The CVar, once set (here as if on the command line), wins over the setting
			Settings->bInterceptOnPrimaryOnly = true;
			CVar->Set(TEXT("0"), ECVF_SetByCommandline);
			TestFalse(TEXT("PrimaryOnly=0 overrides bInterceptOnPrimaryOnly=true"), UDisplayClusterRemoteControlInterceptorSettings::GetEffectiveInterceptOnPrimaryOnly());

			Settings->bInterceptOnPrimaryOnly = false;
			CVar->Set(TEXT("1"), ECVF_SetByCommandline);
			TestTrue(TEXT("PrimaryOnly=1 overrides bInterceptOnPrimaryOnly=false"), UDisplayClusterRemoteControlInterceptorSettings::GetEffectiveInterceptOnPrimaryOnly());

			// A CVar can't be unset: it keeps its original value, now as set by the command line
			CVar->Set(*OriginalCVarValue, ECVF_SetByCommandline);
			Settings->bInterceptOnPrimaryOnly = bOriginalPrimaryOnly;
			Settings->bForceApplyResponse = bOriginalForceApply;
		});
	});

	Describe("Remote Control interception subsystem", [this]()
	{
		It("reports no interception, queue or traffic in the editor", [this]()
		{
			UDisplayClusterRemoteControlInterceptionSubsystem* Subsystem = GEngine ? GEngine->GetEngineSubsystem<UDisplayClusterRemoteControlInterceptionSubsystem>() : nullptr;
			if (Subsystem == nullptr)
			{
				AddError(TEXT("The Remote Control interception engine subsystem doesn't exist"));
				return;
			}

			if (IDisplayCluster::IsAvailable() && IDisplayCluster::Get().GetOperationMode() == EDisplayClusterOperationMode::Cluster)
			{
				AddWarning(TEXT("Running in an nDisplay cluster session; skipped the editor-mode check"));
				return;
			}

			TestFalse(TEXT("Interception isn't active in the editor"), Subsystem->IsRemoteControlInterceptionActive());
			TestEqual(TEXT("No queued commands"), Subsystem->GetQueuedRemoteControlCommandCount(), 0);

			const FDisplayClusterRemoteControlInterceptionCounts Counts = Subsystem->GetRemoteControlInterceptionCounts();
			TestEqual(TEXT("Nothing intercepted"), Counts.Intercepted, 0);
			TestEqual(TEXT("Nothing sent"), Counts.Sent, 0);
			TestEqual(TEXT("Nothing dropped"), Counts.Dropped, 0);
			TestEqual(TEXT("Nothing applied"), Counts.Applied, 0);

			const FString Expression = TEXT("[n for n in ('DisplayClusterRemoteControlInterceptionSubsystem', 'DisplayClusterRemoteControlInterceptionCounts') ")
				TEXT("if not hasattr(__import__('unreal'), n)] + [f for f in ('is_remote_control_interception_active', 'get_queued_remote_control_command_count', ")
				TEXT("'get_remote_control_interception_counts') ")
				TEXT("if not hasattr(getattr(__import__('unreal'), 'DisplayClusterRemoteControlInterceptionSubsystem', None), f)]");

			FString Result;
			bool bPythonAvailable = false;
			const bool bSucceeded = DisplayClusterScriptTestUtils::EvaluatePython(Expression, Result, bPythonAvailable);
			if (!bPythonAvailable)
			{
				AddWarning(TEXT("Python isn't available; skipped the check that the subsystem is exposed"));
				return;
			}

			if (TestTrue(TEXT("The Python check ran"), bSucceeded))
			{
				TestEqual(TEXT("Nothing is missing in Python"), Result, FString(TEXT("[]")));
			}
		});
	});

	Describe("Python", [this]()
	{
		It("exposes the monitoring types", [this]()
		{
			const FString Expression = TEXT("[n for n in ('DisplayClusterMonitorEditorSubsystem', 'DisplayClusterMonitorNodeInfo', ")
				TEXT("'DisplayClusterRemoteControlInterceptorSettings') ")
				TEXT("if not hasattr(__import__('unreal'), n)] + [f for f in ('start_monitoring', 'stop_monitoring', 'is_monitoring', 'rescan', ")
				TEXT("'get_observed_nodes', 'start_stream_session', 'stop_stream_session', 'execute_console_command') ")
				TEXT("if not hasattr(getattr(__import__('unreal'), 'DisplayClusterMonitorEditorSubsystem', None), f)]");

			FString Result;
			bool bPythonAvailable = false;
			const bool bSucceeded = DisplayClusterScriptTestUtils::EvaluatePython(Expression, Result, bPythonAvailable);
			if (!bPythonAvailable)
			{
				AddWarning(TEXT("Python isn't available; skipped the check that the monitoring types are exposed"));
				return;
			}

			if (TestTrue(TEXT("The Python check ran"), bSucceeded))
			{
				TestEqual(TEXT("Nothing is missing"), Result, FString(TEXT("[]")));
			}
		});
	});
}

#endif
