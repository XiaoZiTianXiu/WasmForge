// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterConfiguratorEditorSubsystem.h"
#include "DisplayClusterScriptErrors.h"

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Components/DisplayClusterICVFXCameraComponent.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfiguratorLog.h"
#include "DisplayClusterConfiguratorUtils.h"
#include "DisplayClusterRootActor.h"
#include "Views/Details/Media/DisplayClusterConfiguratorBloomMediaUtils.h"
#include "Views/Details/Media/DisplayClusterConfiguratorMediaTileUtils.h"

#include "Engine/World.h"
#include "CoreGlobals.h"
#include "MediaOutput.h"
#include "MediaSource.h"
#include "ScopedTransaction.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "DisplayClusterConfiguratorEditorSubsystem_Media"

namespace UE::DisplayClusterConfigurator::MediaTiles::Private
{
	/**
	 * Re-runs the construction scripts of every stage of the asset placed in a loaded, non-PIE world, inside the open
	 * transaction. Construction force-copies the asset's media settings onto the stage (DisplayClusterRootActorEditor.cpp,
	 * PropagateMediaSettingsFromDefault_Editor), so the stage objects it changes are recorded and replicated.
	 */
	void PropagateMediaToStages(UDisplayClusterBlueprint& Blueprint)
	{
		UClass* GeneratedClass = Blueprint.GeneratedClass;
		UObject* ClassDefaultObject = GeneratedClass ? GeneratedClass->GetDefaultObject(false) : nullptr;
		if (!ClassDefaultObject)
		{
			return;
		}

		TArray<UObject*> Instances;
		ClassDefaultObject->GetArchetypeInstances(Instances);

		for (UObject* Instance : Instances)
		{
			ADisplayClusterRootActor* Stage = Cast<ADisplayClusterRootActor>(Instance);
			if (!IsValid(Stage) || Stage->IsTemplate())
			{
				continue;
			}

			const UWorld* World = Stage->GetWorld();
			if (!World || World->IsPlayInEditor())
			{
				continue;
			}

			// The copy doesn't call Modify(); record the stage's objects it overwrites
			Stage->Modify();
			if (UDisplayClusterConfigurationData* StageConfig = Stage->GetConfigData())
			{
				if (StageConfig->Cluster)
				{
					for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodeIt : StageConfig->Cluster->Nodes)
					{
						if (NodeIt.Value)
						{
							NodeIt.Value->Modify();
							for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& ViewportIt : NodeIt.Value->Viewports)
							{
								if (ViewportIt.Value)
								{
									ViewportIt.Value->Modify();
								}
							}
						}
					}
				}
			}

			TArray<UDisplayClusterICVFXCameraComponent*> StageCameras;
			Stage->GetComponents(StageCameras);
			for (UDisplayClusterICVFXCameraComponent* StageCamera : StageCameras)
			{
				if (StageCamera)
				{
					StageCamera->Modify();
				}
			}

			// ADisplayClusterRootActor's override is protected; call it through AActor's public declaration
			AActor* StageActor = Stage;
			StageActor->RerunConstructionScripts();
		}
	}
}

void UDisplayClusterConfiguratorEditorSubsystem::ConfigureMediaTiles(UDisplayClusterBlueprint* Blueprint, const FDisplayClusterMediaTileSetup& Setup)
{
	using namespace UE::DisplayClusterConfigurator;

	// Validate everything before changing anything
	MediaTiles::FTileLayoutPlan Plan;
	FString Error;
	if (!MediaTiles::PlanTileLayout(Blueprint, Setup, Plan, Error))
	{
		UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("ConfigureMediaTiles: %s"), *Error));
		return;
	}

	if (!Blueprint || !Plan.Owner)
	{
		UE::DisplayCluster::Script::RaiseError(TEXT("ConfigureMediaTiles: the target has no media settings"));
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("ConfigureMediaTiles", "Configure Media Tiles"), !GIsTransacting);

	Plan.Owner->Modify();
	MediaTiles::ApplyTileLayout(Plan);

	// Initializes stream addresses/ports, as the dialog's re-initialization request does
	const int32 NumInitialized = MediaTiles::InitializeMediaObjects(Blueprint, Plan.Owner, true);
	UE_LOGF(DisplayClusterConfiguratorLog, Log, "ConfigureMediaTiles: %ls %ls laid out as %dx%d tiles, %d media objects initialized",
		*Blueprint->GetName(), *Setup.TargetName, Plan.Layout.X, Plan.Layout.Y, NumInitialized);

	FDisplayClusterConfiguratorUtils::MarkDisplayClusterBlueprintAsModified(Blueprint, false);
	MediaTiles::Private::PropagateMediaToStages(*Blueprint);
}

