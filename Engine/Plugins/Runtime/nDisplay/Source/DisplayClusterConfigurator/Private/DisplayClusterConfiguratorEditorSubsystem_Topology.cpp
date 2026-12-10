// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterConfiguratorEditorSubsystem.h"
#include "DisplayClusterScriptErrors.h"

#include "Blueprints/DisplayClusterBlueprint.h"
#include "ClusterConfiguration/DisplayClusterConfiguratorClusterUtils.h"
#include "ClusterConfiguration/DisplayClusterConfiguratorReferenceFixup.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfigurationTypes_Viewport.h"
#include "DisplayClusterConfiguratorUtils.h"
#include "DisplayClusterRootActor.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "ObjectTools.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "DisplayClusterConfiguratorEditorSubsystem_Topology"

namespace UE::DisplayClusterConfiguratorTopologyScript
{
	using UE::DisplayCluster::Script::RaiseError;
	using UE::DisplayClusterConfiguratorReferenceFixup::EItemType;

	/** The asset objects every topology function works on. */
	struct FAssetContext
	{
		UDisplayClusterBlueprint* Blueprint = nullptr;
		UDisplayClusterConfigurationData* Config = nullptr;
		UDisplayClusterConfigurationCluster* Cluster = nullptr;
	};

	/** Validates the asset argument. Raises and returns false on failure. */
	bool GetAssetContext(const TCHAR* FunctionName, UDisplayClusterBlueprint* Blueprint, FAssetContext& OutContext)
	{
		if (Blueprint == nullptr)
		{
			RaiseError(FString::Printf(TEXT("%s: Blueprint is null"), FunctionName));
			return false;
		}

		UDisplayClusterConfigurationData* Config = Blueprint->GetOrLoadConfig();
		if (Config == nullptr || !IsValid(Config->Cluster))
		{
			RaiseError(FString::Printf(TEXT("%s: %s has no cluster configuration; compile the asset first"), FunctionName, *Blueprint->GetPathName()));
			return false;
		}

		OutContext.Blueprint = Blueprint;
		OutContext.Config = Config;
		OutContext.Cluster = Config->Cluster;
		return true;
	}

	UDisplayClusterConfigurationClusterNode* FindNode(const FAssetContext& Context, const FString& NodeId)
	{
		const TObjectPtr<UDisplayClusterConfigurationClusterNode>* Node = Context.Cluster->Nodes.Find(NodeId);
		return (Node != nullptr && IsValid(*Node)) ? Node->Get() : nullptr;
	}

	/** Finds an existing node. Raises and returns null if it doesn't exist. */
	UDisplayClusterConfigurationClusterNode* FindNodeChecked(const TCHAR* FunctionName, const FAssetContext& Context, const FString& NodeId)
	{
		UDisplayClusterConfigurationClusterNode* Node = FindNode(Context, NodeId);
		if (Node == nullptr)
		{
			RaiseError(FString::Printf(TEXT("%s: %s has no cluster node '%s'"), FunctionName, *Context.Blueprint->GetName(), *NodeId));
		}
		return Node;
	}

	/** Finds an existing viewport anywhere in the cluster. Raises and returns null if it doesn't exist. */
	UDisplayClusterConfigurationViewport* FindViewportChecked(const TCHAR* FunctionName, const FAssetContext& Context, const FString& ViewportId, FString* OutNodeId = nullptr)
	{
		UDisplayClusterConfigurationViewport* Viewport = UE::DisplayClusterConfiguratorReferenceFixup::FindViewportInCluster(Context.Cluster, ViewportId, OutNodeId);
		if (Viewport == nullptr)
		{
			RaiseError(FString::Printf(TEXT("%s: %s has no viewport '%s'"), FunctionName, *Context.Blueprint->GetName(), *ViewportId));
		}
		return Viewport;
	}

	/** Checks a caller-chosen id: not empty, and unchanged by the object name sanitizer. Raises and returns false otherwise. */
	bool ValidateIdFormat(const TCHAR* FunctionName, const TCHAR* What, const FString& Id)
	{
		if (Id.IsEmpty())
		{
			RaiseError(FString::Printf(TEXT("%s: the %s is empty"), FunctionName, What));
			return false;
		}

		const FString SanitizedId = ObjectTools::SanitizeObjectName(Id);
		if (!SanitizedId.Equals(Id, ESearchCase::CaseSensitive))
		{
			RaiseError(FString::Printf(TEXT("%s: '%s' is not a valid %s: it contains characters that object names can't contain (a valid id would be '%s')"),
				FunctionName, *Id, What, *SanitizedId));
			return false;
		}

		return true;
	}

	/** A new node id must be well formed and unused in the cluster (ids compare case-insensitively). */
	bool ValidateNewNodeId(const TCHAR* FunctionName, const FAssetContext& Context, const FString& NodeId)
	{
		if (!ValidateIdFormat(FunctionName, TEXT("node id"), NodeId))
		{
			return false;
		}

		if (Context.Cluster->Nodes.Contains(NodeId))
		{
			RaiseError(FString::Printf(TEXT("%s: the node id '%s' is already used in %s"), FunctionName, *NodeId, *Context.Blueprint->GetName()));
			return false;
		}

		return true;
	}

