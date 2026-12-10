// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/DisplayClusterBlueprint.h"
#include "ClusterConfiguration/DisplayClusterConfiguratorClusterUtils.h"
#include "Components/DisplayClusterICVFXCameraComponent.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfigurationTypes_AutoExposure.h"
#include "DisplayClusterConfigurationTypes_ICVFX.h"
#include "DisplayClusterConfigurationTypes_Media.h"
#include "DisplayClusterConfigurationTypes_OCIO.h"
#include "DisplayClusterConfigurationTypes_Postprocess.h"
#include "DisplayClusterConfigurationTypes_Viewport.h"
#include "DisplayClusterConfiguratorEditorSubsystem.h"
#include "DisplayClusterRootActor.h"
#include "DisplayClusterScriptTestUtils.h"
#include "DisplayClusterTestUtils.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/InheritableComponentHandler.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/World.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::DisplayCluster::Script::TopologyTests
{
	const FString CameraComponentName = TEXT("ICVFXCamera");

	/** Node ids, host, viewport ids, primary node and host layouts of a cluster, to check that a failed call changed nothing. */
	FString DescribeTopology(const UDisplayClusterConfigurationCluster* Cluster)
	{
		if (Cluster == nullptr)
		{
			return TEXT("<no cluster>");
		}

		FString Description = FString::Printf(TEXT("primary=%s;"), *Cluster->PrimaryNode.Id);
		for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodePair : Cluster->Nodes)
		{
			const UDisplayClusterConfigurationClusterNode* Node = NodePair.Value;
			TArray<FString> ViewportIds;
			if (Node != nullptr)
			{
				Node->Viewports.GenerateKeyArray(ViewportIds);
			}
			Description += FString::Printf(TEXT("%s@%s(%s);"), *NodePair.Key, Node ? *Node->Host : TEXT("<null>"), *FString::Join(ViewportIds, TEXT(",")));
		}

		TArray<FString> Hosts;
		Cluster->HostDisplayData.GenerateKeyArray(Hosts);
		Description += TEXT("layouts=") + FString::Join(Hosts, TEXT(","));
		return Description;
	}

	FString Join(const TArray<FString>& Ids)
	{
		return FString::Join(Ids, TEXT(","));
	}

	UDisplayClusterConfigurationClusterNode* FindNode(const UDisplayClusterConfigurationCluster* Cluster, const TCHAR* NodeId)
	{
		return Cluster ? Cluster->Nodes.FindRef(NodeId).Get() : nullptr;
	}

	UDisplayClusterConfigurationViewport* FindViewport(const UDisplayClusterConfigurationCluster* Cluster, const TCHAR* NodeId, const TCHAR* ViewportId)
	{
		const UDisplayClusterConfigurationClusterNode* Node = FindNode(Cluster, NodeId);
		return Node ? Node->Viewports.FindRef(ViewportId).Get() : nullptr;
	}

	bool HasNode(const UDisplayClusterConfigurationCluster* Cluster, const TCHAR* NodeId)
	{
		return FindNode(Cluster, NodeId) != nullptr;
	}

	bool HasViewport(const UDisplayClusterConfigurationCluster* Cluster, const TCHAR* NodeId, const TCHAR* ViewportId)
	{
		return FindViewport(Cluster, NodeId, ViewportId) != nullptr;
	}

	int32 GetNumNodes(const UDisplayClusterConfigurationCluster* Cluster)
	{
		return Cluster ? Cluster->Nodes.Num() : INDEX_NONE;
	}

	FString GetPrimaryNodeId(const UDisplayClusterConfigurationCluster* Cluster)
	{
		return Cluster ? Cluster->PrimaryNode.Id : FString(TEXT("<no cluster>"));
	}

	FString GetHost(const UDisplayClusterConfigurationCluster* Cluster, const TCHAR* NodeId)
	{
		const UDisplayClusterConfigurationClusterNode* Node = FindNode(Cluster, NodeId);
		return Node ? Node->Host : FString(TEXT("<no node>"));
	}

	UDisplayClusterConfigurationHostDisplayData* GetLayout(const UDisplayClusterConfigurationCluster* Cluster, const TCHAR* Host)
	{
		return Cluster ? Cluster->HostDisplayData.FindRef(Host).Get() : nullptr;
	}

	bool HasLayout(const UDisplayClusterConfigurationCluster* Cluster, const TCHAR* Host)
	{
		return Cluster != nullptr && Cluster->HostDisplayData.Contains(Host);
	}

	/** Sets a string parameter if the called function has it, so one setup serves several functions. */
	void SetStringParamIfPresent(DisplayClusterScriptTestUtils::FScriptCallParams& Params, const TCHAR* Name, const TCHAR* Value)
	{
		const UFunction* Function = Params.GetFunction();
		if (Function != nullptr && Function->FindPropertyByName(Name) != nullptr)
		{
			Params.Set<FString>(Name, Value);
		}
	}

	/** Adds a default element to an array property through reflection and returns it. */
	void* AddArrayElement(const UStruct* OwnerType, void* Owner, FName ArrayName)
	{
		const FArrayProperty* ArrayProperty = FindFProperty<FArrayProperty>(OwnerType, ArrayName);
		if (ArrayProperty == nullptr || Owner == nullptr)
		{
			return nullptr;
		}

		FScriptArrayHelper ArrayHelper(ArrayProperty, ArrayProperty->ContainerPtrToValuePtr<void>(Owner));
		return ArrayHelper.GetRawPtr(ArrayHelper.AddValue());
	}
}