int32 UDisplayClusterConfiguratorEditorSubsystem::InitializeMediaObjects(UDisplayClusterBlueprint* Blueprint)
{
	using namespace UE::DisplayClusterConfigurator;

	if (!Blueprint)
	{
		UE::DisplayCluster::Script::RaiseError(TEXT("InitializeMediaObjects: Blueprint is null"));
		return 0;
	}

	if (!MediaTiles::IsMediaAutoInitializationEnabled())
	{
		UE_LOGF(DisplayClusterConfiguratorLog, Log, "InitializeMediaObjects: nDisplay.Media.MediaAutoInitialization is 0, nothing initialized");
		return 0;
	}

	FScopedTransaction Transaction(LOCTEXT("InitializeMediaObjects", "Initialize Media Objects"), !GIsTransacting);

	const int32 NumInitialized = MediaTiles::InitializeMediaObjects(Blueprint);
	if (NumInitialized > 0)
	{
		FDisplayClusterConfiguratorUtils::MarkDisplayClusterBlueprintAsModified(Blueprint, false);
		MediaTiles::Private::PropagateMediaToStages(*Blueprint);
	}

	return NumInitialized;
}

namespace UE::DisplayClusterConfigurator::BloomMedia::Private
{
	/** Resolves NodeIds to the cluster's own spelling (ids match case-insensitively). Raises and returns false on an unknown id. */
	bool ResolveNodeIds(const UDisplayClusterConfigurationCluster& Cluster, const TArray<FString>& NodeIds, const TCHAR* ListName, TSet<FString>& OutNodeIds)
	{
		TArray<FString> ClusterNodeIds;
		Cluster.Nodes.GetKeys(ClusterNodeIds);
		ClusterNodeIds.Sort();

		for (const FString& NodeId : NodeIds)
		{
			const FString* ClusterNodeId = ClusterNodeIds.FindByPredicate([&NodeId](const FString& Candidate)
				{
					return Candidate.Equals(NodeId, ESearchCase::IgnoreCase);
				});

			if (!ClusterNodeId)
			{
				UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("ConfigureBloomMedia: %s has '%s', which isn't a cluster node (nodes: %s)"),
					ListName, *NodeId, *FString::Join(ClusterNodeIds, TEXT(", "))));
				return false;
			}

			OutNodeIds.Add(*ClusterNodeId);
		}

		return true;
	}

	/** The chain from a config down to its seamless bloom settings, as the details panel reports a change inside them. */
	bool BuildBloomSettingsChain(FEditPropertyChain& OutChain)
	{
		FProperty* StageSettingsProperty = FindFProperty<FProperty>(UDisplayClusterConfigurationData::StaticClass(),
			GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationData, StageSettings));
		FProperty* BloomSettingsProperty = FindFProperty<FProperty>(FDisplayClusterConfigurationICVFX_StageSettings::StaticStruct(),
			GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationICVFX_StageSettings, BloomSettings));
		if (StageSettingsProperty == nullptr || BloomSettingsProperty == nullptr)
		{
			return false;
		}

		OutChain.AddHead(StageSettingsProperty);
		OutChain.AddTail(BloomSettingsProperty);
		OutChain.SetActiveMemberPropertyNode(StageSettingsProperty);
		OutChain.SetActivePropertyNode(BloomSettingsProperty);
		return true;
	}
}