	/** A new viewport id must be well formed and unused by every node of the cluster. */
	bool ValidateNewViewportId(const TCHAR* FunctionName, const FAssetContext& Context, const FString& ViewportId)
	{
		if (!ValidateIdFormat(FunctionName, TEXT("viewport id"), ViewportId))
		{
			return false;
		}

		FString UsingNodeId;
		if (UE::DisplayClusterConfiguratorReferenceFixup::FindViewportInCluster(Context.Cluster, ViewportId, &UsingNodeId) != nullptr)
		{
			RaiseError(FString::Printf(TEXT("%s: the viewport id '%s' is already used by node '%s' (viewport ids are unique across the cluster)"),
				FunctionName, *ViewportId, *UsingNodeId));
			return false;
		}

		return true;
	}

	bool IsHostUsed(const FAssetContext& Context, const FString& Host, const UDisplayClusterConfigurationClusterNode* IgnoredNode = nullptr)
	{
		for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodePair : Context.Cluster->Nodes)
		{
			if (IsValid(NodePair.Value) && NodePair.Value != IgnoredNode && NodePair.Value->Host == Host)
			{
				return true;
			}
		}
		return false;
	}

	/** Raises and returns false if no node uses Host. */
	bool ValidateUsedHost(const TCHAR* FunctionName, const FAssetContext& Context, const FString& Host)
	{
		if (Host.IsEmpty() || !IsHostUsed(Context, Host))
		{
			RaiseError(FString::Printf(TEXT("%s: no cluster node of %s uses the host '%s'"), FunctionName, *Context.Blueprint->GetName(), *Host));
			return false;
		}
		return true;
	}

	/**
	 * The ClusterUtils add and rename functions rename an object to the requested id under Outer. An object left there by an
	 * undo would make that rename fatal or change the id, so move it out of the way. Raises if the name is held by an object
	 * of another class.
	 */
	bool FreeObjectName(const TCHAR* FunctionName, UObject* Outer, const FString& Name, const UClass* ExpectedClass)
	{
		UObject* Existing = FindObject<UObject>(Outer, *Name);
		if (Existing == nullptr)
		{
			return true;
		}

		if (!Existing->IsA(ExpectedClass))
		{
			RaiseError(FString::Printf(TEXT("%s: '%s' is the name of another object (%s) in %s; choose another id"),
				FunctionName, *Name, *Existing->GetClass()->GetName(), *Outer->GetName()));
			return false;
		}

		// A garbage object can't be recorded; the new transaction discards the redo history that could restore it
		ERenameFlags RenameFlags = REN_DontCreateRedirectors | REN_DoNotDirty;
		if (!IsValid(Existing))
		{
			RenameFlags |= REN_NonTransactional;
		}
		Existing->Rename(nullptr, GetTransientPackage(), RenameFlags);
		return true;
	}

	/** Sets a node's host as the details panel does, so listeners (the Output Mapping view) update. */
	void SetNodeHost(UDisplayClusterConfigurationClusterNode* Node, const FString& NewHost)
	{
		FProperty* HostProperty = FindFProperty<FProperty>(UDisplayClusterConfigurationClusterNode::StaticClass(), GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationClusterNode, Host));
		if (HostProperty == nullptr)
		{
			Node->Modify();
			Node->Host = NewHost;
			return;
		}

		FEditPropertyChain PropertyChain;
		PropertyChain.AddHead(HostProperty);
		PropertyChain.SetActivePropertyNode(HostProperty);
		PropertyChain.SetActiveMemberPropertyNode(HostProperty);

		// PreEditChange calls Modify()
		Node->PreEditChange(PropertyChain);
		Node->Host = NewHost;

		FPropertyChangedEvent PropertyChangedEvent(HostProperty, EPropertyChangeType::ValueSet);
		FPropertyChangedChainEvent PropertyChangedChainEvent(PropertyChain, PropertyChangedEvent);
		Node->PostEditChangeChainProperty(PropertyChangedChainEvent);
	}

	/** Removes a host's Output Mapping layout, as RemoveUnusedHostDisplayData does for unused hosts. */
	void RemoveHostDisplayData(UDisplayClusterConfigurationCluster* Cluster, const FString& Host)
	{
		if (!Cluster->HostDisplayData.Contains(Host))
		{
			return;
		}

		Cluster->Modify();
		if (UDisplayClusterConfigurationHostDisplayData* HostData = Cluster->HostDisplayData.FindRef(Host))
		{
			HostData->Modify();
			HostData->MarkAsGarbage();
		}
		Cluster->HostDisplayData.Remove(Host);
	}

	/**
	 * The stages (root actors) of an asset placed in loaded editor worlds and in game worlds outside play sessions (as the
	 * automation tests create). PIE copies and preview scenes (the Config Editor's own preview) are not included.
	 */
	TArray<ADisplayClusterRootActor*> FindPlacedStages(UDisplayClusterBlueprint* Blueprint)
	{
		TArray<ADisplayClusterRootActor*> Stages;

		UClass* GeneratedClass = nullptr;
		if (Blueprint)
		{
			GeneratedClass = Blueprint->GeneratedClass;
		}

		if (GEngine == nullptr || GeneratedClass == nullptr)
		{
			return Stages;
		}

		for (const FWorldContext& WorldContext : GEngine->GetWorldContexts())
		{
			UWorld* World = WorldContext.World();
			if (World == nullptr || (WorldContext.WorldType != EWorldType::Editor && WorldContext.WorldType != EWorldType::Game))
			{
				continue;
			}

			for (TActorIterator<ADisplayClusterRootActor> It(World); It; ++It)
			{
				ADisplayClusterRootActor* Stage = *It;
				if (IsValid(Stage) && !Stage->IsTemplate() && Stage->GetClass()->IsChildOf(GeneratedClass))
				{
					Stages.AddUnique(Stage);
				}
			}
		}

		return Stages;
	}

	/**
	 * Applies one asset topology change to the asset's placed stages inside the caller's transaction. Construct it before
	 * changing the asset: it records the stages' config objects, because the asset's map edits can reach instances directly.
	 * Then change the asset and call Finish().
	 */
	class FStageSync
	{
	public:
		explicit FStageSync(const FAssetContext& InContext)
			: Context(InContext)
			, Stages(FindPlacedStages(InContext.Blueprint))
			, OldPrimaryNodeId(InContext.Cluster->PrimaryNode.Id)
		{
			for (ADisplayClusterRootActor* Stage : Stages)
			{
				Stage->Modify();

				UDisplayClusterConfigurationData* StageConfig = Stage->GetConfigData();
				if (StageConfig == nullptr)
				{
					continue;
				}

				StageConfig->Modify();
				if (UDisplayClusterConfigurationCluster* StageCluster = StageConfig->Cluster)
				{
					StageCluster->Modify();
					for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodePair : StageCluster->Nodes)
					{
						if (UDisplayClusterConfigurationClusterNode* StageNode = NodePair.Value)
						{
							StageNode->Modify();
							for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& ViewportPair : StageNode->Viewports)
							{
								if (UDisplayClusterConfigurationViewport* StageViewport = ViewportPair.Value)
								{
									StageViewport->Modify();
								}
							}
						}
					}
				}
			}
		}

		/** Renames (NewId set) or removes references on the stages after the asset change. */
		void AddReferenceFixup(EItemType Type, const FString& Id, const TOptional<FString>& NewId = {})
		{
			ReferenceFixups.Add({ Type, Id, NewId });
		}

		/** Changes the host of the stages' nodes that still use OldHost. */
		void AddHostChange(const FString& NodeId, const FString& OldHost, const FString& NewHost)
		{
			HostChanges.Add({ NodeId, OldHost, NewHost });
		}

		/** Syncs the stages' node and viewport maps with the asset, then applies the primary node, host and reference changes. */
		void Finish()
		{
			const FString NewPrimaryNodeId = Context.Cluster->PrimaryNode.Id;

			for (ADisplayClusterRootActor* Stage : Stages)
			{
				if (!IsValid(Stage))
				{
					continue;
				}

				// Syncs the instance node and viewport maps (PropagateDataFromDefaultConfig_Editor); through AActor, where it is public
				static_cast<AActor*>(Stage)->RerunConstructionScripts();

				UDisplayClusterConfigurationData* StageConfig = Stage->GetConfigData();
				UDisplayClusterConfigurationCluster* StageCluster = StageConfig ? StageConfig->Cluster.Get() : nullptr;
				if (StageCluster == nullptr)
				{
					continue;
				}

				// A stage that kept the asset's primary node follows it; a stage override stays
				if (!NewPrimaryNodeId.Equals(OldPrimaryNodeId, ESearchCase::CaseSensitive)
					&& StageCluster->PrimaryNode.Id.Equals(OldPrimaryNodeId, ESearchCase::CaseSensitive))
				{
					StageCluster->Modify();
					StageCluster->PrimaryNode.Id = NewPrimaryNodeId;
				}

				for (const FHostChange& HostChange : HostChanges)
				{
					UDisplayClusterConfigurationClusterNode* StageNode = StageCluster->Nodes.FindRef(HostChange.NodeId);
					if (StageNode != nullptr && StageNode->Host == HostChange.OldHost)
					{
						SetNodeHost(StageNode, HostChange.NewHost);
					}
				}

				for (const FReferenceFixup& Fixup : ReferenceFixups)
				{
					UE::DisplayClusterConfiguratorReferenceFixup::FixupStage(Stage, Fixup.Type, Fixup.Id, Fixup.NewId);
				}
			}
		}

	private:
		struct FReferenceFixup
		{
			EItemType Type;
			FString Id;
			TOptional<FString> NewId;
		};

		struct FHostChange
		{
			FString NodeId;
			FString OldHost;
			FString NewHost;
		};

		const FAssetContext& Context;
		TArray<ADisplayClusterRootActor*> Stages;
		FString OldPrimaryNodeId;
		TArray<FReferenceFixup> ReferenceFixups;
		TArray<FHostChange> HostChanges;
	};

	/** Records the asset objects that every topology change touches. */
	void ModifyAsset(const FAssetContext& Context)
	{
		Context.Blueprint->Modify();
		Context.Config->Modify();
		Context.Cluster->Modify();
	}

	void MarkAssetModified(const FAssetContext& Context, bool bIsStructuralChange)
	{
		FDisplayClusterConfiguratorUtils::MarkDisplayClusterBlueprintAsModified(Context.Blueprint, bIsStructuralChange);
		Context.Blueprint->MarkPackageDirty();
	}

	/** Raises for a ClusterUtils call that failed after validation passed, and cancels the transaction. */
	void FailInternal(const TCHAR* FunctionName, FScopedTransaction& Transaction, const FString& What)
	{
		Transaction.Cancel();
		RaiseError(FString::Printf(TEXT("%s: %s failed; the asset was not changed"), FunctionName, *What));
	}
}

