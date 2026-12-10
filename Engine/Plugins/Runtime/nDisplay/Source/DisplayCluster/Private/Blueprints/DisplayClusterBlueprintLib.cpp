// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/DisplayClusterBlueprintLib.h"
#include "Blueprints/DisplayClusterBlueprintAPIImpl.h"
#include "Blueprints/DisplayClusterScriptSession.h"

#include "Cluster/DisplayClusterSystemEvents.h"
#include "Cluster/IDisplayClusterClusterManager.h"
#include "Components/DisplayClusterICVFXCameraComponent.h"
#include "Config/IDisplayClusterConfigManager.h"
#include "Game/IDisplayClusterGameManager.h"
#include "Misc/DisplayClusterLog.h"
#include "Render/IDisplayClusterRenderManager.h"
#include "Render/Monitoring/IDisplayClusterVblankMonitor.h"
#include "Render/Synchronization/IDisplayClusterRenderSyncPolicy.h"
#include "Render/Viewport/IDisplayClusterViewport.h"
#include "Render/Viewport/IDisplayClusterViewportManager.h"

#include "IDisplayCluster.h"

#include "DisplayClusterChromakeyCardActor.h"
#include "DisplayClusterLightCardActor.h"
#include "DisplayClusterRootActor.h"
#include "DisplayClusterConfigurationStrings.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterScriptErrors.h"

#include "UObject/Package.h"

#if WITH_EDITOR
#include "ScopedTransaction.h"
#endif

#define LOCTEXT_NAMESPACE "UDisplayClusterBlueprintLib"


// [DEPRECATED]
void UDisplayClusterBlueprintLib::GetAPI(TScriptInterface<IDisplayClusterBlueprintAPI>& OutAPI)
{
	static UDisplayClusterBlueprintAPIImpl* Obj = NewObject<UDisplayClusterBlueprintAPIImpl>(GetTransientPackage(), NAME_None, RF_MarkAsRootSet);
	OutAPI = Obj;
}

EDisplayClusterOperationMode UDisplayClusterBlueprintLib::GetOperationMode()
{
	return IDisplayCluster::Get().GetOperationMode();
}

ADisplayClusterRootActor* UDisplayClusterBlueprintLib::GetRootActor()
{
	return IDisplayCluster::Get().GetGameMgr()->GetRootActor();
}

FString UDisplayClusterBlueprintLib::GetNodeId()
{
	return IDisplayCluster::Get().GetClusterMgr()->GetNodeId();
}

void UDisplayClusterBlueprintLib::GetActiveNodeIds(TArray<FString>& OutNodeIds)
{
	IDisplayCluster::Get().GetClusterMgr()->GetNodeIds(OutNodeIds);
}

int32 UDisplayClusterBlueprintLib::GetActiveNodesAmount()
{
	return IDisplayCluster::Get().GetClusterMgr()->GetNodesAmount();
}

bool UDisplayClusterBlueprintLib::IsPrimary()
{
	return IDisplayCluster::Get().GetClusterMgr()->IsPrimary();
}

bool UDisplayClusterBlueprintLib::IsSecondary()
{
	return IDisplayCluster::Get().GetClusterMgr()->IsSecondary();
}

bool UDisplayClusterBlueprintLib::IsBackup()
{
	return IDisplayCluster::Get().GetClusterMgr()->IsBackup();
}

bool UDisplayClusterBlueprintLib::HasClusterRole(EDisplayClusterNodeRole Role)
{
	return IDisplayCluster::Get().GetClusterMgr()->HasClusterRole(Role);
}

EDisplayClusterNodeRole UDisplayClusterBlueprintLib::GetClusterRole()
{
	return IDisplayCluster::Get().GetClusterMgr()->GetClusterRole();
}

void UDisplayClusterBlueprintLib::AddClusterEventListener(TScriptInterface<IDisplayClusterClusterEventListener> Listener)
{
	IDisplayCluster::Get().GetClusterMgr()->AddClusterEventListener(Listener);
}

