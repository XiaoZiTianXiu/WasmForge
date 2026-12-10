// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/DisplayClusterBlueprint.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfiguratorEditorSubsystem.h"
#include "DisplayClusterLightCardEditorSubsystem.h"
#include "DisplayClusterRootActor.h"
#include "DisplayClusterScriptTestUtils.h"
#include "DisplayClusterTestUtils.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Engine/World.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/AutomationTest.h"
#include "ScopedTransaction.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::DisplayCluster::Script::Tests
{
	/** Python names of every function of the two script subsystems. */
	const TCHAR* const ExpectedPythonFunctions =
		TEXT("{'DisplayClusterConfiguratorEditorSubsystem': 'add_cluster_node remove_cluster_node rename_cluster_node duplicate_cluster_node ")
		TEXT("set_primary_node add_viewport remove_viewport rename_viewport move_viewport get_viewport get_hosts get_host_display_data ")
		TEXT("rename_host set_cluster_node_host remove_host export_config export_config_to_string reimport_config validate_config ")
		TEXT("import_mpcdi get_mpcdi_regions get_stage_config_overrides reset_stage_config_to_asset get_upscaler_methods ")
		TEXT("configure_media_tiles initialize_media_objects', ")
		TEXT("'DisplayClusterLightCardEditorSubsystem': 'spawn_light_card spawn_chromakey_card get_light_card_type set_light_card_type ")
		TEXT("add_light_card_to_stage remove_light_card_from_stage get_light_card_position set_light_card_position ")
		TEXT("world_location_to_light_card_position light_card_position_to_world_transform view_point_to_light_card_position ")
		TEXT("get_light_card_label_settings set_light_card_label_settings create_light_card_template get_light_card_templates ")
		TEXT("is_light_card_template_favorite set_light_card_template_favorite get_light_card_editor_projection ")
		TEXT("set_light_card_editor_projection render_stage_projection'}");

	/** Python names of the new script types. */
	const TCHAR* const ExpectedPythonTypes =
		TEXT("('DisplayClusterConfiguratorEditorSubsystem', 'DisplayClusterLightCardEditorSubsystem', 'DisplayClusterLightCardTemplate', ")
		TEXT("'DisplayClusterStageActorTemplate', 'DisplayClusterConfigValidationMessage', 'DisplayClusterConfigValidationSeverity', ")
		TEXT("'DisplayClusterMPCDIImportOptions', 'DisplayClusterMPCDIRegion', 'DisplayClusterMediaTileTarget', 'DisplayClusterMediaTileSetup', ")
		TEXT("'DisplayClusterLightCardType', 'DisplayClusterLightCardEditorProjection', 'DisplayClusterLightCardLabelSettings')");
}

BEGIN_DEFINE_SPEC(FFoundationScriptSpec, "DisplayCluster.Script.Foundation", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	UDisplayClusterBlueprint* Blueprint = nullptr;
	UWorld* World = nullptr;

	/** Calls a subsystem function whose object arguments are left null, and checks that it raises. */
	void ExpectRaisesOnNullArguments(UObject* Subsystem, FName FunctionName, TFunction<void(DisplayClusterScriptTestUtils::FScriptCallParams&)> SetParams = nullptr);

	/** Evaluates a Python expression that lists missing names, and checks the list is empty. Skips if Python isn't loaded. */
	void ExpectNothingMissingInPython(const TCHAR* What, const FString& Expression);

END_DEFINE_SPEC(FFoundationScriptSpec)

void FFoundationScriptSpec::ExpectRaisesOnNullArguments(UObject* Subsystem, FName FunctionName, TFunction<void(DisplayClusterScriptTestUtils::FScriptCallParams&)> SetParams)
{
	if (Subsystem == nullptr)
	{
		AddError(FString::Printf(TEXT("No subsystem to call %s on"), *FunctionName.ToString()));
		return;
	}

	DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, FunctionName);
	if (Params.GetFunction() == nullptr)
	{
		AddError(FString::Printf(TEXT("%s is not a UFunction of %s"), *FunctionName.ToString(), *Subsystem->GetClass()->GetName()));
		return;
	}

	if (SetParams)
	{
		SetParams(Params);
	}

	FString Error;
	const bool bRaised = DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error);
	TestTrue(FString::Printf(TEXT("%s raises on null arguments"), *FunctionName.ToString()), bRaised);
	TestFalse(FString::Printf(TEXT("%s's error has a message"), *FunctionName.ToString()), Error.IsEmpty());

	// Until its package lands, each function is a stub that names itself
	if (Error.EndsWith(TEXT("is not implemented yet")))
	{
		TestTrue(FString::Printf(TEXT("%s's stub error names the function"), *FunctionName.ToString()), Error.StartsWith(FunctionName.ToString()));
	}
}