BEGIN_DEFINE_SPEC(FTopologyScriptSpec, "DisplayCluster.Script.Topology", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	UDisplayClusterConfiguratorEditorSubsystem* Subsystem = nullptr;
	UDisplayClusterBlueprint* Blueprint = nullptr;
	UWorld* World = nullptr;
	ADisplayClusterRootActor* Stage = nullptr;
	USCS_Node* CameraNode = nullptr;

	/** A child Blueprint of the test asset, for the inherited camera tests */
	UDisplayClusterBlueprint* ChildBlueprint = nullptr;

	/** Creates the asset (nodes Node_0.., viewports VP_0.., Node_i on host 10.0.0.<i+1>). Returns false (with an error) on failure. */
	bool CreateAsset(int32 NumNodes, int32 ViewportsPerNode);

	/** Adds an ICVFX camera component to the asset and fills every kind of reference list with all node or viewport ids. */
	bool AddReferences();

	/** Sets a node's host on the asset directly (setup only, not transacted). */
	void SetAssetHost(const TCHAR* NodeId, const TCHAR* Host);

	/** Places a stage of the asset in a new world. Call after the asset is set up: the stage copies the asset's values. */
	bool PlaceStage();

	UDisplayClusterConfigurationData* GetAssetConfig() const;
	UDisplayClusterConfigurationCluster* GetAssetCluster() const;
	UDisplayClusterConfigurationData* GetStageConfig() const;
	UDisplayClusterConfigurationCluster* GetStageCluster() const;
	UDisplayClusterICVFXCameraComponent* GetCameraTemplate() const;
	UDisplayClusterICVFXCameraComponent* GetStageCamera() const;

	/** Checks every reference list (failover, media, color grading, OCIO, hidden viewports) of the asset and the stage. */
	void TestReferences(const TCHAR* When, const FString& ExpectedNodeIds, const FString& ExpectedViewportIds);
	void TestReferencesOf(const TCHAR* Where, UDisplayClusterConfigurationData* Config, UDisplayClusterICVFXCameraComponent* Camera, const FString& ExpectedNodeIds, const FString& ExpectedViewportIds);

	/** The last transaction records the stage's cluster, so Multi-User replicates the change to render nodes. */
	void TestStageInTransaction();

	/** Calls Function through ProcessEvent and checks it raises an error containing ExpectedText, records no transaction and leaves the asset unchanged. */
	void ExpectRaise(FName Function, TFunction<void(DisplayClusterScriptTestUtils::FScriptCallParams&)> SetParams, const FString& ExpectedText);

END_DEFINE_SPEC(FTopologyScriptSpec)

bool FTopologyScriptSpec::CreateAsset(int32 NumNodes, int32 ViewportsPerNode)
{
	Subsystem = GEditor ? GEditor->GetEditorSubsystem<UDisplayClusterConfiguratorEditorSubsystem>() : nullptr;
	Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(NumNodes, ViewportsPerNode);

	UDisplayClusterConfigurationCluster* Cluster = GetAssetCluster();
	if (Subsystem == nullptr || Cluster == nullptr)
	{
		AddError(TEXT("Couldn't create the test asset or get the Configurator subsystem"));
		return false;
	}

	for (int32 NodeIndex = 0; NodeIndex < NumNodes; ++NodeIndex)
	{
		if (UDisplayClusterConfigurationClusterNode* Node = Cluster->Nodes.FindRef(FString::Printf(TEXT("Node_%d"), NodeIndex)))
		{
			Node->Host = FString::Printf(TEXT("10.0.0.%d"), NodeIndex + 1);
		}
	}

	return true;
}

bool FTopologyScriptSpec::AddReferences()
{
	using namespace UE::DisplayCluster::Script::TopologyTests;

	UDisplayClusterConfigurationData* Config = GetAssetConfig();
	UDisplayClusterConfigurationCluster* Cluster = GetAssetCluster();
	USimpleConstructionScript* SimpleConstructionScript = Blueprint ? Blueprint->SimpleConstructionScript.Get() : nullptr;
	if (Config == nullptr || Cluster == nullptr || SimpleConstructionScript == nullptr)
	{
		AddError(TEXT("The test asset has no config or construction script"));
		return false;
	}

	TArray<FString> NodeIds;
	TArray<FString> ViewportIds;
	for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodePair : Cluster->Nodes)
	{
		NodeIds.Add(NodePair.Key);
		if (NodePair.Value != nullptr)
		{
			TArray<FString> NodeViewportIds;
			NodePair.Value->Viewports.GenerateKeyArray(NodeViewportIds);
			ViewportIds.Append(NodeViewportIds);
		}
	}

	// Asset config: failover, per-viewport color grading and OCIO, auto-exposure
	Cluster->Failover.PrimaryBackups.ItemNames = NodeIds;
	FDisplayClusterConfiguration_AutoExposureSettings& AutoExposure = Config->StageSettings.AutoExposureSettings;
	AutoExposure.MeteringSettings.Nodes = NodeIds;
	AutoExposure.MeteringSettings.Viewports = ViewportIds;
	AutoExposure.ExcludeSettings.Nodes = NodeIds;
	AutoExposure.ExcludeSettings.Viewports = ViewportIds;

	void* ColorGrading = AddArrayElement(FDisplayClusterConfigurationICVFX_StageSettings::StaticStruct(), &Config->StageSettings,
		GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationICVFX_StageSettings, PerViewportColorGrading));
	void* ViewportOCIO = AddArrayElement(FDisplayClusterConfigurationICVFX_ViewportOCIO::StaticStruct(), &Config->StageSettings.ViewportOCIO,
		GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationICVFX_ViewportOCIO, PerViewportOCIOProfiles));
	if (ColorGrading == nullptr || ViewportOCIO == nullptr)
	{
		AddError(TEXT("Couldn't add per-viewport color grading and OCIO entries"));
		return false;
	}
	static_cast<FDisplayClusterConfigurationViewport_PerViewportColorGrading*>(ColorGrading)->ApplyPostProcessToObjects = ViewportIds;
	static_cast<FDisplayClusterConfigurationOCIOProfile*>(ViewportOCIO)->ApplyOCIOToObjects = ViewportIds;

	// ICVFX camera component template: hidden viewports, media nodes, per-node color grading and OCIO
	CameraNode = SimpleConstructionScript->CreateNode(UDisplayClusterICVFXCameraComponent::StaticClass(), FName(*CameraComponentName));
	if (CameraNode == nullptr)
	{
		AddError(TEXT("Couldn't add an ICVFX camera component to the test asset"));
		return false;
	}

	if (SimpleConstructionScript->GetRootNodes().Num() > 0 && SimpleConstructionScript->GetRootNodes()[0] != nullptr)
	{
		SimpleConstructionScript->GetRootNodes()[0]->AddChildNode(CameraNode);
	}
	else
	{
		SimpleConstructionScript->AddNode(CameraNode);
	}

	UDisplayClusterICVFXCameraComponent* Camera = GetCameraTemplate();
	if (Camera == nullptr)
	{
		AddError(TEXT("The ICVFX camera node has no component template"));
		return false;
	}

	FDisplayClusterConfigurationICVFX_CameraSettings& CameraSettings = Camera->CameraSettings;
	CameraSettings.HiddenICVFXViewports.ItemNames = ViewportIds;
	CameraSettings.RenderSettings.Media.ClusterNodesToRenderUnboundTiles.ItemNames = NodeIds;

	void* NodeColorGrading = AddArrayElement(FDisplayClusterConfigurationICVFX_CameraSettings::StaticStruct(), &CameraSettings,
		GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationICVFX_CameraSettings, PerNodeColorGrading));
	void* NodeOCIO = AddArrayElement(FDisplayClusterConfigurationICVFX_CameraOCIO::StaticStruct(), &CameraSettings.CameraOCIO,
		GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationICVFX_CameraOCIO, PerNodeOCIOProfiles));
	if (NodeColorGrading == nullptr || NodeOCIO == nullptr)
	{
		AddError(TEXT("Couldn't add per-node color grading and OCIO entries"));
		return false;
	}
	static_cast<FDisplayClusterConfigurationViewport_PerNodeColorGrading*>(NodeColorGrading)->ApplyPostProcessToObjects = NodeIds;
	static_cast<FDisplayClusterConfigurationOCIOProfile*>(NodeOCIO)->ApplyOCIOToObjects = NodeIds;

	FKismetEditorUtilities::GenerateBlueprintSkeleton(Blueprint, true);
	return true;
}

void FTopologyScriptSpec::SetAssetHost(const TCHAR* NodeId, const TCHAR* Host)
{
	UDisplayClusterConfigurationClusterNode* Node = UE::DisplayCluster::Script::TopologyTests::FindNode(GetAssetCluster(), NodeId);
	if (Node == nullptr)
	{
		AddError(FString::Printf(TEXT("The test asset has no %s"), NodeId));
		return;
	}

	Node->Host = Host;
}

bool FTopologyScriptSpec::PlaceStage()
{
	World = DisplayClusterTestUtils::CreateWorld();
	Stage = DisplayClusterScriptTestUtils::PlaceTestStage(World, Blueprint);
	if (Stage == nullptr || GetStageCluster() == nullptr)
	{
		AddError(TEXT("Couldn't place a stage of the test asset"));
		return false;
	}

	// The setup isn't part of any test's undo history
	DisplayClusterScriptTestUtils::ResetTransactions();
	return true;
}

UDisplayClusterConfigurationData* FTopologyScriptSpec::GetAssetConfig() const
{
	return Blueprint ? Blueprint->GetOrLoadConfig() : nullptr;
}

UDisplayClusterConfigurationCluster* FTopologyScriptSpec::GetAssetCluster() const
{
	UDisplayClusterConfigurationData* Config = GetAssetConfig();
	return Config ? Config->Cluster.Get() : nullptr;
}

UDisplayClusterConfigurationData* FTopologyScriptSpec::GetStageConfig() const
{
	return Stage ? Stage->GetConfigData() : nullptr;
}