UDisplayClusterConfigurationClusterNode* UDisplayClusterConfiguratorEditorSubsystem::AddClusterNode(UDisplayClusterBlueprint* Blueprint, const FString& NodeId, const FString& Host)
{
	using namespace UE::DisplayClusterConfiguratorTopologyScript;

	const TCHAR* FunctionName = TEXT("AddClusterNode");

	FAssetContext Context;
	if (!GetAssetContext(FunctionName, Blueprint, Context) || !ValidateNewNodeId(FunctionName, Context, NodeId))
	{
		return nullptr;
	}

	if (Host.IsEmpty())
	{
		RaiseError(FString::Printf(TEXT("%s: the host is empty"), FunctionName));
		return nullptr;
	}

	FScopedTransaction Transaction(LOCTEXT("AddClusterNode", "Add Cluster Node"), !GIsTransacting);
	FStageSync StageSync(Context);
	ModifyAsset(Context);

	if (!FreeObjectName(FunctionName, Context.Cluster, NodeId, UDisplayClusterConfigurationClusterNode::StaticClass()))
	{
		Transaction.Cancel();
		return nullptr;
	}

	// Built as the Config Editor's "Add Cluster Node" dialog does (CreateNewClusterNodeFromDialog)
	UDisplayClusterConfigurationClusterNode* NodeTemplate = NewObject<UDisplayClusterConfigurationClusterNode>(Blueprint, NAME_None, RF_Transactional | RF_ArchetypeObject | RF_Public);
	NodeTemplate->Host = Host;
	NodeTemplate->WindowRect = FDisplayClusterConfigurationRectangle(0, 0, 1920, 1080);

	// Moves the template to the transient package once it is copied into the cluster
	UDisplayClusterConfigurationClusterNode* NewNode = UE::DisplayClusterConfiguratorClusterUtils::AddClusterNodeToCluster(NodeTemplate, Context.Cluster, NodeId);
	if (NewNode == nullptr || FindNode(Context, NodeId) != NewNode)
	{
		FailInternal(FunctionName, Transaction, FString::Printf(TEXT("adding the node '%s'"), *NodeId));
		return nullptr;
	}

	// The first node, or the first node of a cluster that lost its primary node, becomes the primary node
	if (Context.Cluster->Nodes.Num() == 1 || FindNode(Context, Context.Cluster->PrimaryNode.Id) == nullptr)
	{
		UE::DisplayClusterConfiguratorClusterUtils::SetClusterNodeAsPrimary(NewNode);
	}

	UE::DisplayClusterConfiguratorClusterUtils::FindOrCreateHostDisplayData(Context.Cluster, Host);

	MarkAssetModified(Context, true);
	StageSync.Finish();

	return NewNode;
}

