// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "DisplayClusterTestUtils.h"

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Blueprints/DisplayClusterBlueprintGeneratedClass.h"
#include "Components/DisplayClusterICVFXCameraComponent.h"
#include "Components/DisplayClusterScreenComponent.h"
#include "Components/DisplayClusterStageGeometryComponent.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfigurationTypes_ICVFX.h"
#include "DisplayClusterConfigurationTypes_Viewport.h"
#include "DisplayClusterLightCardActor.h"
#include "DisplayClusterRootActor.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "ScopedTransaction.h"
#include "Templates/Function.h"
#include "Tests/AutomationEditorCommon.h"
#include "UObject/ScriptInterface.h"

/**
 * Regression tests for UE-416712.
 *
 * Script-facing nDisplay setters changed their object without calling Modify(), so the change was not recorded even inside
 * a transaction: undo left it in place and Multi-User did not send it. Each case runs the setter in a transaction, then
 * checks that undo restores the old value and redo the new one.
 */
namespace UE::DisplayCluster::ScriptSettersTest
{
	const TCHAR* const ResetTransactionReason = TEXT("DisplayCluster.ScriptSetters");
	const TCHAR* const NodeId = TEXT("Node_1");
	const TCHAR* const ViewportId = TEXT("VP_1");
	const TCHAR* const PostprocessId = TEXT("Test_Postprocess");
}