void UDisplayClusterBlueprintLib::RemoveClusterEventListener(TScriptInterface<IDisplayClusterClusterEventListener> Listener)
{
	IDisplayCluster::Get().GetClusterMgr()->RemoveClusterEventListener(Listener);
}

void UDisplayClusterBlueprintLib::EmitClusterEventJson(const FDisplayClusterClusterEventJson& Event, bool bPrimaryOnly)
{
	IDisplayCluster::Get().GetClusterMgr()->EmitClusterEventJson(Event, bPrimaryOnly);
}

void UDisplayClusterBlueprintLib::EmitClusterEventBinary(const FDisplayClusterClusterEventBinary& Event, bool bPrimaryOnly)
{
	IDisplayCluster::Get().GetClusterMgr()->EmitClusterEventBinary(Event, bPrimaryOnly);
}

void UDisplayClusterBlueprintLib::SendClusterEventJsonTo(const FString& Address, const int32 Port, const FDisplayClusterClusterEventJson& Event, bool bPrimaryOnly)
{
	if (Port >= 0 && Port <= 0xffff)
	{
		const uint16 PortNumber = static_cast<uint16>(Port);
		IDisplayCluster::Get().GetClusterMgr()->SendClusterEventTo(Address, PortNumber, Event, bPrimaryOnly);
	}
	else
	{
		UE_LOGF(LogDisplayClusterBlueprint, Warning, "Wrong port number: %d", Port);
	}
}

void UDisplayClusterBlueprintLib::SendClusterEventBinaryTo(const FString& Address, const int32 Port, const FDisplayClusterClusterEventBinary& Event, bool bPrimaryOnly)
{
	if (Port >= 0 && Port <= 0xffff)
	{
		const uint16 PortNumber = static_cast<uint16>(Port);
		IDisplayCluster::Get().GetClusterMgr()->SendClusterEventTo(Address, PortNumber, Event, bPrimaryOnly);
	}
	else
	{
		UE_LOGF(LogDisplayClusterBlueprint, Warning, "Wrong port number: %d", Port);
	}
}

namespace UE::DisplayCluster::BlueprintLib::Private
{
	/** Raises and returns false outside a cluster session */
	bool RequireClusterSession(const TCHAR* FunctionName)
	{
		if (FDisplayClusterScriptSession::IsInClusterSession())
		{
			return true;
		}

		UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("%s: not in an nDisplay cluster session (call it in a -game -dc_cluster node)"), FunctionName));
		return false;
	}

	/** Raises and returns false if a node id isn't an active node. Call in a cluster session only. */
	bool RequireActiveNodes(const TCHAR* FunctionName, const TArray<FString>& NodeIds)
	{
		TArray<FString> ActiveNodeIds;
		IDisplayCluster::Get().GetClusterMgr()->GetNodeIds(ActiveNodeIds);

		for (const FString& NodeId : NodeIds)
		{
			if (!ActiveNodeIds.Contains(NodeId))
			{
				UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("%s: '%s' isn't an active cluster node (active nodes: %s)"),
					FunctionName, *NodeId, *FString::Join(ActiveNodeIds, TEXT(", "))));
				return false;
			}
		}

		return true;
	}

	FString GetDropClusterNodeBlocker(const UDisplayClusterConfigurationData& Config, const FString& NodeId)
	{
		if (Config.Cluster == nullptr || !Config.Cluster->Failover.bEnabled)
		{
			return TEXT("failover is disabled in the cluster's config, so dropping a node would end the whole cluster");
		}

		if (Config.Cluster->Failover.CriticalNodes.ItemNames.Contains(NodeId))
		{
			return FString::Printf(TEXT("'%s' is a critical node in the cluster's failover settings, so dropping it would end the whole cluster"), *NodeId);
		}

		return FString();
	}

	/** Raises and returns false if a node id has a comma: targeted system events carry the ids as a comma-separated list */
	bool RequireTargetableNodeIds(const TCHAR* FunctionName, const TArray<FString>& NodeIds)
	{
		for (const FString& NodeId : NodeIds)
		{
			int32 CommaIndex = INDEX_NONE;
			if (NodeId.FindChar(TEXT(','), CommaIndex))
			{
				UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("%s: node id '%s' contains a comma, which a targeted cluster event can't carry"), FunctionName, *NodeId));
				return false;
			}
		}

		return true;
	}

	/** Raises and returns false unless this node is the primary node with a non-empty key */
	bool RequirePrimaryAndKey(const TCHAR* FunctionName, const FString& Key)
	{
		if (!RequireClusterSession(FunctionName))
		{
			return false;
		}

		if (!IDisplayCluster::Get().GetClusterMgr()->IsPrimary())
		{
			UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("%s: only the primary node ('%s') can change cluster values"),
				FunctionName, *IDisplayCluster::Get().GetClusterMgr()->GetPrimaryNodeId()));
			return false;
		}

		if (Key.IsEmpty())
		{
			UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("%s: the key is empty"), FunctionName));
			return false;
		}

		return true;
	}
}