void UDisplayClusterConfiguratorEditorSubsystem::RemoveClusterNode(UDisplayClusterBlueprint* Blueprint, const FString& NodeId)
{
	using namespace UE::DisplayClusterConfiguratorTopologyScript;

	const TCHAR* FunctionName = TEXT("RemoveClusterNode");

	FAssetContext Context;
	if (!GetAssetContext(FunctionName, Blueprint, Context))
	{
		return;
	}

	UDisplayClusterConfigurationClusterNode* Node = FindNodeChecked(FunctionName, Context, NodeId);
	if (Node == nullptr)
	{
		return;
	}

	const FString Host = Node->Host;
	TArray<FString> ViewportIds;
	Node->Viewports.GenerateKeyArray(ViewportIds);

	FScopedTransaction Transaction(LOCTEXT("RemoveClusterNode", "Remove Cluster Node"), !GIsTransacting);
	FStageSync StageSync(Context);
	ModifyAsset(Context);

	// Also reassigns the primary node and removes the node's and its viewports' references from the asset
	if (!UE::DisplayClusterConfiguratorClusterUtils::RemoveClusterNodeFromCluster(Node))
	{
		FailInternal(FunctionName, Transaction, FString::Printf(TEXT("removing the node '%s'"), *NodeId));
		return;
	}

	if (!IsHostUsed(Context, Host))
	{
		RemoveHostDisplayData(Context.Cluster, Host);
	}

	StageSync.AddReferenceFixup(EItemType::ClusterNode, NodeId);
	for (const FString& ViewportId : ViewportIds)
	{
		StageSync.AddReferenceFixup(EItemType::Viewport, ViewportId);
	}

	MarkAssetModified(Context, true);
	StageSync.Finish();
}