void UDisplayClusterConfiguratorEditorSubsystem::ConfigureBloomMedia(UDisplayClusterBlueprint* Blueprint, TSubclassOf<UMediaOutput> MediaOutputClass, TSubclassOf<UMediaSource> MediaSourceClass,
	const TArray<FString>& MapNodeIds, const TArray<FString>& RenderNodeIds)
{
	using namespace UE::DisplayClusterConfigurator;
	using UE::DisplayCluster::Script::RaiseError;

	UDisplayClusterConfigurationData* ConfigData = Blueprint ? Blueprint->GetOrLoadConfig() : nullptr;
	if (!ConfigData || !ConfigData->Cluster)
	{
		RaiseError(Blueprint ? TEXT("ConfigureBloomMedia: the asset has no cluster") : TEXT("ConfigureBloomMedia: Blueprint is null"));
		return;
	}

	if (!MediaOutputClass || MediaOutputClass->HasAnyClassFlags(CLASS_Abstract))
	{
		RaiseError(FString::Printf(TEXT("ConfigureBloomMedia: MediaOutputClass must be a media output class that isn't abstract (got %s)"), *GetNameSafe(MediaOutputClass.Get())));
		return;
	}

	if (!MediaSourceClass || MediaSourceClass->HasAnyClassFlags(CLASS_Abstract))
	{
		RaiseError(FString::Printf(TEXT("ConfigureBloomMedia: MediaSourceClass must be a media source class that isn't abstract (got %s)"), *GetNameSafe(MediaSourceClass.Get())));
		return;
	}

	TSet<FString> MapNodes;
	TSet<FString> RenderNodes;
	if (MapNodeIds.IsEmpty() && RenderNodeIds.IsEmpty())
	{
		BloomMedia::GetDefaultNodes(*ConfigData, MapNodes, RenderNodes);
	}
	else if (!BloomMedia::Private::ResolveNodeIds(*ConfigData->Cluster, MapNodeIds, TEXT("MapNodeIds"), MapNodes)
		|| !BloomMedia::Private::ResolveNodeIds(*ConfigData->Cluster, RenderNodeIds, TEXT("RenderNodeIds"), RenderNodes))
	{
		return;
	}

	const TArray<FText> Errors = BloomMedia::Validate(*ConfigData, MediaSourceClass->GetDefaultObject(), MediaOutputClass->GetDefaultObject(), MapNodes, RenderNodes);
	if (!Errors.IsEmpty())
	{
		TArray<FString> Messages;
		for (const FText& Error : Errors)
		{
			Messages.Add(Error.ToString());
		}

		RaiseError(FString::Printf(TEXT("ConfigureBloomMedia: %s"), *FString::Join(Messages, TEXT(" "))));
		return;
	}

	FEditPropertyChain PropertyChain;
	if (!BloomMedia::Private::BuildBloomSettingsChain(PropertyChain))
	{
		RaiseError(TEXT("ConfigureBloomMedia: the bloom settings properties weren't found"));
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("ConfigureBloomMedia", "Configure Bloom Media"), !GIsTransacting);

	// PreEditChange calls Modify() and records the old value for the asset's placed stages
	ConfigData->PreEditChange(PropertyChain);
	BloomMedia::Apply(*ConfigData, MediaSourceClass, MediaOutputClass, MapNodes, RenderNodes);

	FPropertyChangedEvent ChangedEvent(PropertyChain.GetActiveNode()->GetValue(), EPropertyChangeType::ValueSet);
	FPropertyChangedChainEvent ChainEvent(PropertyChain, ChangedEvent);
	ConfigData->PostEditChangeChainProperty(ChainEvent);

	UE_LOGF(DisplayClusterConfiguratorLog, Log, "ConfigureBloomMedia: %ls bloom map sent by %d map node(s) through %ls to %d render node(s) through %ls",
		*Blueprint->GetName(), MapNodes.Num(), *MediaOutputClass->GetName(), RenderNodes.Num(), *MediaSourceClass->GetName());

	FDisplayClusterConfiguratorUtils::MarkDisplayClusterBlueprintAsModified(Blueprint, false);
}

#undef LOCTEXT_NAMESPACE
