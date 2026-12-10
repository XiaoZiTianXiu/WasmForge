// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Blueprints/DisplayClusterBlueprintLib.h"
#include "Blueprints/DisplayClusterScriptTypes.h"
#include "Cluster/DisplayClusterClusterEvent.h"
#include "Cluster/DisplayClusterSystemEvents.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterEnums.h"
#include "DisplayClusterRootActor.h"
#include "DisplayClusterScriptTestUtils.h"
#include "DisplayClusterTestUtils.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Render/Viewport/IDisplayClusterViewportConfiguration.h"
#include "Render/Viewport/IDisplayClusterViewportManager.h"
#include "Render/Viewport/RenderFrame/DisplayClusterRenderFrameEnums.h"
#include "Script/RuntimeClusterTestSink.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::DisplayCluster::Script::Tests::RuntimeCluster
{
	const TCHAR* const NoSessionError = TEXT("not in an nDisplay cluster session");
	const TCHAR* const TestCVarName = TEXT("nDisplay.Test.ScriptTargetNodes");

	/** The CDO of the (not exported) Blueprint library, the target of its static UFunctions */
	UObject* GetBlueprintLib()
	{
		const UClass* const Class = FindObject<UClass>(nullptr, TEXT("/Script/DisplayCluster.DisplayClusterBlueprintLib"));
		return Class ? Class->GetDefaultObject() : nullptr;
	}
}

BEGIN_DEFINE_SPEC(FRuntimeClusterScriptSpec, "DisplayCluster.Script.RuntimeCluster", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	UDisplayClusterBlueprint* Blueprint = nullptr;
	UWorld* World = nullptr;
	IConsoleVariable* TestCVar = nullptr;

	/** Whether this editor runs outside a cluster session, which the editor-mode checks need. Adds a warning if not. */
	bool IsOutsideClusterSession();

	/** Calls a library function that needs a session and checks it raises the "no session" error. */
	void ExpectRaisesOutsideSession(FName FunctionName, TFunction<void(DisplayClusterScriptTestUtils::FScriptCallParams&)> SetParams);

	/** Calls a library function, checks it doesn't raise, and returns its return value (default if missing). */
	template <typename T>
	T CallWithoutRaising(FName FunctionName, TFunction<void(DisplayClusterScriptTestUtils::FScriptCallParams&)> SetParams = nullptr);

END_DEFINE_SPEC(FRuntimeClusterScriptSpec)

bool FRuntimeClusterScriptSpec::IsOutsideClusterSession()
{
	if (UDisplayClusterBlueprintLib::GetOperationMode() == EDisplayClusterOperationMode::Cluster)
	{
		AddWarning(TEXT("This process runs a cluster session; skipped the editor-mode checks"));
		return false;
	}

	return true;
}

void FRuntimeClusterScriptSpec::ExpectRaisesOutsideSession(FName FunctionName, TFunction<void(DisplayClusterScriptTestUtils::FScriptCallParams&)> SetParams)
{
	DisplayClusterScriptTestUtils::FScriptCallParams Params(UE::DisplayCluster::Script::Tests::RuntimeCluster::GetBlueprintLib(), FunctionName);
	if (Params.GetFunction() == nullptr)
	{
		AddError(FString::Printf(TEXT("DisplayClusterBlueprintLib has no function %s"), *FunctionName.ToString()));
		return;
	}

	if (SetParams)
	{
		SetParams(Params);
	}

	FString Error;
	const bool bRaised = DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error);
	TestTrue(FString::Printf(TEXT("%s raises outside a cluster session"), *FunctionName.ToString()), bRaised);
	TestTrue(FString::Printf(TEXT("%s's error says there is no session: '%s'"), *FunctionName.ToString(), *Error),
		Error.Contains(UE::DisplayCluster::Script::Tests::RuntimeCluster::NoSessionError));
	TestTrue(FString::Printf(TEXT("%s's error names the function"), *FunctionName.ToString()), Error.StartsWith(FunctionName.ToString()));
}