UDisplayClusterConfigurationCluster* FTopologyScriptSpec::GetStageCluster() const
{
	UDisplayClusterConfigurationData* Config = GetStageConfig();
	return Config ? Config->Cluster.Get() : nullptr;
}

UDisplayClusterICVFXCameraComponent* FTopologyScriptSpec::GetCameraTemplate() const
{
	return CameraNode ? Cast<UDisplayClusterICVFXCameraComponent>(CameraNode->ComponentTemplate) : nullptr;
}

UDisplayClusterICVFXCameraComponent* FTopologyScriptSpec::GetStageCamera() const
{
	return Stage ? Stage->FindComponentByClass<UDisplayClusterICVFXCameraComponent>() : nullptr;
}

void FTopologyScriptSpec::TestReferencesOf(const TCHAR* Where, UDisplayClusterConfigurationData* Config, UDisplayClusterICVFXCameraComponent* Camera, const FString& ExpectedNodeIds, const FString& ExpectedViewportIds)
{
	using namespace UE::DisplayCluster::Script::TopologyTests;

	if (Config == nullptr || Config->Cluster == nullptr || Camera == nullptr)
	{
		AddError(FString::Printf(TEXT("%s has no config or ICVFX camera"), Where));
		return;
	}

	const FDisplayClusterConfigurationICVFX_StageSettings& StageSettings = Config->StageSettings;
	const FDisplayClusterConfigurationICVFX_CameraSettings& CameraSettings = Camera->CameraSettings;
	if (StageSettings.PerViewportColorGrading.Num() != 1 || StageSettings.ViewportOCIO.PerViewportOCIOProfiles.Num() != 1
		|| CameraSettings.PerNodeColorGrading.Num() != 1 || CameraSettings.CameraOCIO.PerNodeOCIOProfiles.Num() != 1)
	{
		AddError(FString::Printf(TEXT("%s lost a color grading or OCIO entry"), Where));
		return;
	}

	TestEqual(FString::Printf(TEXT("%s: failover primary backups"), Where), Join(Config->Cluster->Failover.PrimaryBackups.ItemNames), ExpectedNodeIds);
	TestEqual(FString::Printf(TEXT("%s: media nodes to render unbound tiles"), Where), Join(CameraSettings.RenderSettings.Media.ClusterNodesToRenderUnboundTiles.ItemNames), ExpectedNodeIds);
	TestEqual(FString::Printf(TEXT("%s: per-node color grading"), Where), Join(CameraSettings.PerNodeColorGrading[0].ApplyPostProcessToObjects), ExpectedNodeIds);
	TestEqual(FString::Printf(TEXT("%s: per-node OCIO"), Where), Join(CameraSettings.CameraOCIO.PerNodeOCIOProfiles[0].ApplyOCIOToObjects), ExpectedNodeIds);
	TestEqual(FString::Printf(TEXT("%s: inner frustum hidden in viewports"), Where), Join(CameraSettings.HiddenICVFXViewports.ItemNames), ExpectedViewportIds);
	TestEqual(FString::Printf(TEXT("%s: per-viewport color grading"), Where), Join(StageSettings.PerViewportColorGrading[0].ApplyPostProcessToObjects), ExpectedViewportIds);
	TestEqual(FString::Printf(TEXT("%s: per-viewport OCIO"), Where), Join(StageSettings.ViewportOCIO.PerViewportOCIOProfiles[0].ApplyOCIOToObjects), ExpectedViewportIds);
	TestEqual(FString::Printf(TEXT("%s: auto-exposure metering nodes"), Where), Join(StageSettings.AutoExposureSettings.MeteringSettings.Nodes), ExpectedNodeIds);
	TestEqual(FString::Printf(TEXT("%s: auto-exposure metering viewports"), Where), Join(StageSettings.AutoExposureSettings.MeteringSettings.Viewports), ExpectedViewportIds);
	TestEqual(FString::Printf(TEXT("%s: auto-exposure excluded nodes"), Where), Join(StageSettings.AutoExposureSettings.ExcludeSettings.Nodes), ExpectedNodeIds);
	TestEqual(FString::Printf(TEXT("%s: auto-exposure excluded viewports"), Where), Join(StageSettings.AutoExposureSettings.ExcludeSettings.Viewports), ExpectedViewportIds);
}

void FTopologyScriptSpec::TestReferences(const TCHAR* When, const FString& ExpectedNodeIds, const FString& ExpectedViewportIds)
{
	TestReferencesOf(*FString::Printf(TEXT("Asset (%s)"), When), GetAssetConfig(), GetCameraTemplate(), ExpectedNodeIds, ExpectedViewportIds);
	TestReferencesOf(*FString::Printf(TEXT("Stage (%s)"), When), GetStageConfig(), GetStageCamera(), ExpectedNodeIds, ExpectedViewportIds);
}

void FTopologyScriptSpec::TestStageInTransaction()
{
	TestTrue(TEXT("The transaction records the stage's cluster"), DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(GetStageCluster()));
}

void FTopologyScriptSpec::ExpectRaise(FName Function, TFunction<void(DisplayClusterScriptTestUtils::FScriptCallParams&)> SetParams, const FString& ExpectedText)
{
	using namespace UE::DisplayCluster::Script::TopologyTests;

	DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, Function);
	if (Params.GetFunction() == nullptr)
	{
		AddError(FString::Printf(TEXT("%s is not a UFunction of the Configurator subsystem"), *Function.ToString()));
		return;
	}

	if (SetParams)
	{
		SetParams(Params);
	}

	const FString TopologyBefore = DescribeTopology(GetAssetCluster());
	const int32 NumTransactionsBefore = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();

	FString Error;
	const bool bRaised = DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error);

	TestTrue(FString::Printf(TEXT("%s raised"), *Function.ToString()), bRaised);
	TestTrue(FString::Printf(TEXT("%s's error '%s' contains '%s'"), *Function.ToString(), *Error, *ExpectedText), Error.Contains(ExpectedText));
	TestEqual(FString::Printf(TEXT("%s recorded no transaction"), *Function.ToString()), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactionsBefore);
	TestEqual(FString::Printf(TEXT("%s left the asset unchanged"), *Function.ToString()), DescribeTopology(GetAssetCluster()), TopologyBefore);
}