void FFoundationScriptSpec::ExpectNothingMissingInPython(const TCHAR* What, const FString& Expression)
{
	FString Result;
	bool bPythonAvailable = false;
	const bool bSucceeded = DisplayClusterScriptTestUtils::EvaluatePython(Expression, Result, bPythonAvailable);
	if (!bPythonAvailable)
	{
		AddWarning(FString::Printf(TEXT("Python isn't available; skipped the check that %s"), What));
		return;
	}

	if (TestTrue(FString::Printf(TEXT("The Python check that %s ran"), What), bSucceeded))
	{
		TestEqual(FString::Printf(TEXT("Nothing is missing: %s"), What), Result, FString(TEXT("[]")));
	}
}

void FFoundationScriptSpec::Define()
{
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
	});

	Describe("CallAndCaptureScriptError", [this]()
	{
		It("captures the message of RaiseScriptError", [this]()
		{
			UObject* KismetLibrary = UKismetSystemLibrary::StaticClass()->GetDefaultObject();
			DisplayClusterScriptTestUtils::FScriptCallParams Params(KismetLibrary, TEXT("RaiseScriptError"));
			Params.Set<FString>(TEXT("ErrorMessage"), TEXT("Foundation test error"));

			FString Error;
			TestTrue(TEXT("An error was raised"), DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error));
			TestEqual(TEXT("The raised message is captured"), Error, FString(TEXT("Foundation test error")));
		});

		It("reports no error for a call that doesn't raise", [this]()
		{
			UObject* KismetLibrary = UKismetSystemLibrary::StaticClass()->GetDefaultObject();
			DisplayClusterScriptTestUtils::FScriptCallParams Params(KismetLibrary, TEXT("IsValid"));

			FString Error;
			TestFalse(TEXT("No error was raised"), DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error));
			TestTrue(TEXT("The message is empty"), Error.IsEmpty());

			const bool* ReturnValue = Params.Find<bool>(TEXT("ReturnValue"));
			if (ReturnValue == nullptr)
			{
				AddError(TEXT("IsValid has no return value"));
				return;
			}
			TestFalse(TEXT("The return value is written back"), *ReturnValue);
		});
	});

	Describe("Subsystem functions", [this]()
	{
		It("raise from every Configurator subsystem implementation file", [this]()
		{
			UDisplayClusterConfiguratorEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UDisplayClusterConfiguratorEditorSubsystem>() : nullptr;
			if (Subsystem == nullptr)
			{
				AddError(TEXT("The Configurator editor subsystem doesn't exist"));
				return;
			}

			// One function per implementation file: _Topology, _Assets, _Stage, _Media
			ExpectRaisesOnNullArguments(Subsystem, TEXT("RemoveClusterNode"), [](DisplayClusterScriptTestUtils::FScriptCallParams& Params)
			{
				Params.Set<FString>(TEXT("NodeId"), TEXT("Node_0"));
			});
			ExpectRaisesOnNullArguments(Subsystem, TEXT("ExportConfigToString"));
			ExpectRaisesOnNullArguments(Subsystem, TEXT("ResetStageConfigToAsset"), [](DisplayClusterScriptTestUtils::FScriptCallParams& Params)
			{
				Params.Set<TArray<FString>>(TEXT("PropertyPaths"), { TEXT("StageSettings") });
			});
			ExpectRaisesOnNullArguments(Subsystem, TEXT("InitializeMediaObjects"));
		});

		It("raise from every Light Card Editor subsystem implementation file", [this]()
		{
			UDisplayClusterLightCardEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UDisplayClusterLightCardEditorSubsystem>() : nullptr;
			if (Subsystem == nullptr)
			{
				AddError(TEXT("The Light Card Editor subsystem doesn't exist"));
				return;
			}

			// One function per implementation file: _Cards, _Templates, _View
			ExpectRaisesOnNullArguments(Subsystem, TEXT("GetLightCardType"));
			ExpectRaisesOnNullArguments(Subsystem, TEXT("IsLightCardTemplateFavorite"));
			ExpectRaisesOnNullArguments(Subsystem, TEXT("RenderStageProjection"));
		});
	});

	Describe("ExpectUndoRedo", [this]()
	{
		It("verifies a Modify() and property change on an asset config object", [this]()
		{
			Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(1, 1);
			UDisplayClusterConfigurationData* Config = Blueprint ? Blueprint->GetOrLoadConfig() : nullptr;
			UDisplayClusterConfigurationClusterNode* Node = (Config && Config->Cluster) ? Config->Cluster->Nodes.FindRef(TEXT("Node_0")).Get() : nullptr;
			if (Node == nullptr)
			{
				AddError(TEXT("The test asset has no Node_0"));
				return;
			}

			const FString OriginalHost = Node->Host;
			const FString NewHost = TEXT("10.20.30.40");

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[Node, NewHost]()
				{
					FScopedTransaction Transaction(NSLOCTEXT("FoundationScriptSpec", "SetHost", "Set host"));
					Node->Modify();
					Node->Host = NewHost;
				},
				[this, Node, OriginalHost]()
				{
					TestEqual(TEXT("Undo restored the host"), Node->Host, OriginalHost);
				},
				[this, Node, NewHost]()
				{
					TestEqual(TEXT("The host is changed"), Node->Host, NewHost);
				});

			TestFalse(TEXT("A template object doesn't count as replicated"), DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(Node));
		});
	});

	Describe("LastTransactionContainsNonTemplateConfigObject", [this]()
	{
		It("finds a placed stage's config object in the last transaction", [this]()
		{
			Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(2, 1);
			World = DisplayClusterTestUtils::CreateWorld();
			ADisplayClusterRootActor* Stage = DisplayClusterScriptTestUtils::PlaceTestStage(World, Blueprint);
			UDisplayClusterConfigurationData* StageConfig = Stage ? Stage->GetConfigData() : nullptr;
			UDisplayClusterConfigurationClusterNode* StageNode = (StageConfig && StageConfig->Cluster) ? StageConfig->Cluster->Nodes.FindRef(TEXT("Node_0")).Get() : nullptr;
			UDisplayClusterConfigurationClusterNode* OtherStageNode = (StageConfig && StageConfig->Cluster) ? StageConfig->Cluster->Nodes.FindRef(TEXT("Node_1")).Get() : nullptr;
			if (StageNode == nullptr || OtherStageNode == nullptr)
			{
				AddError(TEXT("The placed stage has no Node_0 and Node_1"));
				return;
			}

			{
				FScopedTransaction Transaction(NSLOCTEXT("FoundationScriptSpec", "SetStageHost", "Set stage host"));
				StageNode->Modify();
				StageNode->Host = TEXT("10.20.30.41");
			}

			TestTrue(TEXT("The modified stage node is in the last transaction"), DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(StageNode));
			TestFalse(TEXT("An unmodified stage node isn't"), DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(OtherStageNode));
			TestFalse(TEXT("Null isn't"), DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(nullptr));
		});
	});

	Describe("Python", [this]()
	{
		It("exposes the subsystems and the new types", [this]()
		{
			ExpectNothingMissingInPython(TEXT("every new type is in the unreal module"),
				FString::Printf(TEXT("[n for n in %s if not hasattr(__import__('unreal'), n)]"), UE::DisplayCluster::Script::Tests::ExpectedPythonTypes));
		});

		It("exposes every designed subsystem function", [this]()
		{
			ExpectNothingMissingInPython(TEXT("every designed subsystem function is visible"),
				FString::Printf(TEXT("[c + '.' + f for c, fs in %s.items() for f in fs.split() if not hasattr(getattr(__import__('unreal'), c, None), f)]"),
					UE::DisplayCluster::Script::Tests::ExpectedPythonFunctions));
		});
	});
}

#endif