FString UDisplayClusterBlueprintLib::GetPrimaryNodeId()
{
	if (!FDisplayClusterScriptSession::IsInClusterSession())
	{
		return FString();
	}

	// The cluster manager's primary follows failover; the config manager's is the configured one
	return IDisplayCluster::Get().GetClusterMgr()->GetPrimaryNodeId();
}

FString UDisplayClusterBlueprintLib::GetConfigPath()
{
	const IDisplayClusterConfigManager* const ConfigMgr = FDisplayClusterScriptSession::IsInClusterSession() ? IDisplayCluster::Get().GetConfigMgr() : nullptr;
	return ConfigMgr ? ConfigMgr->GetConfigPath() : FString();
}

TArray<FString> UDisplayClusterBlueprintLib::GetRenderSyncPolicyTypes()
{
	TArray<FString> PolicyTypes;

	if (IDisplayCluster::IsAvailable())
	{
		if (const IDisplayClusterRenderManager* const RenderMgr = IDisplayCluster::Get().GetRenderMgr())
		{
			RenderMgr->GetRegisteredSynchronizationPolicyTypes(PolicyTypes);
		}
	}

	PolicyTypes.Sort();
	return PolicyTypes;
}

TArray<FString> UDisplayClusterBlueprintLib::GetInputSyncPolicyTypes()
{
	using namespace DisplayClusterConfigurationStrings::config::cluster::input_sync;
	return { FString(InputSyncPolicyNone), FString(InputSyncPolicyReplicatePrimary) };
}

void UDisplayClusterBlueprintLib::ExecuteConsoleCommandOnCluster(const FString& Command, const TArray<FString>& NodeIds, const FString& Executor)
{
	using namespace UE::DisplayCluster::BlueprintLib::Private;
	static const TCHAR* const FunctionName = TEXT("ExecuteConsoleCommandOnCluster");

	if (!RequireClusterSession(FunctionName))
	{
		return;
	}

	if (Command.TrimStartAndEnd().IsEmpty())
	{
		UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("%s: the command is empty"), FunctionName));
		return;
	}

	if (!RequireActiveNodes(FunctionName, NodeIds) || !RequireTargetableNodeIds(FunctionName, NodeIds))
	{
		return;
	}

	// Secondary nodes forward the event to the primary node, which distributes it to every node
	const FDisplayClusterClusterEventJson Event = UE::DisplayCluster::SystemEvents::MakeConsoleExecEvent(Command, Executor, NodeIds);
	IDisplayCluster::Get().GetClusterMgr()->EmitClusterEventJson(Event, false);
}