void FTopologyScriptSpec::Define()
{
	using namespace UE::DisplayCluster::Script::TopologyTests;
	using DisplayClusterScriptTestUtils::FScriptCallParams;

	AfterEach([this]()
	{
		DisplayClusterScriptTestUtils::ResetTransactions();

		if (ChildBlueprint)
		{
			DisplayClusterTestUtils::CleanUpAssetAndPackage(ChildBlueprint);
			ChildBlueprint = nullptr;
		}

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

		Stage = nullptr;
		CameraNode = nullptr;
		Subsystem = nullptr;
	});

	Describe("AddClusterNode", [this]()
	{
		It("adds a primary node with a 1920x1080 window and a host layout, to the asset and the stage", [this]()
		{
			if (!CreateAsset(0, 0) || !PlaceStage())
			{
				return;
			}

			UDisplayClusterConfigurationClusterNode* Returned = nullptr;
			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, &Returned]()
				{
					Returned = Subsystem->AddClusterNode(Blueprint, TEXT("Node_A"), TEXT("10.0.0.1"));
				},
				[this]()
				{
					TestFalse(TEXT("Undo removed the node from the asset"), HasNode(GetAssetCluster(), TEXT("Node_A")));
					TestFalse(TEXT("Undo removed the node from the stage"), HasNode(GetStageCluster(), TEXT("Node_A")));
					TestTrue(TEXT("Undo cleared the primary node"), GetPrimaryNodeId(GetAssetCluster()).IsEmpty());
				},
				[this, &Returned]()
				{
					UDisplayClusterConfigurationCluster* Cluster = GetAssetCluster();
					UDisplayClusterConfigurationClusterNode* Node = FindNode(Cluster, TEXT("Node_A"));
					if (Node == nullptr)
					{
						AddError(TEXT("The asset has no Node_A"));
						return;
					}

					TestTrue(TEXT("The returned object is the asset's node"), Returned == Node);
					TestEqual(TEXT("Host"), Node->Host, FString(TEXT("10.0.0.1")));
					TestEqual(TEXT("Window X"), Node->WindowRect.X, 0);
					TestEqual(TEXT("Window Y"), Node->WindowRect.Y, 0);
					TestEqual(TEXT("Window width"), Node->WindowRect.W, 1920);
					TestEqual(TEXT("Window height"), Node->WindowRect.H, 1080);
					TestEqual(TEXT("The first node is the primary node"), GetPrimaryNodeId(Cluster), FString(TEXT("Node_A")));
					TestTrue(TEXT("The host has a layout"), HasLayout(Cluster, TEXT("10.0.0.1")));
					TestTrue(TEXT("The stage has the node"), HasNode(GetStageCluster(), TEXT("Node_A")));
					TestEqual(TEXT("The stage follows the primary node"), GetPrimaryNodeId(GetStageCluster()), FString(TEXT("Node_A")));
					TestStageInTransaction();
				});
		});

		It("keeps the existing primary node", [this]()
		{
			if (!CreateAsset(1, 0) || !PlaceStage())
			{
				return;
			}

			UDisplayClusterConfigurationClusterNode* Node = Subsystem->AddClusterNode(Blueprint, TEXT("Node_B"));
			TestNotNull(TEXT("The node was added"), Node);
			TestEqual(TEXT("The primary node didn't change"), GetPrimaryNodeId(GetAssetCluster()), FString(TEXT("Node_0")));
			if (Node != nullptr)
			{
				TestEqual(TEXT("The default host"), Node->Host, FString(TEXT("127.0.0.1")));
			}
		});
	});

	Describe("RemoveClusterNode", [this]()
	{
		It("removes the node, its viewports and every reference to them, and reassigns the primary node", [this]()
		{
			if (!CreateAsset(2, 1) || !AddReferences() || !PlaceStage())
			{
				return;
			}

			// A layout for the removed node's host, which no other node uses
			UE::DisplayClusterConfiguratorClusterUtils::FindOrCreateHostDisplayData(GetAssetCluster(), TEXT("10.0.0.1"));
			DisplayClusterScriptTestUtils::ResetTransactions();

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this]()
				{
					Subsystem->RemoveClusterNode(Blueprint, TEXT("Node_0"));
				},
				[this]()
				{
					TestTrue(TEXT("Undo restored the node"), HasNode(GetAssetCluster(), TEXT("Node_0")));
					TestTrue(TEXT("Undo restored the stage's node"), HasNode(GetStageCluster(), TEXT("Node_0")));
					TestEqual(TEXT("Undo restored the primary node"), GetPrimaryNodeId(GetAssetCluster()), FString(TEXT("Node_0")));
					TestTrue(TEXT("Undo restored the host layout"), HasLayout(GetAssetCluster(), TEXT("10.0.0.1")));
					TestReferences(TEXT("after undo"), TEXT("Node_0,Node_1"), TEXT("VP_0,VP_1"));
				},
				[this]()
				{
					UDisplayClusterConfigurationCluster* Cluster = GetAssetCluster();
					UDisplayClusterConfigurationCluster* StageCluster = GetStageCluster();
					TestFalse(TEXT("The asset has no Node_0"), HasNode(Cluster, TEXT("Node_0")));
					TestFalse(TEXT("The stage has no Node_0"), HasNode(StageCluster, TEXT("Node_0")));
					TestEqual(TEXT("The remaining node is primary"), GetPrimaryNodeId(Cluster), FString(TEXT("Node_1")));
					TestEqual(TEXT("The stage's primary node follows"), GetPrimaryNodeId(StageCluster), FString(TEXT("Node_1")));
					TestFalse(TEXT("The unused host layout is removed"), HasLayout(Cluster, TEXT("10.0.0.1")));
					TestReferences(TEXT("after remove"), TEXT("Node_1"), TEXT("VP_1"));
					TestStageInTransaction();
				});
		});
	});

	Describe("RenameClusterNode", [this]()
	{
		It("renames the node and every reference to it, including the primary node id", [this]()
		{
			if (!CreateAsset(2, 1) || !AddReferences() || !PlaceStage())
			{
				return;
			}

			UDisplayClusterConfigurationClusterNode* Returned = nullptr;
			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, &Returned]()
				{
					Returned = Subsystem->RenameClusterNode(Blueprint, TEXT("Node_0"), TEXT("Node_P"));
				},
				[this]()
				{
					TestTrue(TEXT("Undo restored the old id"), HasNode(GetAssetCluster(), TEXT("Node_0")));
					TestFalse(TEXT("Undo removed the new id"), HasNode(GetAssetCluster(), TEXT("Node_P")));
					TestEqual(TEXT("Undo restored the primary node"), GetPrimaryNodeId(GetAssetCluster()), FString(TEXT("Node_0")));
					TestReferences(TEXT("after undo"), TEXT("Node_0,Node_1"), TEXT("VP_0,VP_1"));
				},
				[this, &Returned]()
				{
					UDisplayClusterConfigurationCluster* Cluster = GetAssetCluster();
					TestFalse(TEXT("The old id is gone"), HasNode(Cluster, TEXT("Node_0")));
					TestTrue(TEXT("The returned object is the renamed node"), Returned != nullptr && FindNode(Cluster, TEXT("Node_P")) == Returned);
					TestEqual(TEXT("The primary node id is renamed"), GetPrimaryNodeId(Cluster), FString(TEXT("Node_P")));
					TestTrue(TEXT("The stage has the renamed node"), HasNode(GetStageCluster(), TEXT("Node_P")));
					TestFalse(TEXT("The stage has no Node_0"), HasNode(GetStageCluster(), TEXT("Node_0")));
					TestEqual(TEXT("The stage's primary node id is renamed"), GetPrimaryNodeId(GetStageCluster()), FString(TEXT("Node_P")));
					TestReferences(TEXT("after rename"), TEXT("Node_P,Node_1"), TEXT("VP_0,VP_1"));
					TestStageInTransaction();
				});
		});
	});

	Describe("DuplicateClusterNode", [this]()
	{
		It("copies the node with uniquely named viewports, not as primary and not in reference lists", [this]()
		{
			if (!CreateAsset(2, 1) || !AddReferences() || !PlaceStage())
			{
				return;
			}

			UDisplayClusterConfigurationClusterNode* Returned = nullptr;
			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, &Returned]()
				{
					Returned = Subsystem->DuplicateClusterNode(Blueprint, TEXT("Node_0"), TEXT("Node_C"));
				},
				[this]()
				{
					TestFalse(TEXT("Undo removed the copy"), HasNode(GetAssetCluster(), TEXT("Node_C")));
					TestFalse(TEXT("Undo removed the stage's copy"), HasNode(GetStageCluster(), TEXT("Node_C")));
				},
				[this, &Returned]()
				{
					UDisplayClusterConfigurationCluster* Cluster = GetAssetCluster();
					UDisplayClusterConfigurationClusterNode* Copy = FindNode(Cluster, TEXT("Node_C"));
					if (Copy == nullptr)
					{
						AddError(TEXT("The asset has no Node_C"));
						return;
					}

					TestTrue(TEXT("The returned object is the copy"), Returned == Copy);
					TArray<FString> CopiedViewportIds;
					Copy->Viewports.GenerateKeyArray(CopiedViewportIds);
					TestEqual(TEXT("The copy's viewport has a new unique id"), Join(CopiedViewportIds), FString(TEXT("VP_2")));
					TestTrue(TEXT("The original keeps its viewport"), FindNode(Cluster, TEXT("Node_0")) != nullptr && HasViewport(Cluster, TEXT("Node_0"), TEXT("VP_0")));
					TestEqual(TEXT("The copy isn't primary"), GetPrimaryNodeId(Cluster), FString(TEXT("Node_0")));
					TestEqual(TEXT("The copy keeps the host"), Copy->Host, FString(TEXT("10.0.0.1")));
					TestTrue(TEXT("The stage has the copy"), HasNode(GetStageCluster(), TEXT("Node_C")));
					TestReferences(TEXT("after duplicate"), TEXT("Node_0,Node_1"), TEXT("VP_0,VP_1"));
					TestStageInTransaction();
				});
		});
	});

	Describe("SetPrimaryNode", [this]()
	{
		It("changes the primary node of the asset and the stage", [this]()
		{
			if (!CreateAsset(2, 0) || !PlaceStage())
			{
				return;
			}

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this]()
				{
					Subsystem->SetPrimaryNode(Blueprint, TEXT("Node_1"));
				},
				[this]()
				{
					TestEqual(TEXT("Undo restored the primary node"), GetPrimaryNodeId(GetAssetCluster()), FString(TEXT("Node_0")));
					TestEqual(TEXT("Undo restored the stage's primary node"), GetPrimaryNodeId(GetStageCluster()), FString(TEXT("Node_0")));
				},
				[this]()
				{
					TestEqual(TEXT("The primary node changed"), GetPrimaryNodeId(GetAssetCluster()), FString(TEXT("Node_1")));
					TestEqual(TEXT("The stage's primary node changed"), GetPrimaryNodeId(GetStageCluster()), FString(TEXT("Node_1")));
					TestStageInTransaction();
				});

			const int32 NumTransactions = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();
			Subsystem->SetPrimaryNode(Blueprint, TEXT("Node_1"));
			TestEqual(TEXT("Setting the current primary node again records nothing"), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactions);
		});
	});

	Describe("AddViewport", [this]()
	{
		It("adds a viewport covering the node's window, to the asset and the stage", [this]()
		{
			if (!CreateAsset(1, 0))
			{
				return;
			}

			UDisplayClusterConfigurationClusterNode* Node = FindNode(GetAssetCluster(), TEXT("Node_0"));
			if (Node == nullptr)
			{
				AddError(TEXT("The asset has no Node_0"));
				return;
			}
			Node->WindowRect = FDisplayClusterConfigurationRectangle(100, 50, 2560, 1440);

			if (!PlaceStage())
			{
				return;
			}

			UDisplayClusterConfigurationViewport* Returned = nullptr;
			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, &Returned]()
				{
					Returned = Subsystem->AddViewport(Blueprint, TEXT("Node_0"), TEXT("VP_A"));
				},
				[this]()
				{
					TestFalse(TEXT("Undo removed the viewport"), HasViewport(GetAssetCluster(), TEXT("Node_0"), TEXT("VP_A")));
					TestFalse(TEXT("Undo removed the stage's viewport"), HasViewport(GetStageCluster(), TEXT("Node_0"), TEXT("VP_A")));
				},
				[this, &Returned]()
				{
					UDisplayClusterConfigurationViewport* Viewport = FindViewport(GetAssetCluster(), TEXT("Node_0"), TEXT("VP_A"));
					if (Viewport == nullptr)
					{
						AddError(TEXT("The asset has no VP_A"));
						return;
					}

					TestTrue(TEXT("The returned object is the asset's viewport"), Returned == Viewport);
					TestEqual(TEXT("Region X"), Viewport->Region.X, 0);
					TestEqual(TEXT("Region Y"), Viewport->Region.Y, 0);
					TestEqual(TEXT("Region width is the window's"), Viewport->Region.W, 2560);
					TestEqual(TEXT("Region height is the window's"), Viewport->Region.H, 1440);
					TestTrue(TEXT("The stage has the viewport"), HasViewport(GetStageCluster(), TEXT("Node_0"), TEXT("VP_A")));
					TestStageInTransaction();
				});
		});
	});

	Describe("RemoveViewport", [this]()
	{
		It("removes the viewport and every reference to it", [this]()
		{
			if (!CreateAsset(2, 1) || !AddReferences() || !PlaceStage())
			{
				return;
			}

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this]()
				{
					Subsystem->RemoveViewport(Blueprint, TEXT("VP_0"));
				},
				[this]()
				{
					TestTrue(TEXT("Undo restored the viewport"), HasViewport(GetAssetCluster(), TEXT("Node_0"), TEXT("VP_0")));
					TestReferences(TEXT("after undo"), TEXT("Node_0,Node_1"), TEXT("VP_0,VP_1"));
				},
				[this]()
				{
					TestFalse(TEXT("The asset has no VP_0"), HasViewport(GetAssetCluster(), TEXT("Node_0"), TEXT("VP_0")));
					TestFalse(TEXT("The stage has no VP_0"), HasViewport(GetStageCluster(), TEXT("Node_0"), TEXT("VP_0")));
					TestReferences(TEXT("after remove"), TEXT("Node_0,Node_1"), TEXT("VP_1"));
					TestStageInTransaction();
				});
		});
	});

	Describe("RenameViewport", [this]()
	{
		It("renames the viewport and every reference to it", [this]()
		{
			if (!CreateAsset(2, 1) || !AddReferences() || !PlaceStage())
			{
				return;
			}

			UDisplayClusterConfigurationViewport* Returned = nullptr;
			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, &Returned]()
				{
					Returned = Subsystem->RenameViewport(Blueprint, TEXT("VP_0"), TEXT("VP_Main"));
				},
				[this]()
				{
					TestTrue(TEXT("Undo restored the old id"), HasViewport(GetAssetCluster(), TEXT("Node_0"), TEXT("VP_0")));
					TestReferences(TEXT("after undo"), TEXT("Node_0,Node_1"), TEXT("VP_0,VP_1"));
				},
				[this, &Returned]()
				{
					TestFalse(TEXT("The old id is gone"), HasViewport(GetAssetCluster(), TEXT("Node_0"), TEXT("VP_0")));
					TestTrue(TEXT("The returned object is the renamed viewport"), Returned != nullptr && FindViewport(GetAssetCluster(), TEXT("Node_0"), TEXT("VP_Main")) == Returned);
					TestTrue(TEXT("The stage has the renamed viewport"), HasViewport(GetStageCluster(), TEXT("Node_0"), TEXT("VP_Main")));
					TestReferences(TEXT("after rename"), TEXT("Node_0,Node_1"), TEXT("VP_Main,VP_1"));
					TestStageInTransaction();
				});
		});
	});

	Describe("MoveViewport", [this]()
	{
		It("moves the viewport with its id and settings to another node", [this]()
		{
			if (!CreateAsset(2, 1) || !AddReferences())
			{
				return;
			}

			UDisplayClusterConfigurationViewport* Original = FindViewport(GetAssetCluster(), TEXT("Node_0"), TEXT("VP_0"));
			if (Original == nullptr)
			{
				AddError(TEXT("The asset has no VP_0"));
				return;
			}
			Original->Region = FDisplayClusterConfigurationRectangle(17, 23, 640, 480);

			if (!PlaceStage())
			{
				return;
			}

			UDisplayClusterConfigurationViewport* Returned = nullptr;
			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, &Returned]()
				{
					Returned = Subsystem->MoveViewport(Blueprint, TEXT("VP_0"), TEXT("Node_1"));
				},
				[this]()
				{
					TestTrue(TEXT("Undo moved the viewport back"), HasViewport(GetAssetCluster(), TEXT("Node_0"), TEXT("VP_0")));
					TestFalse(TEXT("Undo removed it from the new node"), HasViewport(GetAssetCluster(), TEXT("Node_1"), TEXT("VP_0")));
				},
				[this, &Returned]()
				{
					UDisplayClusterConfigurationViewport* Moved = FindViewport(GetAssetCluster(), TEXT("Node_1"), TEXT("VP_0"));
					if (Moved == nullptr)
					{
						AddError(TEXT("Node_1 has no VP_0"));
						return;
					}

					TestTrue(TEXT("The returned object is the moved viewport"), Returned == Moved);
					TestFalse(TEXT("The old node no longer has it"), HasViewport(GetAssetCluster(), TEXT("Node_0"), TEXT("VP_0")));
					TestEqual(TEXT("The region is kept"), Moved->Region.X, 17);
					TestEqual(TEXT("The region size is kept"), Moved->Region.W, 640);
					TestTrue(TEXT("The stage's Node_1 has the viewport"), HasViewport(GetStageCluster(), TEXT("Node_1"), TEXT("VP_0")));
					TestFalse(TEXT("The stage's Node_0 no longer has it"), HasViewport(GetStageCluster(), TEXT("Node_0"), TEXT("VP_0")));
					TestReferences(TEXT("after move"), TEXT("Node_0,Node_1"), TEXT("VP_0,VP_1"));
					TestStageInTransaction();
				});
		});
	});

	Describe("GetViewport", [this]()
	{
		It("finds a viewport by id alone without recording a transaction", [this]()
		{
			if (!CreateAsset(2, 1) || !PlaceStage())
			{
				return;
			}

			const int32 NumTransactions = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();
			UDisplayClusterConfigurationViewport* Viewport = Subsystem->GetViewport(Blueprint, TEXT("VP_1"));
			TestTrue(TEXT("It is Node_1's VP_1"), Viewport != nullptr && FindViewport(GetAssetCluster(), TEXT("Node_1"), TEXT("VP_1")) == Viewport);
			TestEqual(TEXT("No transaction"), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactions);
		});
	});

	Describe("GetHosts", [this]()
	{
		It("lists distinct hosts in node order", [this]()
		{
			if (!CreateAsset(3, 0))
			{
				return;
			}

			SetAssetHost(TEXT("Node_0"), TEXT("10.0.0.2"));
			SetAssetHost(TEXT("Node_1"), TEXT("10.0.0.1"));
			SetAssetHost(TEXT("Node_2"), TEXT("10.0.0.2"));

			TestEqual(TEXT("Hosts"), Join(Subsystem->GetHosts(Blueprint)), FString(TEXT("10.0.0.2,10.0.0.1")));
		});
	});

	Describe("GetHostDisplayData", [this]()
	{
		It("creates the host layout once, as an undoable change", [this]()
		{
			if (!CreateAsset(1, 0) || !PlaceStage())
			{
				return;
			}

			UDisplayClusterConfigurationHostDisplayData* Created = nullptr;
			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, &Created]()
				{
					Created = Subsystem->GetHostDisplayData(Blueprint, TEXT("10.0.0.1"));
				},
				[this]()
				{
					TestFalse(TEXT("Undo removed the layout"), HasLayout(GetAssetCluster(), TEXT("10.0.0.1")));
				},
				[this, &Created]()
				{
					TestTrue(TEXT("The layout exists and was returned"), Created != nullptr && GetLayout(GetAssetCluster(), TEXT("10.0.0.1")) == Created);
				});

			const int32 NumTransactions = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();
			UDisplayClusterConfigurationHostDisplayData* Again = Subsystem->GetHostDisplayData(Blueprint, TEXT("10.0.0.1"));
			TestTrue(TEXT("The second call returns the same layout"), Again != nullptr && Again == GetLayout(GetAssetCluster(), TEXT("10.0.0.1")));
			TestEqual(TEXT("The second call records no transaction"), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactions);
		});
	});

	Describe("RenameHost", [this]()
	{
		It("moves every node on the host and keeps the host's layout", [this]()
		{
			if (!CreateAsset(3, 0))
			{
				return;
			}

			UDisplayClusterConfigurationCluster* Cluster = GetAssetCluster();
			SetAssetHost(TEXT("Node_1"), TEXT("10.0.0.1"));
			UDisplayClusterConfigurationHostDisplayData* Layout = UE::DisplayClusterConfiguratorClusterUtils::FindOrCreateHostDisplayData(Cluster, TEXT("10.0.0.1"));
			if (Layout == nullptr || !PlaceStage())
			{
				AddError(TEXT("Couldn't set up the host layout"));
				return;
			}
			Layout->HostName = FText::FromString(TEXT("Wall Left"));

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this]()
				{
					Subsystem->RenameHost(Blueprint, TEXT("10.0.0.1"), TEXT("10.0.0.11"));
				},
				[this, Layout]()
				{
					TestEqual(TEXT("Undo restored Node_0's host"), GetHost(GetAssetCluster(), TEXT("Node_0")), FString(TEXT("10.0.0.1")));
					TestTrue(TEXT("Undo restored the layout's key"), GetLayout(GetAssetCluster(), TEXT("10.0.0.1")) == Layout);
					TestEqual(TEXT("Undo restored the stage's host"), GetHost(GetStageCluster(), TEXT("Node_0")), FString(TEXT("10.0.0.1")));
				},
				[this, Layout]()
				{
					UDisplayClusterConfigurationCluster* AssetCluster = GetAssetCluster();
					TestEqual(TEXT("Node_0 moved"), GetHost(AssetCluster, TEXT("Node_0")), FString(TEXT("10.0.0.11")));
					TestEqual(TEXT("Node_1 moved"), GetHost(AssetCluster, TEXT("Node_1")), FString(TEXT("10.0.0.11")));
					TestEqual(TEXT("Node_2 stayed"), GetHost(AssetCluster, TEXT("Node_2")), FString(TEXT("10.0.0.3")));
					TestFalse(TEXT("The old key is gone"), HasLayout(AssetCluster, TEXT("10.0.0.1")));
					TestTrue(TEXT("The layout moved to the new key"), GetLayout(AssetCluster, TEXT("10.0.0.11")) == Layout);
					TestEqual(TEXT("The layout is kept"), Layout ? Layout->HostName.ToString() : FString(), FString(TEXT("Wall Left")));
					TestEqual(TEXT("The stage's node follows"), GetHost(GetStageCluster(), TEXT("Node_0")), FString(TEXT("10.0.0.11")));
					TestStageInTransaction();
				});
		});
	});

	Describe("SetClusterNodeHost", [this]()
	{
		It("moves one node to a new host and removes the old host's unused layout", [this]()
		{
			if (!CreateAsset(2, 0))
			{
				return;
			}

			UE::DisplayClusterConfiguratorClusterUtils::FindOrCreateHostDisplayData(GetAssetCluster(), TEXT("10.0.0.1"));
			if (!PlaceStage())
			{
				return;
			}

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this]()
				{
					Subsystem->SetClusterNodeHost(Blueprint, TEXT("Node_0"), TEXT("10.0.0.3"));
				},
				[this]()
				{
					TestEqual(TEXT("Undo restored the host"), GetHost(GetAssetCluster(), TEXT("Node_0")), FString(TEXT("10.0.0.1")));
					TestTrue(TEXT("Undo restored the old layout"), HasLayout(GetAssetCluster(), TEXT("10.0.0.1")));
					TestFalse(TEXT("Undo removed the new layout"), HasLayout(GetAssetCluster(), TEXT("10.0.0.3")));
				},
				[this]()
				{
					UDisplayClusterConfigurationCluster* Cluster = GetAssetCluster();
					TestEqual(TEXT("The node moved"), GetHost(Cluster, TEXT("Node_0")), FString(TEXT("10.0.0.3")));
					TestTrue(TEXT("The target host has a layout"), HasLayout(Cluster, TEXT("10.0.0.3")));
					TestFalse(TEXT("The unused old layout is removed"), HasLayout(Cluster, TEXT("10.0.0.1")));
					TestEqual(TEXT("The stage's node follows"), GetHost(GetStageCluster(), TEXT("Node_0")), FString(TEXT("10.0.0.3")));
					TestStageInTransaction();
				});
		});
	});

	Describe("RemoveHost", [this]()
	{
		It("removes every node on the host with their references", [this]()
		{
			if (!CreateAsset(3, 1))
			{
				return;
			}

			SetAssetHost(TEXT("Node_1"), TEXT("10.0.0.1"));
			if (!AddReferences() || !PlaceStage())
			{
				return;
			}

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this]()
				{
					Subsystem->RemoveHost(Blueprint, TEXT("10.0.0.1"));
				},
				[this]()
				{
					TestEqual(TEXT("Undo restored the nodes"), GetNumNodes(GetAssetCluster()), 3);
					TestEqual(TEXT("Undo restored the stage's nodes"), GetNumNodes(GetStageCluster()), 3);
					TestReferences(TEXT("after undo"), TEXT("Node_0,Node_1,Node_2"), TEXT("VP_0,VP_1,VP_2"));
				},
				[this]()
				{
					UDisplayClusterConfigurationCluster* Cluster = GetAssetCluster();
					TArray<FString> NodeIds;
					if (Cluster != nullptr)
					{
						Cluster->Nodes.GenerateKeyArray(NodeIds);
					}
					TestEqual(TEXT("Only Node_2 remains"), Join(NodeIds), FString(TEXT("Node_2")));
					TestEqual(TEXT("Node_2 is primary"), GetPrimaryNodeId(Cluster), FString(TEXT("Node_2")));
					TestEqual(TEXT("The stage has only Node_2"), GetNumNodes(GetStageCluster()), 1);
					TestEqual(TEXT("The stage's primary node follows"), GetPrimaryNodeId(GetStageCluster()), FString(TEXT("Node_2")));
					TestReferences(TEXT("after remove"), TEXT("Node_2"), TEXT("VP_2"));
					TestStageInTransaction();
				});
		});
	});

	Describe("Errors", [this]()
	{
		BeforeEach([this]()
		{
			if (CreateAsset(2, 1))
			{
				PlaceStage();
			}
		});

		It("raise for a null Blueprint", [this]()
		{
			const TArray<FName> Functions = {
				TEXT("AddClusterNode"), TEXT("RemoveClusterNode"), TEXT("RenameClusterNode"), TEXT("DuplicateClusterNode"), TEXT("SetPrimaryNode"),
				TEXT("AddViewport"), TEXT("RemoveViewport"), TEXT("RenameViewport"), TEXT("MoveViewport"), TEXT("GetViewport"),
				TEXT("GetHosts"), TEXT("GetHostDisplayData"), TEXT("RenameHost"), TEXT("SetClusterNodeHost"), TEXT("RemoveHost") };
			for (const FName Function : Functions)
			{
				ExpectRaise(Function, nullptr, TEXT("Blueprint is null"));
			}
		});

		It("raise for an unknown node id", [this]()
		{
			const TArray<FName> Functions = {
				TEXT("RemoveClusterNode"), TEXT("RenameClusterNode"), TEXT("DuplicateClusterNode"), TEXT("SetPrimaryNode"),
				TEXT("AddViewport"), TEXT("SetClusterNodeHost") };
			for (const FName Function : Functions)
			{
				ExpectRaise(Function, [this](FScriptCallParams& Params)
				{
					Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
					Params.Set<FString>(TEXT("NodeId"), TEXT("Nope"));
					SetStringParamIfPresent(Params, TEXT("NewNodeId"), TEXT("Node_New"));
					SetStringParamIfPresent(Params, TEXT("ViewportId"), TEXT("VP_New"));
					SetStringParamIfPresent(Params, TEXT("Host"), TEXT("10.0.0.9"));
				}, TEXT("no cluster node 'Nope'"));
			}

			ExpectRaise(TEXT("MoveViewport"), [this](FScriptCallParams& Params)
			{
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("ViewportId"), TEXT("VP_0"));
				Params.Set<FString>(TEXT("NewNodeId"), TEXT("Nope"));
			}, TEXT("no cluster node 'Nope'"));
		});

		It("raise for an unknown viewport id", [this]()
		{
			const TArray<FName> Functions = { TEXT("RemoveViewport"), TEXT("RenameViewport"), TEXT("MoveViewport"), TEXT("GetViewport") };
			for (const FName Function : Functions)
			{
				ExpectRaise(Function, [this](FScriptCallParams& Params)
				{
					Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
					Params.Set<FString>(TEXT("ViewportId"), TEXT("Nope"));
					SetStringParamIfPresent(Params, TEXT("NewViewportId"), TEXT("VP_New"));
					SetStringParamIfPresent(Params, TEXT("NewNodeId"), TEXT("Node_1"));
				}, TEXT("no viewport 'Nope'"));
			}
		});

		It("raise for an empty new id", [this]()
		{
			ExpectRaise(TEXT("AddClusterNode"), [this](FScriptCallParams& Params)
			{
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("Host"), TEXT("10.0.0.1"));
			}, TEXT("node id is empty"));

			ExpectRaise(TEXT("RenameClusterNode"), [this](FScriptCallParams& Params)
			{
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("NodeId"), TEXT("Node_0"));
			}, TEXT("node id is empty"));

			ExpectRaise(TEXT("AddViewport"), [this](FScriptCallParams& Params)
			{
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("NodeId"), TEXT("Node_0"));
			}, TEXT("viewport id is empty"));

			ExpectRaise(TEXT("RenameViewport"), [this](FScriptCallParams& Params)
			{
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("ViewportId"), TEXT("VP_0"));
			}, TEXT("viewport id is empty"));
		});

		It("raise for an invalid new id", [this]()
		{
			ExpectRaise(TEXT("AddClusterNode"), [this](FScriptCallParams& Params)
			{
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("NodeId"), TEXT("Node A.1"));
				Params.Set<FString>(TEXT("Host"), TEXT("10.0.0.1"));
			}, TEXT("is not a valid node id"));

			ExpectRaise(TEXT("DuplicateClusterNode"), [this](FScriptCallParams& Params)
			{
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("NodeId"), TEXT("Node_0"));
				Params.Set<FString>(TEXT("NewNodeId"), TEXT("Node/Copy"));
			}, TEXT("is not a valid node id"));

			ExpectRaise(TEXT("RenameViewport"), [this](FScriptCallParams& Params)
			{
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("ViewportId"), TEXT("VP_0"));
				Params.Set<FString>(TEXT("NewViewportId"), TEXT("VP:0"));
			}, TEXT("is not a valid viewport id"));
		});

		It("raise for a node id already used in the cluster", [this]()
		{
			ExpectRaise(TEXT("AddClusterNode"), [this](FScriptCallParams& Params)
			{
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("NodeId"), TEXT("Node_1"));
				Params.Set<FString>(TEXT("Host"), TEXT("10.0.0.1"));
			}, TEXT("'Node_1' is already used"));

			// Node ids compare case-insensitively, as the cluster's map does
			ExpectRaise(TEXT("AddClusterNode"), [this](FScriptCallParams& Params)
			{
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("NodeId"), TEXT("node_1"));
				Params.Set<FString>(TEXT("Host"), TEXT("10.0.0.1"));
			}, TEXT("is already used"));

			ExpectRaise(TEXT("RenameClusterNode"), [this](FScriptCallParams& Params)
			{
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("NodeId"), TEXT("Node_0"));
				Params.Set<FString>(TEXT("NewNodeId"), TEXT("Node_1"));
			}, TEXT("'Node_1' is already used"));
		});

		It("raise for a viewport id already used anywhere in the cluster", [this]()
		{
			ExpectRaise(TEXT("AddViewport"), [this](FScriptCallParams& Params)
			{
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("NodeId"), TEXT("Node_0"));
				Params.Set<FString>(TEXT("ViewportId"), TEXT("VP_1"));
			}, TEXT("'VP_1' is already used by node 'Node_1'"));

			ExpectRaise(TEXT("RenameViewport"), [this](FScriptCallParams& Params)
			{
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("ViewportId"), TEXT("VP_0"));
				Params.Set<FString>(TEXT("NewViewportId"), TEXT("VP_1"));
			}, TEXT("'VP_1' is already used by node 'Node_1'"));
		});

		It("raise for a host no node uses", [this]()
		{
			const TArray<FName> Functions = { TEXT("GetHostDisplayData"), TEXT("RenameHost"), TEXT("RemoveHost") };
			for (const FName Function : Functions)
			{
				ExpectRaise(Function, [this](FScriptCallParams& Params)
				{
					Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
					Params.Set<FString>(TEXT("Host"), TEXT("10.9.9.9"));
					SetStringParamIfPresent(Params, TEXT("NewHost"), TEXT("10.9.9.10"));
				}, TEXT("uses the host '10.9.9.9'"));
			}
		});

		It("raise when renaming a host to a used host", [this]()
		{
			ExpectRaise(TEXT("RenameHost"), [this](FScriptCallParams& Params)
			{
				Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), Blueprint);
				Params.Set<FString>(TEXT("Host"), TEXT("10.0.0.1"));
				Params.Set<FString>(TEXT("NewHost"), TEXT("10.0.0.2"));
			}, TEXT("'10.0.0.2' is already used"));
		});
	});

	Describe("Inherited ICVFX cameras", [this]()
	{
		It("are overridden in a child asset when a renamed node is referenced, leaving the parent unchanged", [this]()
		{
			using namespace UE::DisplayCluster::Script::TopologyTests;

			if (!CreateAsset(2, 1) || !AddReferences())
			{
				return;
			}

			FKismetEditorUtilities::CompileBlueprint(Blueprint);

			static int32 ChildCounter = 0;
			const FString ChildPackageName = FString::Printf(TEXT("/Temp/TopologyScriptSpec/ChildConfig_%d"), ++ChildCounter);
			UPackage* ChildPackage = CreatePackage(*ChildPackageName);
			ChildBlueprint = Cast<UDisplayClusterBlueprint>(FKismetEditorUtilities::CreateBlueprint(Blueprint->GeneratedClass, ChildPackage,
				FPackageName::GetShortFName(ChildPackageName), BPTYPE_Normal));
			if (ChildBlueprint == nullptr)
			{
				AddError(TEXT("Couldn't create a child nDisplay Blueprint of the test asset"));
				return;
			}

			// CleanUpAssetAndPackage expects both rooted, as CreateTestConfigAsset leaves them
			ChildBlueprint->AddToRoot();
			ChildPackage->AddToRoot();
			FAssetRegistryModule::AssetCreated(ChildBlueprint);

			const FComponentKey CameraKey(CameraNode);
			auto GetChildOverride = [this, CameraKey]() -> UDisplayClusterICVFXCameraComponent*
			{
				const UInheritableComponentHandler* Handler = ChildBlueprint ? ChildBlueprint->GetInheritableComponentHandler(false) : nullptr;
				return Handler ? Cast<UDisplayClusterICVFXCameraComponent>(Handler->GetOverridenComponentTemplate(CameraKey)) : nullptr;
			};

			if (GetChildOverride() != nullptr)
			{
				AddError(TEXT("The new child asset already overrides the camera"));
				return;
			}

			DisplayClusterScriptTestUtils::ResetTransactions();
			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this]()
				{
					Subsystem->RenameClusterNode(ChildBlueprint, TEXT("Node_1"), TEXT("Node_X"));
				},
				[this, GetChildOverride]()
				{
					const UDisplayClusterICVFXCameraComponent* Override = GetChildOverride();
					TestTrue(TEXT("Undo leaves no override with the new id"), Override == nullptr
						|| Join(Override->CameraSettings.RenderSettings.Media.ClusterNodesToRenderUnboundTiles.ItemNames) == TEXT("Node_0,Node_1"));
				},
				[this, GetChildOverride]()
				{
					const UDisplayClusterICVFXCameraComponent* Override = GetChildOverride();
					if (Override == nullptr)
					{
						AddError(TEXT("The child asset doesn't override the inherited camera"));
						return;
					}

					TestEqual(TEXT("The child's camera references the renamed node"), Join(Override->CameraSettings.RenderSettings.Media.ClusterNodesToRenderUnboundTiles.ItemNames), FString(TEXT("Node_0,Node_X")));
					TestEqual(TEXT("The child's camera per-node OCIO references the renamed node"), Join(Override->CameraSettings.CameraOCIO.PerNodeOCIOProfiles.Num() == 1
						? Override->CameraSettings.CameraOCIO.PerNodeOCIOProfiles[0].ApplyOCIOToObjects : TArray<FString>()), FString(TEXT("Node_0,Node_X")));

					const UDisplayClusterICVFXCameraComponent* ParentCamera = GetCameraTemplate();
					TestTrue(TEXT("The parent's camera is unchanged"), ParentCamera != nullptr
						&& Join(ParentCamera->CameraSettings.RenderSettings.Media.ClusterNodesToRenderUnboundTiles.ItemNames) == TEXT("Node_0,Node_1"));
				});
		});
	});

	Describe("Config Editor (ClusterUtils) path", [this]()
	{
		It("renaming or removing a node or viewport also fixes the asset's references", [this]()
		{
			if (!CreateAsset(2, 1) || !AddReferences() || !PlaceStage())
			{
				return;
			}

			UDisplayClusterConfigurationCluster* Cluster = GetAssetCluster();
			UDisplayClusterConfigurationClusterNode* Node = FindNode(Cluster, TEXT("Node_0"));
			UDisplayClusterConfigurationViewport* Viewport = FindViewport(Cluster, TEXT("Node_1"), TEXT("VP_1"));
			if (Node == nullptr || Viewport == nullptr)
			{
				AddError(TEXT("The test asset has no Node_0 or VP_1"));
				return;
			}

			TestTrue(TEXT("Renamed the node"), UE::DisplayClusterConfiguratorClusterUtils::RenameClusterNode(Node, TEXT("Node_G")));
			TestTrue(TEXT("Renamed the viewport"), UE::DisplayClusterConfiguratorClusterUtils::RenameViewport(Viewport, TEXT("VP_G")));
			TestReferencesOf(TEXT("Asset after ClusterUtils renames"), GetAssetConfig(), GetCameraTemplate(), TEXT("Node_G,Node_1"), TEXT("VP_0,VP_G"));

			UDisplayClusterConfigurationClusterNode* Renamed = FindNode(Cluster, TEXT("Node_G"));
			TestTrue(TEXT("Removed the node"), Renamed != nullptr && UE::DisplayClusterConfiguratorClusterUtils::RemoveClusterNodeFromCluster(Renamed));
			TestReferencesOf(TEXT("Asset after ClusterUtils remove"), GetAssetConfig(), GetCameraTemplate(), TEXT("Node_1"), TEXT("VP_G"));
		});
	});
}

#endif