BEGIN_DEFINE_SPEC(FDisplayClusterScriptSettersSpec, "DisplayCluster.ScriptSetters", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	UDisplayClusterBlueprint* ClusterAsset = nullptr;
	UDisplayClusterConfigurationData* Config = nullptr;
	UWorld* World = nullptr;
	ADisplayClusterRootActor* RootActor = nullptr;
	ADisplayClusterLightCardActor* LightCard = nullptr;

	/** Creates a config with one cluster node and viewport, and places it in a new editor level. */
	void CreateConfigAndLevelInstance();

	/** Returns the component template of the config's first SCS node of the given class. */
	UActorComponent* FindComponentTemplate(const UClass* ComponentClass) const;

	/**
	 * Runs Edit in a transaction and checks that it changed the value GetValue reads, that undo restores the old value and
	 * that redo restores the new one.
	 */
	void TestUndoRedo(const FString& What, TFunctionRef<void()> Edit, TFunctionRef<FString()> GetValue);

	/** Runs Edit in a transaction and checks that it added no undo entry. */
	void TestNoUndoEntry(const FString& What, TFunctionRef<void()> Edit);

	void CleanUpClusterAsset();

END_DEFINE_SPEC(FDisplayClusterScriptSettersSpec)

void FDisplayClusterScriptSettersSpec::Define()
{
	using namespace UE::DisplayCluster::ScriptSettersTest;

	BeforeEach([this]()
	{
		CreateConfigAndLevelInstance();
	});

	AfterEach([this]()
	{
		// Drop the undo records first: they hold the config objects, which would keep the generated class alive.
		if (GEditor)
		{
			GEditor->ResetTransaction(FText::FromString(ResetTransactionReason));
		}

		// The editor owns the world, so the test actors are not torn down with it. Destroy them outside any transaction;
		// otherwise the root actor keeps the generated class alive and the next test cannot create the same asset again.
		// A case that compiles the config replaces the root actor, so find the actors rather than use the pointers.
		if (World)
		{
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				if (It->IsA<ADisplayClusterRootActor>() || It->IsA<ADisplayClusterLightCardActor>())
				{
					World->EditorDestroyActor(*It, /*bShouldModifyLevel*/ false);
				}
			}
		}

		World = nullptr;
		RootActor = nullptr;
		LightCard = nullptr;
		Config = nullptr;
		CleanUpClusterAsset();
	});

	It("should undo and redo SetScreenSize", [this]()
	{
		UDisplayClusterScreenComponent* Screen = Cast<UDisplayClusterScreenComponent>(FindComponentTemplate(UDisplayClusterScreenComponent::StaticClass()));
		if (!TestNotNull(TEXT("Screen component template"), Screen) || Screen == nullptr)
		{
			return;
		}

		TestUndoRedo(TEXT("SetScreenSize"),
			[Screen]() { Screen->SetScreenSize(FVector2D(321.0, 123.0)); },
			[Screen]() { return Screen->GetScreenSize().ToString(); });
	});

	It("should undo and redo AssignPostprocess", [this]()
	{
		UDisplayClusterConfigurationClusterNode* Node = Config->GetNode(NodeId);
		if (!TestNotNull(TEXT("Cluster node"), Node) || Node == nullptr)
		{
			return;
		}

		TestUndoRedo(TEXT("AssignPostprocess"),
			[this]() { TestTrue(TEXT("AssignPostprocess succeeds"), Config->AssignPostprocess(NodeId, PostprocessId, TEXT("Test"), {}, 0)); },
			[Node]() { return LexToString(Node->Postprocess.Contains(PostprocessId)); });
	});

	It("should undo and redo RemovePostprocess", [this]()
	{
		UDisplayClusterConfigurationClusterNode* Node = Config->GetNode(NodeId);
		if (!TestNotNull(TEXT("Cluster node"), Node) || Node == nullptr || !TestTrue(TEXT("Postprocess assigned"), Config->AssignPostprocess(NodeId, PostprocessId, TEXT("Test"), {}, 0)))
		{
			return;
		}

		GEditor->ResetTransaction(FText::FromString(ResetTransactionReason));

		TestUndoRedo(TEXT("RemovePostprocess"),
			[this]() { TestTrue(TEXT("RemovePostprocess succeeds"), Config->RemovePostprocess(NodeId, PostprocessId)); },
			[Node]() { return LexToString(Node->Postprocess.Contains(PostprocessId)); });
	});

	It("should not record a postprocess change that fails", [this]()
	{
		TestNoUndoEntry(TEXT("AssignPostprocess on a missing cluster node"), [this]()
		{
			TestFalse(TEXT("AssignPostprocess fails"), Config->AssignPostprocess(TEXT("NoSuchNode"), PostprocessId, TEXT("Test"), {}, 0));
		});

		TestNoUndoEntry(TEXT("RemovePostprocess of a missing postprocess"), [this]()
		{
			TestFalse(TEXT("RemovePostprocess fails"), Config->RemovePostprocess(NodeId, TEXT("NoSuchPostprocess")));
		});
	});

	It("should undo and redo MakeStageActorFlushToWall", [this]()
	{
		if (!TestNotNull(TEXT("Root actor"), RootActor) || RootActor == nullptr || !TestNotNull(TEXT("Stage geometry"), RootActor->GetStageGeometryComponent()))
		{
			return;
		}

		LightCard = World->SpawnActor<ADisplayClusterLightCardActor>(ADisplayClusterLightCardActor::StaticClass(), FActorSpawnParameters());
		if (!TestNotNull(TEXT("Light card"), LightCard) || LightCard == nullptr)
		{
			return;
		}

		// Far outside the stage, so flushing it to the wall must move it.
		LightCard->SetDistanceFromCenter(5000.0);
		LightCard->UpdateStageActorTransform();
		RootActor->GetStageGeometryComponent()->Invalidate(/*bForceImmediateRedraw*/ true);
		GEditor->ResetTransaction(FText::FromString(ResetTransactionReason));

		TestUndoRedo(TEXT("MakeStageActorFlushToWall"),
			[this]() { TestTrue(TEXT("MakeStageActorFlushToWall succeeds"), RootActor->MakeStageActorFlushToWall(TScriptInterface<IDisplayClusterStageActor>(LightCard))); },
			[this]() { return FString::Printf(TEXT("%.3f"), LightCard->GetDistanceFromCenter()); });
	});

	It("should undo and redo SetDepthOfFieldParameters", [this]()
	{
		USCS_Node* CameraNode = ClusterAsset->SimpleConstructionScript->CreateNode(UDisplayClusterICVFXCameraComponent::StaticClass(), TEXT("ICVFXCamera"));
		ClusterAsset->SimpleConstructionScript->AddNode(CameraNode);
		FKismetEditorUtilities::CompileBlueprint(ClusterAsset);

		UDisplayClusterICVFXCameraComponent* Camera = Cast<UDisplayClusterICVFXCameraComponent>(FindComponentTemplate(UDisplayClusterICVFXCameraComponent::StaticClass()));
		if (!TestNotNull(TEXT("ICVFX camera component template"), Camera) || Camera == nullptr)
		{
			return;
		}

		GEditor->ResetTransaction(FText::FromString(ResetTransactionReason));

		FDisplayClusterConfigurationICVFX_CameraDepthOfField NewParams = Camera->CameraSettings.CameraDepthOfField;
		NewParams.bAutomaticallySetDistanceToWall = false;
		NewParams.DistanceToWall = Camera->CameraSettings.CameraDepthOfField.DistanceToWall + 100.0f;

		TestUndoRedo(TEXT("SetDepthOfFieldParameters"),
			[Camera, &NewParams]() { Camera->SetDepthOfFieldParameters(NewParams); },
			[Camera]()
			{
				const FDisplayClusterConfigurationICVFX_CameraDepthOfField& DepthOfField = Camera->CameraSettings.CameraDepthOfField;
				return FString::Printf(TEXT("%s %.3f"), *LexToString(DepthOfField.bAutomaticallySetDistanceToWall), DepthOfField.DistanceToWall);
			});
	});

	It("should undo and redo SetReplaceTextureFlagForAllViewports", [this]()
	{
		if (!TestNotNull(TEXT("Root actor"), RootActor) || RootActor == nullptr)
		{
			return;
		}

		UDisplayClusterConfigurationData* InstanceConfig = RootActor->GetConfigData();
		UDisplayClusterConfigurationViewport* Viewport = InstanceConfig ? InstanceConfig->GetViewport(NodeId, ViewportId) : nullptr;
		if (!TestNotNull(TEXT("Level instance viewport"), Viewport) || Viewport == nullptr)
		{
			return;
		}

		const bool bNewValue = !Viewport->RenderSettings.Replace.bAllowReplace;
		TestUndoRedo(TEXT("SetReplaceTextureFlagForAllViewports"),
			[this, bNewValue]() { TestTrue(TEXT("SetReplaceTextureFlagForAllViewports succeeds"), RootActor->SetReplaceTextureFlagForAllViewports(bNewValue)); },
			[Viewport]() { return LexToString(Viewport->RenderSettings.Replace.bAllowReplace); });

		// Setting the value the viewports already have changes nothing, so there is nothing to record.
		TestNoUndoEntry(TEXT("SetReplaceTextureFlagForAllViewports to the current value"), [this, Viewport]()
		{
			TestTrue(TEXT("SetReplaceTextureFlagForAllViewports succeeds"), RootActor->SetReplaceTextureFlagForAllViewports(Viewport->RenderSettings.Replace.bAllowReplace));
		});
	});
}