UDisplayClusterConfigurationClusterNode* UDisplayClusterConfiguratorEditorSubsystem::RenameClusterNode(UDisplayClusterBlueprint* Blueprint, const FString& NodeId, const FString& NewNodeId)
{
	using namespace UE::DisplayClusterConfiguratorTopologyScript;

	const TCHAR* FunctionName = TEXT("RenameClusterNode");

	FAssetContext Context;
	if (!GetAssetContext(FunctionName, Blueprint, Context))
	{
		return nullptr;
	}

	UDisplayClusterConfigurationClusterNode* Node = FindNodeChecked(FunctionName, Context, NodeId);
	if (Node == nullptr || !ValidateNewNodeId(FunctionName, Context, NewNodeId))
	{
		return nullptr;
	}

	FScopedTransaction Transaction(LOCTEXT("RenameClusterNode", "Rename Cluster Node"), !GIsTransacting);
	FStageSync StageSync(Context);
	ModifyAsset(Context);

	if (!FreeObjectName(FunctionName, Context.Cluster, NewNodeId, UDisplayClusterConfigurationClusterNode::StaticClass()))
	{
		Transaction.Cancel();
		return nullptr;
	}

	// Also updates the primary node id and the asset's references
	UDisplayClusterConfigurationClusterNode* NewNode = UE::DisplayClusterConfiguratorClusterUtils::RenameClusterNode(Node, NewNodeId)
		? FindNode(Context, NewNodeId)
		: nullptr;
	if (NewNode == nullptr)
	{
		FailInternal(FunctionName, Transaction, FString::Printf(TEXT("renaming the node '%s' to '%s'"), *NodeId, *NewNodeId));
		return nullptr;
	}

	StageSync.AddReferenceFixup(EItemType::ClusterNode, NodeId, NewNodeId);

	MarkAssetModified(Context, true);
	StageSync.Finish();

	return NewNode;
}

UDisplayClusterConfigurationClusterNode* UDisplayClusterConfiguratorEditorSubsystem::DuplicateClusterNode(UDisplayClusterBlueprint* Blueprint, const FString& NodeId, const FString& NewNodeId)
{
	using namespace UE::DisplayClusterConfiguratorTopologyScript;

	const TCHAR* FunctionName = TEXT("DuplicateClusterNode");

	FAssetContext Context;
	if (!GetAssetContext(FunctionName, Blueprint, Context))
	{
		return nullptr;
	}

	UDisplayClusterConfigurationClusterNode* SourceNode = FindNodeChecked(FunctionName, Context, NodeId);
	if (SourceNode == nullptr || !ValidateNewNodeId(FunctionName, Context, NewNodeId))
	{
		return nullptr;
	}

	FScopedTransaction Transaction(LOCTEXT("DuplicateClusterNode", "Duplicate Cluster Node"), !GIsTransacting);
	FStageSync StageSync(Context);
	ModifyAsset(Context);

	if (!FreeObjectName(FunctionName, Context.Cluster, NewNodeId, UDisplayClusterConfigurationClusterNode::StaticClass()))
	{
		Transaction.Cancel();
		return nullptr;
	}

	// As the Config Editor's paste does: copy the node (and its viewports), then add the copy under the new id
	UPackage* TransientPackage = GetTransientPackage();
	UDisplayClusterConfigurationClusterNode* NodeCopy = DuplicateObject(SourceNode, TransientPackage,
		MakeUniqueObjectName(TransientPackage, UDisplayClusterConfigurationClusterNode::StaticClass()));
	UDisplayClusterConfigurationClusterNode* NewNode = nullptr;
	if (NodeCopy != nullptr)
	{
		NodeCopy->SetFlags(RF_Transactional);
		NewNode = UE::DisplayClusterConfiguratorClusterUtils::AddClusterNodeToCluster(NodeCopy, Context.Cluster, NewNodeId);
	}

	if (NewNode == nullptr || FindNode(Context, NewNodeId) != NewNode)
	{
		FailInternal(FunctionName, Transaction, FString::Printf(TEXT("copying the node '%s' to '%s'"), *NodeId, *NewNodeId));
		return nullptr;
	}

	// Viewport ids are unique across the cluster, so the copies get new ids made from the originals (VP_0 -> VP_1)
	TArray<FString> CopiedViewportIds;
	NewNode->Viewports.GenerateKeyArray(CopiedViewportIds);
	for (const FString& CopiedViewportId : CopiedViewportIds)
	{
		UDisplayClusterConfigurationViewport* CopiedViewport = NewNode->Viewports.FindRef(CopiedViewportId);
		if (!IsValid(CopiedViewport))
		{
			continue;
		}

		const FString UniqueViewportId = UE::DisplayClusterConfiguratorClusterUtils::GetUniqueNameForViewport(CopiedViewportId, NewNode);
		if (!UE::DisplayClusterConfiguratorClusterUtils::RenameViewport(CopiedViewport, UniqueViewportId))
		{
			FailInternal(FunctionName, Transaction, FString::Printf(TEXT("giving the copy of viewport '%s' a unique id"), *CopiedViewportId));
			return nullptr;
		}
	}

	MarkAssetModified(Context, true);
	StageSync.Finish();

	return NewNode;
}