void UDisplayClusterBlueprintLib::QuitCluster(const TArray<FString>& NodeIds)
{
	using namespace UE::DisplayCluster::BlueprintLib::Private;
	static const TCHAR* const FunctionName = TEXT("QuitCluster");

	if (!RequireClusterSession(FunctionName) || !RequireActiveNodes(FunctionName, NodeIds) || !RequireTargetableNodeIds(FunctionName, NodeIds))
	{
		return;
	}

	const FDisplayClusterClusterEventJson Event = UE::DisplayCluster::SystemEvents::MakeQuitEvent(NodeIds);
	IDisplayCluster::Get().GetClusterMgr()->EmitClusterEventJson(Event, false);
}

void UDisplayClusterBlueprintLib::DropClusterNode(const FString& NodeId)
{
	using namespace UE::DisplayCluster::BlueprintLib::Private;
	static const TCHAR* const FunctionName = TEXT("DropClusterNode");

	if (!RequireClusterSession(FunctionName))
	{
		return;
	}

	IDisplayClusterClusterManager* const ClusterMgr = IDisplayCluster::Get().GetClusterMgr();
	if (!ClusterMgr->IsPrimary())
	{
		UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("%s: only the primary node ('%s') can drop nodes"), FunctionName, *ClusterMgr->GetPrimaryNodeId()));
		return;
	}

	if (!RequireActiveNodes(FunctionName, { NodeId }))
	{
		return;
	}

	const UDisplayClusterConfigurationData* const Config = IDisplayCluster::Get().GetConfigMgr()->GetConfig();
	const FString Blocker = Config ? GetDropClusterNodeBlocker(*Config, NodeId) : FString(TEXT("the cluster's config isn't available"));
	if (!Blocker.IsEmpty())
	{
		UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("%s: %s"), FunctionName, *Blocker));
		return;
	}

	if (!ClusterMgr->DropClusterNode(NodeId))
	{
		UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("%s: couldn't drop node '%s' (see LogDisplayClusterCluster)"), FunctionName, *NodeId));
	}
}

FDisplayClusterSyncStatus UDisplayClusterBlueprintLib::GetSyncStatus()
{
	FDisplayClusterSyncStatus Status;

	IDisplayClusterRenderManager* const RenderMgr = FDisplayClusterScriptSession::IsInClusterSession() ? IDisplayCluster::Get().GetRenderMgr() : nullptr;
	if (RenderMgr == nullptr)
	{
		return Status;
	}

	if (const TSharedPtr<IDisplayClusterRenderSyncPolicy> SyncPolicy = RenderMgr->GetCurrentSynchronizationPolicy())
	{
		Status.PolicyType = SyncPolicy->GetName().ToString();
		Status.bHasPresentBarrierStats = SyncPolicy->GetPresentBarrierStats(Status.PresentCount, Status.PresentInSyncCount, Status.FlipInSyncCount, Status.RefreshCount);
	}

	if (const TSharedPtr<IDisplayClusterVblankMonitor, ESPMode::ThreadSafe> VblankMonitor = RenderMgr->GetVblankMonitor())
	{
		Status.bIsVblankMonitoring = VblankMonitor->IsMonitoring();
		if (Status.bIsVblankMonitoring && VblankMonitor->IsVblankTimeDataAvailable())
		{
			Status.LastVblankTime = VblankMonitor->GetLastVblankTime();
		}
	}

	return Status;
}