void FDisplayClusterScriptSettersSpec::CreateConfigAndLevelInstance()
{
	using namespace UE::DisplayCluster::ScriptSettersTest;

	ClusterAsset = DisplayClusterTestUtils::CreateDisplayClusterAsset();
	if (!TestNotNull(TEXT("Cluster asset"), ClusterAsset) || ClusterAsset == nullptr)
	{
		return;
	}

	Config = ClusterAsset->GetOrLoadConfig();
	if (!TestNotNull(TEXT("Config"), Config) || Config == nullptr || !TestNotNull(TEXT("Cluster"), Config->Cluster.Get()))
	{
		return;
	}

	UDisplayClusterConfigurationClusterNode* Node = DisplayClusterTestUtils::AddClusterNodeToCluster(ClusterAsset, Config->Cluster, NodeId, /*bCallPostEditChange*/ false);
	if (!TestNotNull(TEXT("Cluster node added"), Node) || Node == nullptr)
	{
		return;
	}

	TestNotNull(TEXT("Viewport added"), DisplayClusterTestUtils::AddViewportToClusterNode(ClusterAsset, Node, ViewportId, /*bCallPostEditChange*/ false));

	FKismetEditorUtilities::CompileBlueprint(ClusterAsset);
	Config = ClusterAsset->GetOrLoadConfig();

	// Level instance changes are only transacted in an editor world. This replaces the level that is open in the editor.
	World = FAutomationEditorCommonUtils::CreateNewMap();
	if (TestNotNull(TEXT("Editor world"), World) && World != nullptr)
	{
		RootActor = World->SpawnActor<ADisplayClusterRootActor>(ClusterAsset->GetGeneratedClass(), FActorSpawnParameters());
		TestNotNull(TEXT("Level instance spawned"), RootActor);
	}

	if (GEditor)
	{
		GEditor->ResetTransaction(FText::FromString(ResetTransactionReason));
	}
}