void UDisplayClusterConfiguratorEditorSubsystem::SetPrimaryNode(UDisplayClusterBlueprint* Blueprint, const FString& NodeId)
{
	using namespace UE::DisplayClusterConfiguratorTopologyScript;

	const TCHAR* FunctionName = TEXT("SetPrimaryNode");

	FAssetContext Context;
	if (!GetAssetContext(FunctionName, Blueprint, Context))
	{
		return;
	}

	UDisplayClusterConfigurationClusterNode* Node = FindNodeChecked(FunctionName, Context, NodeId);
	if (Node == nullptr || UE::DisplayClusterConfiguratorClusterUtils::IsClusterNodePrimary(Node))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetPrimaryNode", "Set Primary Node"), !GIsTransacting);
	FStageSync StageSync(Context);
	ModifyAsset(Context);

	if (!UE::DisplayClusterConfiguratorClusterUtils::SetClusterNodeAsPrimary(Node))
	{
		FailInternal(FunctionName, Transaction, FString::Printf(TEXT("making '%s' the primary node"), *NodeId));
		return;
	}

	MarkAssetModified(Context, false);
	StageSync.Finish();
}

UDisplayClusterConfigurationViewport* UDisplayClusterConfiguratorEditorSubsystem::AddViewport(UDisplayClusterBlueprint* Blueprint, const FString& NodeId, const FString& ViewportId)
{
	using namespace UE::DisplayClusterConfiguratorTopologyScript;

	const TCHAR* FunctionName = TEXT("AddViewport");

	FAssetContext Context;
	if (!GetAssetContext(FunctionName, Blueprint, Context))
	{
		return nullptr;
	}

	UDisplayClusterConfigurationClusterNode* Node = FindNodeChecked(FunctionName, Context, NodeId);
	if (Node == nullptr || !ValidateNewViewportId(FunctionName, Context, ViewportId))
	{
		return nullptr;
	}

	FScopedTransaction Transaction(LOCTEXT("AddViewport", "Add Viewport"), !GIsTransacting);
	FStageSync StageSync(Context);
	ModifyAsset(Context);
	Node->Modify();

	if (!FreeObjectName(FunctionName, Node, ViewportId, UDisplayClusterConfigurationViewport::StaticClass()))
	{
		Transaction.Cancel();
		return nullptr;
	}

	// Built as the Config Editor's "Add Viewport" dialog does (CreateNewViewportFromDialog), covering the node's window
	UDisplayClusterConfigurationViewport* ViewportTemplate = NewObject<UDisplayClusterConfigurationViewport>(Blueprint, NAME_None, RF_Transactional | RF_ArchetypeObject | RF_Public);
	ViewportTemplate->Region = FDisplayClusterConfigurationRectangle(0, 0, Node->WindowRect.W, Node->WindowRect.H);

	UDisplayClusterConfigurationViewport* NewViewport = UE::DisplayClusterConfiguratorClusterUtils::AddViewportToClusterNode(ViewportTemplate, Node, ViewportId);
	if (NewViewport == nullptr || Node->Viewports.FindRef(ViewportId) != NewViewport)
	{
		FailInternal(FunctionName, Transaction, FString::Printf(TEXT("adding the viewport '%s' to node '%s'"), *ViewportId, *NodeId));
		return nullptr;
	}

	MarkAssetModified(Context, true);
	StageSync.Finish();

	return NewViewport;
}

void UDisplayClusterConfiguratorEditorSubsystem::RemoveViewport(UDisplayClusterBlueprint* Blueprint, const FString& ViewportId)
{
	using namespace UE::DisplayClusterConfiguratorTopologyScript;

	const TCHAR* FunctionName = TEXT("RemoveViewport");

	FAssetContext Context;
	if (!GetAssetContext(FunctionName, Blueprint, Context))
	{
		return;
	}

	UDisplayClusterConfigurationViewport* Viewport = FindViewportChecked(FunctionName, Context, ViewportId);
	if (Viewport == nullptr)
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveViewport", "Remove Viewport"), !GIsTransacting);
	FStageSync StageSync(Context);
	ModifyAsset(Context);

	// Also removes the viewport's references from the asset
	if (!UE::DisplayClusterConfiguratorClusterUtils::RemoveViewportFromClusterNode(Viewport))
	{
		FailInternal(FunctionName, Transaction, FString::Printf(TEXT("removing the viewport '%s'"), *ViewportId));
		return;
	}

	StageSync.AddReferenceFixup(EItemType::Viewport, ViewportId);

	MarkAssetModified(Context, true);
	StageSync.Finish();
}