TArray<FDisplayClusterViewportRenderState> UDisplayClusterBlueprintLib::GetViewportRenderStates(ADisplayClusterRootActor* RootActor)
{
	TArray<FDisplayClusterViewportRenderState> States;

	const bool bInClusterSession = FDisplayClusterScriptSession::IsInClusterSession();
	const ADisplayClusterRootActor* const ActiveRootActor = bInClusterSession ? IDisplayCluster::Get().GetGameMgr()->GetRootActor() : nullptr;

	// The active stage of a cluster node lists what this node renders this frame; any other stage lists its preview
	IDisplayClusterViewportManager* ViewportManager = nullptr;
	bool bCurrentFrameOnly = false;
	if (RootActor == nullptr || (bInClusterSession && RootActor == ActiveRootActor))
	{
		if (bInClusterSession)
		{
			ViewportManager = IDisplayCluster::Get().GetRenderMgr()->GetViewportManager();
			bCurrentFrameOnly = true;
		}
	}
	else if (IsValid(RootActor))
	{
		ViewportManager = RootActor->GetViewportManager();
	}

	if (ViewportManager == nullptr)
	{
		return States;
	}

	const TArrayView<TSharedPtr<IDisplayClusterViewport, ESPMode::ThreadSafe>> Viewports = bCurrentFrameOnly
		? ViewportManager->GetCurrentRenderFrameViewports()
		: ViewportManager->GetEntireClusterViewports();

	States.Reserve(Viewports.Num());
	for (const TSharedPtr<IDisplayClusterViewport, ESPMode::ThreadSafe>& Viewport : Viewports)
	{
		if (!Viewport.IsValid())
		{
			continue;
		}

		const FDisplayClusterViewport_RenderSettings& RenderSettings = Viewport->GetRenderSettings();

		FDisplayClusterViewportRenderState& State = States.AddDefaulted_GetRef();
		State.ViewportId = Viewport->GetId();
		State.NodeId = Viewport->GetClusterNodeId();
		State.bEnabled = RenderSettings.bEnable;
		State.bVisible = RenderSettings.bVisible;
		State.bSkipRendering = RenderSettings.bSkipRendering;
		State.bFrozen = RenderSettings.bFreezeRendering;
		State.Rect = RenderSettings.Rect;
		State.GPUIndex = RenderSettings.GPUIndex;
		State.RenderTargetRatio = RenderSettings.RenderTargetRatio;
	}

	return States;
}

void UDisplayClusterBlueprintLib::SetClusterValue(const FString& Key, const FString& Value)
{
	static const TCHAR* const FunctionName = TEXT("SetClusterValue");

	if (UE::DisplayCluster::BlueprintLib::Private::RequirePrimaryAndKey(FunctionName, Key)
		&& !FDisplayClusterScriptSession::Get().SetClusterValue(Key, Value, false))
	{
		UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("%s: cluster values are unavailable in this session (see LogDisplayClusterBlueprint)"), FunctionName));
	}
}

FString UDisplayClusterBlueprintLib::GetClusterValue(const FString& Key)
{
	static const TCHAR* const FunctionName = TEXT("GetClusterValue");

	if (!UE::DisplayCluster::BlueprintLib::Private::RequireClusterSession(FunctionName))
	{
		return FString();
	}

	const TMap<FString, FString> Values = FDisplayClusterScriptSession::Get().GetClusterValues();
	if (const FString* const Value = Values.Find(Key))
	{
		return *Value;
	}

	UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("%s: no cluster value '%s' on this frame (values set on the primary node arrive at the next frame)"), FunctionName, *Key));
	return FString();
}

TArray<FString> UDisplayClusterBlueprintLib::GetClusterValueKeys()
{
	TArray<FString> Keys;
	if (FDisplayClusterScriptSession::IsInClusterSession())
	{
		FDisplayClusterScriptSession::Get().GetClusterValues().GetKeys(Keys);
		Keys.Sort();
	}

	return Keys;
}

void UDisplayClusterBlueprintLib::RemoveClusterValue(const FString& Key)
{
	static const TCHAR* const FunctionName = TEXT("RemoveClusterValue");

	if (UE::DisplayCluster::BlueprintLib::Private::RequirePrimaryAndKey(FunctionName, Key)
		&& !FDisplayClusterScriptSession::Get().SetClusterValue(Key, FString(), true))
	{
		UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("%s: cluster values are unavailable in this session (see LogDisplayClusterBlueprint)"), FunctionName));
	}
}