UActorComponent* FDisplayClusterScriptSettersSpec::FindComponentTemplate(const UClass* ComponentClass) const
{
	if (!ClusterAsset || !ClusterAsset->SimpleConstructionScript)
	{
		return nullptr;
	}

	for (USCS_Node* Node : ClusterAsset->SimpleConstructionScript->GetAllNodes())
	{
		if (Node && Node->ComponentClass && Node->ComponentClass->IsChildOf(ComponentClass))
		{
			return Node->GetActualComponentTemplate(ClusterAsset->GetGeneratedClass());
		}
	}

	return nullptr;
}

void FDisplayClusterScriptSettersSpec::TestUndoRedo(const FString& What, TFunctionRef<void()> Edit, TFunctionRef<FString()> GetValue)
{
	if (!TestNotNull(TEXT("Editor"), GEditor) || GEditor == nullptr)
	{
		return;
	}

	const FString Before = GetValue();
	{
		const FScopedTransaction Transaction(FText::FromString(What));
		Edit();
	}

	const FString After = GetValue();
	if (!TestNotEqual(FString::Printf(TEXT("%s changes the value"), *What), After, Before))
	{
		return;
	}

	if (TestTrue(FString::Printf(TEXT("Undo %s"), *What), GEditor->UndoTransaction()))
	{
		TestEqual(FString::Printf(TEXT("Undo %s restores the old value"), *What), GetValue(), Before);
	}

	if (TestTrue(FString::Printf(TEXT("Redo %s"), *What), GEditor->RedoTransaction()))
	{
		TestEqual(FString::Printf(TEXT("Redo %s restores the new value"), *What), GetValue(), After);
	}
}

void FDisplayClusterScriptSettersSpec::TestNoUndoEntry(const FString& What, TFunctionRef<void()> Edit)
{
	if (!TestNotNull(TEXT("Editor"), GEditor) || GEditor == nullptr)
	{
		return;
	}

	const int32 QueueLength = GEditor->Trans->GetQueueLength();
	{
		const FScopedTransaction Transaction(FText::FromString(What));
		Edit();
	}

	TestEqual(FString::Printf(TEXT("%s adds no undo entry"), *What), GEditor->Trans->GetQueueLength(), QueueLength);
}

void FDisplayClusterScriptSettersSpec::CleanUpClusterAsset()
{
	if (!ClusterAsset)
	{
		return;
	}

	// CreateDisplayClusterAsset() announces the asset to the asset registry, so announce the deletion too.
	FAssetRegistryModule::AssetDeleted(ClusterAsset);

	DisplayClusterTestUtils::CleanUpAssetAndPackage(ClusterAsset);
	ClusterAsset = nullptr;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