UDisplayClusterConfigurationViewport* UDisplayClusterConfiguratorEditorSubsystem::RenameViewport(UDisplayClusterBlueprint* Blueprint, const FString& ViewportId, const FString& NewViewportId)
{
	using namespace UE::DisplayClusterConfiguratorTopologyScript;

	const TCHAR* FunctionName = TEXT("RenameViewport");

	FAssetContext Context;
	if (!GetAssetContext(FunctionName, Blueprint, Context))
	{
		return nullptr;
	}

	FString NodeId;
	UDisplayClusterConfigurationViewport* Viewport = FindViewportChecked(FunctionName, Context, ViewportId, &NodeId);
	UDisplayClusterConfigurationClusterNode* Node = Viewport ? FindNode(Context, NodeId) : nullptr;
	if (Node == nullptr || !ValidateNewViewportId(FunctionName, Context, NewViewportId))
	{
		return nullptr;
	}

	FScopedTransaction Transaction(LOCTEXT("RenameViewport", "Rename Viewport"), !GIsTransacting);
	FStageSync StageSync(Context);
	ModifyAsset(Context);

	if (!FreeObjectName(FunctionName, Node, NewViewportId, UDisplayClusterConfigurationViewport::StaticClass()))
	{
		Transaction.Cancel();
		return nullptr;
	}

	// Also updates the asset's references
	UDisplayClusterConfigurationViewport* NewViewport = UE::DisplayClusterConfiguratorClusterUtils::RenameViewport(Viewport, NewViewportId)
		? Node->Viewports.FindRef(NewViewportId).Get()
		: nullptr;
	if (NewViewport == nullptr)
	{
		FailInternal(FunctionName, Transaction, FString::Printf(TEXT("renaming the viewport '%s' to '%s'"), *ViewportId, *NewViewportId));
		return nullptr;
	}

	StageSync.AddReferenceFixup(EItemType::Viewport, ViewportId, NewViewportId);

	MarkAssetModified(Context, true);
	StageSync.Finish();

	return NewViewport;
}

UDisplayClusterConfigurationViewport* UDisplayClusterConfiguratorEditorSubsystem::MoveViewport(UDisplayClusterBlueprint* Blueprint, const FString& ViewportId, const FString& NewNodeId)
{
	using namespace UE::DisplayClusterConfiguratorTopologyScript;

	const TCHAR* FunctionName = TEXT("MoveViewport");

	FAssetContext Context;
	if (!GetAssetContext(FunctionName, Blueprint, Context))
	{
		return nullptr;
	}

	FString NodeId;
	UDisplayClusterConfigurationViewport* Viewport = FindViewportChecked(FunctionName, Context, ViewportId, &NodeId);
	UDisplayClusterConfigurationClusterNode* NewNode = Viewport ? FindNodeChecked(FunctionName, Context, NewNodeId) : nullptr;
	if (NewNode == nullptr)
	{
		return nullptr;
	}

	// Already there: nothing to change, so no transaction
	if (FindNode(Context, NodeId) == NewNode)
	{
		return Viewport;
	}

	FScopedTransaction Transaction(LOCTEXT("MoveViewport", "Move Viewport"), !GIsTransacting);
	FStageSync StageSync(Context);
	ModifyAsset(Context);

	if (!FreeObjectName(FunctionName, NewNode, ViewportId, UDisplayClusterConfigurationViewport::StaticClass()))
	{
		Transaction.Cancel();
		return nullptr;
	}

	// Re-parenting keeps the viewport's id, so its references stay valid
	UDisplayClusterConfigurationViewport* MovedViewport = UE::DisplayClusterConfiguratorClusterUtils::AddViewportToClusterNode(Viewport, NewNode);
	if (MovedViewport == nullptr || NewNode->Viewports.FindRef(ViewportId) != MovedViewport)
	{
		FailInternal(FunctionName, Transaction, FString::Printf(TEXT("moving the viewport '%s' to node '%s'"), *ViewportId, *NewNodeId));
		return nullptr;
	}

	MarkAssetModified(Context, true);
	StageSync.Finish();

	return MovedViewport;
}

UDisplayClusterConfigurationViewport* UDisplayClusterConfiguratorEditorSubsystem::GetViewport(UDisplayClusterBlueprint* Blueprint, const FString& ViewportId)
{
	using namespace UE::DisplayClusterConfiguratorTopologyScript;

	FAssetContext Context;
	if (!GetAssetContext(TEXT("GetViewport"), Blueprint, Context))
	{
		return nullptr;
	}

	return FindViewportChecked(TEXT("GetViewport"), Context, ViewportId);
}

TArray<FString> UDisplayClusterConfiguratorEditorSubsystem::GetHosts(UDisplayClusterBlueprint* Blueprint)
{
	using namespace UE::DisplayClusterConfiguratorTopologyScript;

	TArray<FString> Hosts;

	FAssetContext Context;
	if (!GetAssetContext(TEXT("GetHosts"), Blueprint, Context))
	{
		return Hosts;
	}

	for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodePair : Context.Cluster->Nodes)
	{
		if (IsValid(NodePair.Value))
		{
			Hosts.AddUnique(NodePair.Value->Host);
		}
	}

	return Hosts;
}

UDisplayClusterConfigurationHostDisplayData* UDisplayClusterConfiguratorEditorSubsystem::GetHostDisplayData(UDisplayClusterBlueprint* Blueprint, const FString& Host)
{
	using namespace UE::DisplayClusterConfiguratorTopologyScript;

	const TCHAR* FunctionName = TEXT("GetHostDisplayData");

	FAssetContext Context;
	if (!GetAssetContext(FunctionName, Blueprint, Context) || !ValidateUsedHost(FunctionName, Context, Host))
	{
		return nullptr;
	}

	UDisplayClusterConfigurationHostDisplayData* HostData = Context.Cluster->HostDisplayData.FindRef(Host);
	if (IsValid(HostData))
	{
		return HostData;
	}

	// The Output Mapping view creates the layout lazily; create it the same way, as an undoable change
	FScopedTransaction Transaction(LOCTEXT("CreateHostDisplayData", "Create Host Layout"), !GIsTransacting);
	Context.Cluster->Modify();
	HostData = UE::DisplayClusterConfiguratorClusterUtils::FindOrCreateHostDisplayData(Context.Cluster, Host);
	if (HostData == nullptr)
	{
		FailInternal(FunctionName, Transaction, FString::Printf(TEXT("creating the layout of host '%s'"), *Host));
		return nullptr;
	}

	Context.Blueprint->MarkPackageDirty();
	return HostData;
}