ADisplayClusterLightCardActor* UDisplayClusterBlueprintLib::CreateLightCard(ADisplayClusterRootActor* RootActor)
{
	if (!RootActor)
	{
		return nullptr;
	}

	// Create the light card
#if WITH_EDITOR
	FScopedTransaction Transaction(LOCTEXT("CreateLightCard", "Create Light Card"));
#endif

	const FVector SpawnLocation = RootActor->GetDefaultCamera()->GetComponentLocation();
	FRotator SpawnRotation = RootActor->GetDefaultCamera()->GetComponentRotation();
	SpawnRotation.Yaw -= 180.f;

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.bNoFail = true;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	SpawnParameters.Name = TEXT("LightCard");
	SpawnParameters.NameMode = FActorSpawnParameters::ESpawnActorNameMode::Requested;
	SpawnParameters.OverrideLevel = RootActor->GetLevel();

	ADisplayClusterLightCardActor* NewActor = CastChecked<ADisplayClusterLightCardActor>(
		RootActor->GetWorld()->SpawnActor(ADisplayClusterLightCardActor::StaticClass(),
			&SpawnLocation, &SpawnRotation, MoveTemp(SpawnParameters)));

	NewActor->Latitude = 30.0;
	NewActor->Longitude = 180.0;
	NewActor->Color = FLinearColor::Gray;

#if WITH_EDITOR
	NewActor->SetActorLabel(NewActor->GetName());
#endif

	FAttachmentTransformRules AttachmentRules(EAttachmentRule::KeepWorld, false);
	NewActor->AttachToActor(RootActor, AttachmentRules);

	// Add it to the root actor
	NewActor->AddToRootActor(RootActor);

#if WITH_EDITOR
	// Required so operator panel updates
	RootActor->PostEditChange();
#endif
	
	return NewActor;
}

void UDisplayClusterBlueprintLib::DuplicateLightCards(TArray<ADisplayClusterLightCardActor*> OriginalLightcards, TArray<ADisplayClusterLightCardActor*>& OutNewLightCards)
{
#if WITH_EDITOR
	TMap<UWorld*, FCachedActorLabels> ActorLabelsByWorld;
	FScopedTransaction Transaction(LOCTEXT("DuplicateLightCard", "Duplicate Light Cards"));
#endif

	for (ADisplayClusterLightCardActor* OriginalLightcard : OriginalLightcards)
	{
		if (!OriginalLightcard)
		{
			continue;
		}

		ADisplayClusterRootActor* RootActor = OriginalLightcard->GetRootActorOwner();
		if (!RootActor)
		{
			continue;
		}

		UWorld* World = RootActor->GetWorld();
		ULevel* Level = World ? World->GetCurrentLevel() : nullptr;
		if (!Level)
		{
			continue;
		}

		const FName UniqueName = MakeUniqueObjectName(Level, OriginalLightcard->GetClass());
		ADisplayClusterLightCardActor* NewLightCard = CastChecked<ADisplayClusterLightCardActor>(StaticDuplicateObject(OriginalLightcard, Level, UniqueName));

#if WITH_EDITOR
		Level->AddLoadedActor(NewLightCard);

		FCachedActorLabels* ActorLabels = ActorLabelsByWorld.Find(World);
		if (!ActorLabels)
		{
			ActorLabels = &ActorLabelsByWorld.Emplace(World, World);
		}

		FActorLabelUtilities::SetActorLabelUnique(NewLightCard, NewLightCard->GetActorLabel(), ActorLabels);
		ActorLabels->Add(NewLightCard->GetActorLabel());
#endif

		FAttachmentTransformRules AttachmentRules(EAttachmentRule::KeepWorld, false);
		NewLightCard->AttachToActor(RootActor, AttachmentRules);

		// Add it to the root actor
		NewLightCard->AddToRootActor(RootActor);

#if WITH_EDITOR
		// Required so operator panel updates
		RootActor->PostEditChange();
#endif

#if WITH_EDITOR
		if (GIsEditor)
		{
			GEditor->BroadcastLevelActorAdded(NewLightCard);
		}
#endif

		OutNewLightCards.Add(NewLightCard);
	}
}