template <typename T>
T FRuntimeClusterScriptSpec::CallWithoutRaising(FName FunctionName, TFunction<void(DisplayClusterScriptTestUtils::FScriptCallParams&)> SetParams)
{
	DisplayClusterScriptTestUtils::FScriptCallParams Params(UE::DisplayCluster::Script::Tests::RuntimeCluster::GetBlueprintLib(), FunctionName);
	if (Params.GetFunction() == nullptr)
	{
		AddError(FString::Printf(TEXT("DisplayClusterBlueprintLib has no function %s"), *FunctionName.ToString()));
		return T();
	}

	if (SetParams)
	{
		SetParams(Params);
	}

	FString Error;
	TestFalse(FString::Printf(TEXT("%s doesn't raise (error: '%s')"), *FunctionName.ToString(), *Error),
		DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error));

	const T* const ReturnValue = Params.Find<T>(TEXT("ReturnValue"));
	if (ReturnValue == nullptr)
	{
		AddError(FString::Printf(TEXT("%s has no return value of the expected type"), *FunctionName.ToString()));
		return T();
	}

	return *ReturnValue;
}

void FRuntimeClusterScriptSpec::Define()
{
	using namespace UE::DisplayCluster::Script::Tests::RuntimeCluster;

	AfterEach([this]()
	{
		DisplayClusterScriptTestUtils::ResetTransactions();

		if (Blueprint)
		{
			DisplayClusterTestUtils::CleanUpAssetAndPackage(Blueprint);
			Blueprint = nullptr;
		}

		if (World)
		{
			DisplayClusterTestUtils::CleanUpWorld(World);
			World = nullptr;
		}

		if (TestCVar)
		{
			IConsoleManager::Get().UnregisterConsoleObject(TestCVar, false);
			TestCVar = nullptr;
		}
	});

	Describe("Outside a cluster session", [this]()
	{
		It("returns empty values from the getters", [this]()
		{
			if (!IsOutsideClusterSession())
			{
				return;
			}

			TestTrue(TEXT("GetPrimaryNodeId is empty"), CallWithoutRaising<FString>(TEXT("GetPrimaryNodeId")).IsEmpty());
			TestTrue(TEXT("GetConfigPath is empty"), CallWithoutRaising<FString>(TEXT("GetConfigPath")).IsEmpty());
			TestTrue(TEXT("GetClusterValueKeys is empty"), CallWithoutRaising<TArray<FString>>(TEXT("GetClusterValueKeys")).IsEmpty());
			TestTrue(TEXT("GetViewportRenderStates without a stage is empty"), CallWithoutRaising<TArray<FDisplayClusterViewportRenderState>>(TEXT("GetViewportRenderStates")).IsEmpty());

			const FDisplayClusterSyncStatus Status = CallWithoutRaising<FDisplayClusterSyncStatus>(TEXT("GetSyncStatus"));
			TestTrue(TEXT("GetSyncStatus has no policy type"), Status.PolicyType.IsEmpty());
			TestFalse(TEXT("GetSyncStatus has no present barrier stats"), Status.bHasPresentBarrierStats);
		});

		It("lists the sync policy types", [this]()
		{
			const TArray<FString> RenderTypes = CallWithoutRaising<TArray<FString>>(TEXT("GetRenderSyncPolicyTypes"));
			TestTrue(TEXT("Render sync types contain 'none'"), RenderTypes.Contains(TEXT("none")));
			TestTrue(TEXT("Render sync types contain 'ethernet'"), RenderTypes.Contains(TEXT("ethernet")));
			TestTrue(TEXT("Render sync types contain 'ethernet_barrier'"), RenderTypes.Contains(TEXT("ethernet_barrier")));
			TestTrue(TEXT("Render sync types contain 'nvidia'"), RenderTypes.Contains(TEXT("nvidia")));

			const TArray<FString> InputTypes = CallWithoutRaising<TArray<FString>>(TEXT("GetInputSyncPolicyTypes"));
			TestTrue(FString::Printf(TEXT("Input sync types are None and ReplicatePrimary (got %s)"), *FString::Join(InputTypes, TEXT(", "))),
				InputTypes == TArray<FString>{ TEXT("None"), TEXT("ReplicatePrimary") });
		});

		It("raises from every function that needs a session", [this]()
		{
			if (!IsOutsideClusterSession())
			{
				return;
			}

			using FParams = DisplayClusterScriptTestUtils::FScriptCallParams;

			ExpectRaisesOutsideSession(TEXT("ExecuteConsoleCommandOnCluster"), [](FParams& Params)
			{
				Params.Set<FString>(TEXT("Command"), TEXT("stat unit"));
			});
			ExpectRaisesOutsideSession(TEXT("QuitCluster"), nullptr);
			ExpectRaisesOutsideSession(TEXT("DropClusterNode"), [](FParams& Params)
			{
				Params.Set<FString>(TEXT("NodeId"), TEXT("Node_1"));
			});
			ExpectRaisesOutsideSession(TEXT("SetClusterValue"), [](FParams& Params)
			{
				Params.Set<FString>(TEXT("Key"), TEXT("Key"));
				Params.Set<FString>(TEXT("Value"), TEXT("Value"));
			});
			ExpectRaisesOutsideSession(TEXT("GetClusterValue"), [](FParams& Params)
			{
				Params.Set<FString>(TEXT("Key"), TEXT("Key"));
			});
			ExpectRaisesOutsideSession(TEXT("RemoveClusterValue"), [](FParams& Params)
			{
				Params.Set<FString>(TEXT("Key"), TEXT("Key"));
			});
		});

		It("lists the preview viewports of a stage", [this]()
		{
			if (!IsOutsideClusterSession())
			{
				return;
			}

			Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(2, 1);
			if (UDisplayClusterConfigurationData* AssetConfig = Blueprint ? Blueprint->GetOrLoadConfig() : nullptr)
			{
				// Viewports of the test asset have an empty region, which the renderer reports as an error once a stage renders
				for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& Node : AssetConfig->Cluster->Nodes)
				{
					for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& Viewport : Node.Value->Viewports)
					{
						Viewport.Value->Region = FDisplayClusterConfigurationRectangle(0, 0, 1920, 1080);
					}
				}
			}

			World = DisplayClusterTestUtils::CreateWorld();
			ADisplayClusterRootActor* const Stage = DisplayClusterScriptTestUtils::PlaceTestStage(World, Blueprint);
			IDisplayClusterViewportManager* const ViewportManager = Stage ? Stage->GetOrCreateViewportManager() : nullptr;
			if (ViewportManager == nullptr)
			{
				AddError(TEXT("The test stage has no viewport manager"));
				return;
			}

			// The test asset's viewports use the mesh policy without a mesh, which logs an error once the preview configures them
			AddExpectedMessagePlain(TEXT("Couldn't create warp interface"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, -1);

			// What the editor preview does for a node before rendering it
			TestTrue(TEXT("The preview configuration for Node_1 was updated"),
				ViewportManager->GetConfiguration().UpdateConfigurationForClusterNode(EDisplayClusterRenderFrameMode::PreviewInScene, World, TEXT("Node_1")));

			const TArray<FDisplayClusterViewportRenderState> States = CallWithoutRaising<TArray<FDisplayClusterViewportRenderState>>(TEXT("GetViewportRenderStates"),
				[Stage](DisplayClusterScriptTestUtils::FScriptCallParams& Params)
				{
					Params.Set<ADisplayClusterRootActor*>(TEXT("RootActor"), Stage);
				});

			const FDisplayClusterViewportRenderState* const State = States.FindByPredicate([](const FDisplayClusterViewportRenderState& Candidate)
			{
				return Candidate.ViewportId == TEXT("VP_1");
			});

			if (State == nullptr)
			{
				AddError(FString::Printf(TEXT("VP_1 isn't listed (%d viewport states)"), States.Num()));
				return;
			}

			TestEqual(TEXT("VP_1 belongs to Node_1"), State->NodeId, FString(TEXT("Node_1")));
			TestTrue(TEXT("VP_1 is enabled"), State->bEnabled);
			TestTrue(TEXT("VP_1 has a size"), State->Rect.Width() > 0 && State->Rect.Height() > 0);
		});
	});

	Describe("DropClusterNode", [this]()
	{
		It("refuses to drop a node when failover is disabled or the node is critical, since the whole cluster would end", [this]()
		{
			using UE::DisplayCluster::BlueprintLib::Private::GetDropClusterNodeBlocker;

			Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(2, 1);
			UDisplayClusterConfigurationData* Config = Blueprint ? Blueprint->GetOrLoadConfig() : nullptr;
			if (Config == nullptr || Config->Cluster == nullptr)
			{
				AddError(TEXT("Couldn't create the test config"));
				return;
			}

			Config->Cluster->Failover.bEnabled = false;
			TestTrue(TEXT("Failover off blocks the drop"), GetDropClusterNodeBlocker(*Config, TEXT("Node_1")).Contains(TEXT("failover is disabled")));

			Config->Cluster->Failover.bEnabled = true;
			TestTrue(TEXT("Failover on allows the drop"), GetDropClusterNodeBlocker(*Config, TEXT("Node_1")).IsEmpty());

			Config->Cluster->Failover.CriticalNodes.ItemNames.Add(TEXT("Node_1"));
			TestTrue(TEXT("A critical node can't be dropped"), GetDropClusterNodeBlocker(*Config, TEXT("Node_1")).Contains(TEXT("critical node")));
			TestTrue(TEXT("Other nodes can still be dropped"), GetDropClusterNodeBlocker(*Config, TEXT("Node_0")).IsEmpty());
		});
	});

	Describe("System events", [this]()
	{
		It("target the nodes named in TargetNodes", [this]()
		{
			using namespace UE::DisplayCluster::SystemEvents;

			const FDisplayClusterClusterEventJson AllNodes = MakeQuitEvent({});
			TestTrue(TEXT("The quit event is a system event"), AllNodes.bIsSystemEvent);
			TestFalse(TEXT("System events from scripts aren't discarded on repeat"), AllNodes.bShouldDiscardOnRepeat);
			TestFalse(TEXT("An event for every node has no TargetNodes"), AllNodes.Parameters.Contains(TEXT("TargetNodes")));
			TestTrue(TEXT("An event without TargetNodes is for every node"), IsEventForNode(AllNodes, TEXT("Node_0")));

			const FDisplayClusterClusterEventJson Targeted = MakeQuitEvent({ TEXT("Node_1"), TEXT("Node_2") });
			TestEqual(TEXT("TargetNodes is a comma-separated list"), Targeted.Parameters.FindRef(TEXT("TargetNodes")), FString(TEXT("Node_1,Node_2")));
			TestFalse(TEXT("A targeted event isn't for other nodes"), IsEventForNode(Targeted, TEXT("Node_0")));
			TestTrue(TEXT("A targeted event is for its nodes"), IsEventForNode(Targeted, TEXT("Node_2")));
			TestTrue(TEXT("Node ids compare case-insensitively"), IsEventForNode(Targeted, TEXT("node_1")));

			FDisplayClusterClusterEventJson Spaced = AllNodes;
			Spaced.Parameters.Emplace(TEXT("TargetNodes"), TEXT(" Node_3 , Node_4 "));
			TestTrue(TEXT("Spaces around node ids are ignored"), IsEventForNode(Spaced, TEXT("Node_4")));

			Spaced.Parameters.Emplace(TEXT("TargetNodes"), TEXT(""));
			TestTrue(TEXT("An empty TargetNodes is for every node"), IsEventForNode(Spaced, TEXT("Node_5")));
		});

		It("run console commands only on the target nodes", [this]()
		{
			using namespace UE::DisplayCluster::SystemEvents;

			TestCVar = IConsoleManager::Get().RegisterConsoleVariable(TestCVarName, 0, TEXT("DisplayCluster.Script.RuntimeCluster test variable"), ECVF_Default);
			if (TestCVar == nullptr)
			{
				AddError(TEXT("Couldn't register the test console variable"));
				return;
			}

			const FDisplayClusterClusterEventJson Event = MakeConsoleExecEvent(FString::Printf(TEXT("%s 7"), TestCVarName), FString(), { TEXT("Node_1") });
			TestEqual(TEXT("The command is the ExecString parameter"), Event.Parameters.FindRef(TEXT("ExecString")), FString::Printf(TEXT("%s 7"), TestCVarName));

			TestFalse(TEXT("Node_0 ignores an event for Node_1"), HandleSystemEvent(Event, TEXT("Node_0")));
			TestEqual(TEXT("Node_0 didn't run the command"), TestCVar->GetInt(), 0);

			TestTrue(TEXT("Node_1 handles its event"), HandleSystemEvent(Event, TEXT("Node_1")));
			TestEqual(TEXT("Node_1 ran the command"), TestCVar->GetInt(), 7);

			const FDisplayClusterClusterEventJson AllNodesEvent = MakeConsoleExecEvent(FString::Printf(TEXT("%s 9"), TestCVarName), FString(), {});
			TestTrue(TEXT("Every node handles an untargeted event"), HandleSystemEvent(AllNodesEvent, TEXT("Node_0")));
			TestEqual(TEXT("The untargeted command ran"), TestCVar->GetInt(), 9);

			FDisplayClusterClusterEventJson UserEvent = AllNodesEvent;
			UserEvent.bIsSystemEvent = false;
			TestFalse(TEXT("A non-system event isn't handled as a system event"), HandleSystemEvent(UserEvent, TEXT("Node_0")));
		});
	});

	Describe("DisplayClusterClusterEventReceiver", [this]()
	{
		It("broadcasts the events it receives to its delegates", [this]()
		{
			const TStrongObjectPtr<UDisplayClusterClusterEventReceiver> Receiver(NewObject<UDisplayClusterClusterEventReceiver>());
			const TStrongObjectPtr<UDisplayClusterRuntimeClusterTestSink> Sink(NewObject<UDisplayClusterRuntimeClusterTestSink>());
			if (!Receiver.IsValid() || !Sink.IsValid())
			{
				AddError(TEXT("Couldn't create the receiver"));
				return;
			}

			Receiver->OnClusterEventJson.AddDynamic(Sink.Get(), &UDisplayClusterRuntimeClusterTestSink::OnJsonEvent);
			Receiver->OnClusterEventBinary.AddDynamic(Sink.Get(), &UDisplayClusterRuntimeClusterTestSink::OnBinaryEvent);

			FDisplayClusterClusterEventJson JsonEvent;
			JsonEvent.Category = TEXT("Test");
			JsonEvent.Type = TEXT("Script");
			JsonEvent.Name = TEXT("Ping");
			JsonEvent.Parameters.Emplace(TEXT("Key"), TEXT("Value"));

			FDisplayClusterClusterEventBinary BinaryEvent;
			BinaryEvent.EventId = 42;
			BinaryEvent.EventData = { 1, 2, 3 };

			// The path the cluster manager calls for each received event
			Receiver->HandleClusterEventJson(JsonEvent);
			Receiver->HandleClusterEventBinary(BinaryEvent);

			if (!TestEqual(TEXT("One JSON event was broadcast"), Sink->JsonEvents.Num(), 1) || !TestEqual(TEXT("One binary event was broadcast"), Sink->BinaryEvents.Num(), 1))
			{
				return;
			}

			TestEqual(TEXT("The JSON event's name"), Sink->JsonEvents[0].Name, FString(TEXT("Ping")));
			TestEqual(TEXT("The JSON event's parameter"), Sink->JsonEvents[0].Parameters.FindRef(TEXT("Key")), FString(TEXT("Value")));
			TestEqual(TEXT("The binary event's id"), Sink->BinaryEvents[0].EventId, 42);
			TestTrue(TEXT("The binary event's data"), Sink->BinaryEvents[0].EventData == TArray<uint8>{ 1, 2, 3 });
		});
	});

	Describe("Python", [this]()
	{
		It("exposes the runtime API and the event receiver", [this]()
		{
			FString Result;
			bool bPythonAvailable = false;
			const bool bSucceeded = DisplayClusterScriptTestUtils::EvaluatePython(
				TEXT("[n for n in ('get_primary_node_id get_config_path get_render_sync_policy_types get_input_sync_policy_types ")
				TEXT("execute_console_command_on_cluster quit_cluster drop_cluster_node get_sync_status get_viewport_render_states ")
				TEXT("set_cluster_value get_cluster_value get_cluster_value_keys remove_cluster_value').split() ")
				TEXT("if not hasattr(__import__('unreal').DisplayClusterBlueprintLib, n)] + ")
				TEXT("[n for n in ('DisplayClusterSyncStatus', 'DisplayClusterViewportRenderState', 'DisplayClusterClusterEventReceiver') ")
				TEXT("if not hasattr(__import__('unreal'), n)]"),
				Result, bPythonAvailable);

			if (!bPythonAvailable)
			{
				AddWarning(TEXT("Python isn't available; skipped the Python checks"));
				return;
			}

			if (TestTrue(TEXT("The Python check ran"), bSucceeded))
			{
				TestEqual(TEXT("Nothing is missing in Python"), Result, FString(TEXT("[]")));
			}

			// A Python callable binds to the receiver's delegate
			const bool bBound = DisplayClusterScriptTestUtils::EvaluatePython(
				TEXT("(lambda r: (r.on_cluster_event_json.add_callable(lambda event: None), r.on_cluster_event_json.is_bound())[1])(__import__('unreal').DisplayClusterClusterEventReceiver())"),
				Result, bPythonAvailable);
			if (TestTrue(TEXT("The Python delegate check ran"), bBound))
			{
				TestEqual(TEXT("A Python callable is bound to on_cluster_event_json"), Result, FString(TEXT("True")));
			}
		});
	});
}

#endif