void UDisplayClusterConfiguratorEditorSubsystem::RenameHost(UDisplayClusterBlueprint* Blueprint, const FString& Host, const FString& NewHost)
{
	using namespace UE::DisplayClusterConfiguratorTopologyScript;

	const TCHAR* FunctionName = TEXT("RenameHost");

	FAssetContext Context;
	if (!GetAssetContext(FunctionName, Blueprint, Context) || !ValidateUsedHost(FunctionName, Context, Host))
	{
		return;
	}

	if (NewHost.IsEmpty())
	{
		RaiseError(FString::Printf(TEXT("%s: the new host is empty"), FunctionName));
		return;
	}

	if (IsHostUsed(Context, NewHost))
	{
		RaiseError(FString::Printf(TEXT("%s: the host '%s' is already used by a cluster node of %s; move nodes to it with SetClusterNodeHost"),
			FunctionName, *NewHost, *Context.Blueprint->GetName()));
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("RenameHost", "Rename Host"), !GIsTransacting);
	FStageSync StageSync(Context);
	ModifyAsset(Context);

	for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodePair : Context.Cluster->Nodes)
	{
		if (IsValid(NodePair.Value) && NodePair.Value->Host == Host)
		{
			SetNodeHost(NodePair.Value, NewHost);
			StageSync.AddHostChange(NodePair.Key, Host, NewHost);
		}
	}

	// Keep the host's layout under its new address; drop a stale layout no node used
	UDisplayClusterConfigurationHostDisplayData* HostData = Context.Cluster->HostDisplayData.FindRef(Host);
	Context.Cluster->HostDisplayData.Remove(Host);
	RemoveHostDisplayData(Context.Cluster, NewHost);
	if (IsValid(HostData))
	{
		Context.Cluster->HostDisplayData.Add(NewHost, HostData);
	}

	MarkAssetModified(Context, false);
	StageSync.Finish();
}

void UDisplayClusterConfiguratorEditorSubsystem::SetClusterNodeHost(UDisplayClusterBlueprint* Blueprint, const FString& NodeId, const FString& Host)
{
	using namespace UE::DisplayClusterConfiguratorTopologyScript;

	const TCHAR* FunctionName = TEXT("SetClusterNodeHost");

	FAssetContext Context;
	if (!GetAssetContext(FunctionName, Blueprint, Context))
	{
		return;
	}

	UDisplayClusterConfigurationClusterNode* Node = FindNodeChecked(FunctionName, Context, NodeId);
	if (Node == nullptr)
	{
		return;
	}

	if (Host.IsEmpty())
	{
		RaiseError(FString::Printf(TEXT("%s: the host is empty"), FunctionName));
		return;
	}

	const FString OldHost = Node->Host;
	if (OldHost.Equals(Host, ESearchCase::CaseSensitive))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetClusterNodeHost", "Set Cluster Node Host"), !GIsTransacting);
	FStageSync StageSync(Context);
	ModifyAsset(Context);

	SetNodeHost(Node, Host);
	StageSync.AddHostChange(NodeId, OldHost, Host);

	UE::DisplayClusterConfiguratorClusterUtils::FindOrCreateHostDisplayData(Context.Cluster, Host);
	if (!IsHostUsed(Context, OldHost))
	{
		RemoveHostDisplayData(Context.Cluster, OldHost);
	}

	MarkAssetModified(Context, false);
	StageSync.Finish();
}

void UDisplayClusterConfiguratorEditorSubsystem::RemoveHost(UDisplayClusterBlueprint* Blueprint, const FString& Host)
{
	using namespace UE::DisplayClusterConfiguratorTopologyScript;

	const TCHAR* FunctionName = TEXT("RemoveHost");

	FAssetContext Context;
	if (!GetAssetContext(FunctionName, Blueprint, Context) || !ValidateUsedHost(FunctionName, Context, Host))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveHost", "Remove Host"), !GIsTransacting);
	FStageSync StageSync(Context);
	ModifyAsset(Context);

	for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodePair : Context.Cluster->Nodes)
	{
		if (IsValid(NodePair.Value) && NodePair.Value->Host == Host)
		{
			StageSync.AddReferenceFixup(EItemType::ClusterNode, NodePair.Key);
			for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& ViewportPair : NodePair.Value->Viewports)
			{
				StageSync.AddReferenceFixup(EItemType::Viewport, ViewportPair.Key);
			}
		}
	}

	// Removes the host's layout and its nodes, with their references in the asset
	UE::DisplayClusterConfiguratorClusterUtils::RemoveHost(Context.Cluster, Host);
	if (IsHostUsed(Context, Host))
	{
		FailInternal(FunctionName, Transaction, FString::Printf(TEXT("removing the nodes of host '%s'"), *Host));
		return;
	}

	MarkAssetModified(Context, true);
	StageSync.Finish();
}

#undef LOCTEXT_NAMESPACE