void UDisplayClusterBlueprintLib::FindLightCardsForRootActor(const ADisplayClusterRootActor* RootActor, TSet<ADisplayClusterLightCardActor*>& OutLightCards)
{
	if (!RootActor)
	{
		return;
	}

	FDisplayClusterConfigurationICVFX_VisibilityList& RootActorLightCards = RootActor->GetConfigData()->StageSettings.Lightcard.ShowOnlyList;

	for (const TSoftObjectPtr<AActor>& LightCardActor : RootActorLightCards.Actors)
	{
		if (!LightCardActor.IsValid() || !LightCardActor->IsA<ADisplayClusterLightCardActor>())
		{
			continue;
		}

		OutLightCards.Add(Cast<ADisplayClusterLightCardActor>(LightCardActor.Get()));
	}

	if (const UWorld* World = RootActor->GetWorld())
	{
		for (TActorIterator<ADisplayClusterLightCardActor> ActorIt(World); ActorIt; ++ActorIt)
		{
			if (!IsValid(*ActorIt))
			{
				continue;
			}

			if (ActorIt->GetRootActorOwner() == RootActor)
			{
				OutLightCards.Add(*ActorIt);
			}
			else
			{
				// If there are any layers that are specified as light card layers, iterate over all actors in the world and 
				// add any that are members of any of the light card layers to the list. Only add an actor once, even if it is
				// in multiple layers
				for (const FActorLayer& ActorLayer : RootActorLightCards.ActorLayers)
				{
					if (ActorIt->Layers.Contains(ActorLayer.Name))
					{
						OutLightCards.Add(*ActorIt);
						break;
					}
				}
			}
		}
	}
}

void UDisplayClusterBlueprintLib::FindChromakeyCardsForRootActor(const ADisplayClusterRootActor* RootActor,
                                                                 TSet<ADisplayClusterChromakeyCardActor*>& OutChromakeyCards)
{
	if (!RootActor)
	{
		return;
	}

	TArray<UDisplayClusterICVFXCameraComponent*> CameraComponents;
	RootActor->GetComponents(CameraComponents);

	for (const UDisplayClusterICVFXCameraComponent* Camera : CameraComponents)
	{
		const FDisplayClusterConfigurationICVFX_ChromakeyRenderSettings* CameraChromakeyRenderSettings = Camera->GetCameraSettingsICVFX().Chromakey.GetChromakeyRenderSettings(RootActor->GetStageSettings());
		const FDisplayClusterConfigurationICVFX_VisibilityList* CameraChromakeyShowOnlyList = CameraChromakeyRenderSettings ? &CameraChromakeyRenderSettings->ShowOnlyList : nullptr;

		if (CameraChromakeyShowOnlyList)
		{
			for (const TSoftObjectPtr<AActor>& ChromakeyCardActor : CameraChromakeyShowOnlyList->Actors)
			{
				if (!ChromakeyCardActor.IsValid() || !ChromakeyCardActor->IsA<ADisplayClusterChromakeyCardActor>())
				{
					continue;
				}

				OutChromakeyCards.Add(Cast<ADisplayClusterChromakeyCardActor>(ChromakeyCardActor.Get()));
			}
		}

		if (const UWorld* World = RootActor->GetWorld())
		{
			for (TActorIterator<ADisplayClusterChromakeyCardActor> ActorIt(World); ActorIt; ++ActorIt)
			{
				if (!IsValid(*ActorIt))
				{
					continue;
				}

				if (ActorIt->GetRootActorOwner() == RootActor)
				{
					OutChromakeyCards.Add(*ActorIt);
				}
				else if(CameraChromakeyShowOnlyList)
				{
					for (const FActorLayer& ActorLayer : CameraChromakeyShowOnlyList->ActorLayers)
					{
						if (ActorIt->Layers.Contains(ActorLayer.Name))
						{
							OutChromakeyCards.Add(*ActorIt);
							break;
						}
					}
				}
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE
