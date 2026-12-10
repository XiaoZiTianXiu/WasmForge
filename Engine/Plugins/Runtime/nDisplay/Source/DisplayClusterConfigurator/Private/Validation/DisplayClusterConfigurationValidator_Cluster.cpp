// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Validation/DisplayClusterConfigurationValidator_Cluster.h"

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Blueprints/DisplayClusterBlueprintGeneratedClass.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/SCS_Node.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Render/DisplayDevice/Components/DisplayClusterDisplayDeviceBaseComponent.h"

#include "DisplayClusterConfigurationStrings.h"
#include "DisplayClusterConfigurationTypes.h"

#define LOCTEXT_NAMESPACE "DCCfgValidator_Cluster"


UDisplayClusterConfigurationValidator::EValidationPhase UDisplayClusterConfigurationValidator_Cluster::GetValidationPhase() const
{
	return EValidationPhase::Default;
}

FText UDisplayClusterConfigurationValidator_Cluster::GetValidatorName() const
{
	return LOCTEXT("Validator_Name", "Cluster");
}

void UDisplayClusterConfigurationValidator_Cluster::Validate(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData)
{
	check(IsValid(DCBlueprint));
	check(IsValid(ConfigData));

	if (!IsValid(ConfigData->Cluster))
	{
		LogMissingObject(GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationData, Cluster));
		return;
	}

	// Validation functions
	using FValidatorFunc = bool(UDisplayClusterConfigurationValidator_Cluster::*)(const UDisplayClusterBlueprint*, const UDisplayClusterConfigurationData*);
	const TArray<FValidatorFunc> ValidationFunctions =
	{
		&UDisplayClusterConfigurationValidator_Cluster::Validate_NodeExists,
		&UDisplayClusterConfigurationValidator_Cluster::Validate_PrimaryNodeExists,
		&UDisplayClusterConfigurationValidator_Cluster::Validate_OffscreenNodes,
		&UDisplayClusterConfigurationValidator_Cluster::Validate_Viewports,
		&UDisplayClusterConfigurationValidator_Cluster::Validate_Failover,
		&UDisplayClusterConfigurationValidator_Cluster::Validate_PrimaryNodePorts,
		&UDisplayClusterConfigurationValidator_Cluster::Validate_SyncPolicies,
	};

	// Validate...
	for (FValidatorFunc ValidationFunc : ValidationFunctions)
	{
		const bool bCanProceed = (this->*ValidationFunc)(DCBlueprint, ConfigData);
		if (!bCanProceed)
		{
			return;
		}
	}
}

bool UDisplayClusterConfigurationValidator_Cluster::Validate_NodeExists(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData)
{
	// Make sure there is at least one cluster node
	{
		const bool bNodeExist = (ConfigData->Cluster->Nodes.Num() >= 1);
		if (!bNodeExist)
		{
			GetCompilerResults().Error(*LOCTEXT("Result_NoClusterNodesFound", "No cluster nodes found. Please add a cluster node.").ToString());
			return false;
		}
	}

	return true;
}

bool UDisplayClusterConfigurationValidator_Cluster::Validate_PrimaryNodeExists(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData)
{
	// Make sure there is valid primary node ID
	{
		const bool bInvalidPrimaryNodeId = ConfigData->Cluster->PrimaryNode.Id.IsEmpty();
		if (bInvalidPrimaryNodeId)
		{
			GetCompilerResults().Error(*LOCTEXT("Result_NoPrimaryNodeSpecified", "No primary node ID specified. Please set a primary node.").ToString());
			return true; // don't stop validation
		}
	}

	// Make sure there is a node with the primary ID
	{
		const bool bPrimaryNodeExists = ConfigData->Cluster->Nodes.Contains(ConfigData->Cluster->PrimaryNode.Id);
		if (!bPrimaryNodeExists)
		{
			const FString Message = LOCTEXT("Result_PrimaryNodeWIthIdNotFound", "Primary cluster node not found: ").ToString() +
				ConfigData->Cluster->PrimaryNode.Id;

			GetCompilerResults().Error(*Message);
			return true; // don't stop validation
		}
	}

	return true;
}

bool UDisplayClusterConfigurationValidator_Cluster::Validate_OffscreenNodes(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData)
{
	// Iterate through cluster nodes
	for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& ClusterNode : ConfigData->Cluster->Nodes)
	{
		// NOTE: This has been migrated from the original validation pipeline
		// This is a temporary workaround to prevent crashes while dealing with DCRA BP hierarchies. It looks like
		// we don't have a solution to propagate data changes to the assets that have not been instantiated.
		if (ClusterNode.Key.IsEmpty() || !IsValid(ClusterNode.Value))
		{
			continue;
		}

		// Any viewports assigned?
		if (ClusterNode.Value->Viewports.Num() < 1)
		{
			// It's allowed not to have any viewports when rendering offscreen. For example, we're going to render
			// ICVFX inner views only which don't require any viewports. In other cases continue throwing a warning.
			if (!ClusterNode.Value->bRenderHeadless)
			{
				GetCompilerResults().Warning(*LOCTEXT("Result_NoViewports", "Node @@ has no viewports. Please add a viewport.").ToString(), ClusterNode.Value);
			}
		}

		// Warn user about fullscreen + headless
		if (ClusterNode.Value->bRenderHeadless && ClusterNode.Value->bIsFullscreen)
		{
			GetCompilerResults().Warning(
				*LOCTEXT("Result_HeadlessAndFullscreen", "Node @@ has both 'headless' and 'fullscreen' flags set. It's not forbidden but make sure it's intentional as the backbuffer will have the desktop's size.").ToString(),
				ClusterNode.Value
			);
		}
	}

	return true;
}

bool UDisplayClusterConfigurationValidator_Cluster::Validate_Viewports(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData)
{
	TMap<FString, UDisplayClusterConfigurationViewport*> ViewportsByName;

	// Iterate through cluster nodes
	for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& ClusterNode : ConfigData->Cluster->Nodes)
	{
		// NOTE: This has been migrated from the original validation pipeline
		// This is a temporary workaround to prevent crashes while dealing with DCRA BP hierarchies. It looks like
		// we don't have a solution to propagate data changes to the assets that have not been instantiated.
		if (ClusterNode.Key.IsEmpty() || !ClusterNode.Value)
		{
			continue;
		}

		// Iterate through node viewports
		for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& Viewport : ClusterNode.Value->Viewports)
		{
			// NOTE: This has been migrated from the original validation pipeline
			// This is a temporary workaround to prevent crashes while dealing with DCRA BP hierarchies. It looks like
			// we don't have a solution to propagate data changes to the assets that have not been instantiated.
			if (Viewport.Key.IsEmpty() || !Viewport.Value)
			{
				continue;
			}

			const FString ViewportName = Viewport.Value->GetName();

			// Check that no two viewports have the same name
			if (UDisplayClusterConfigurationViewport** ExistingViewport = ViewportsByName.Find(ViewportName))
			{
				GetCompilerResults().Error(
					*LOCTEXT("Result_DuplicateViewportName", "Viewport @@ uses the same name as viewport @@.").ToString(),
					Viewport.Value,
					*ExistingViewport
				);
			}
			else
			{
				ViewportsByName.Add(ViewportName, Viewport.Value);

				// Check display device
				if (!Viewport.Value->DisplayDeviceName.IsEmpty())
				{
					// Only check if bp class has been generated and component owner instantiated. Otherwise native
					// components can't be easily found since the CDO has already been cleared at this point.
					if (UBlueprintGeneratedClass* GenClass = DCBlueprint->GetGeneratedClass())
					{
						if (AActor* ActorOwner = GenClass->SimpleConstructionScript->GetComponentEditorActorInstance())
						{
							bool bDisplayDeviceFound = false;

							// Blueprint component
							if (const USCS_Node* SCSNode = GenClass->SimpleConstructionScript->FindSCSNode(*Viewport.Value->DisplayDeviceName))
							{
								if (Cast<UDisplayClusterDisplayDeviceBaseComponent>(SCSNode->GetActualComponentTemplate(GenClass)))
								{
									bDisplayDeviceFound = true;
								}
							}

							// Native component
							if (!bDisplayDeviceFound && FindObjectFast<UDisplayClusterDisplayDeviceBaseComponent>(ActorOwner, *Viewport.Value->DisplayDeviceName))
							{
								bDisplayDeviceFound = true;
							}

							if (!bDisplayDeviceFound)
							{
								const FText Message = FText::Format(
									LOCTEXT("Result_DisplayDeviceNotFound", "Could not find display device component '{0}' for viewport @@."),
									FText::FromString(Viewport.Value->DisplayDeviceName)
								);

								GetCompilerResults().Error(*Message.ToString(), Viewport.Value);
							}
						}
					}
				}
			}

			// Make sure projection policy is set
			if (Viewport.Value->ProjectionPolicy.Type.IsEmpty())
			{
				GetCompilerResults().Warning(*LOCTEXT("Result_ProjectionPolicyNotSet", "No projection policy assigned to viewport @@.").ToString(), Viewport.Value);
			}
		}
	}

	return true;
}

bool UDisplayClusterConfigurationValidator_Cluster::Validate_Failover(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData)
{
	const UDisplayClusterConfigurationCluster* Cluster = ConfigData->Cluster;
	const FDisplayClusterConfigurationFailoverSettings& Failover = Cluster->Failover;

	struct FNodeList
	{
		FText Name;
		const FDisplayClusterConfigurationClusterItemReferenceList* List;
	};

	const FNodeList NodeLists[] =
	{
		{ LOCTEXT("FailoverList_PrimaryBackups", "Prioritized Primary Backups"), &Failover.PrimaryBackups },
		{ LOCTEXT("FailoverList_CriticalNodes", "Critical Nodes"), &Failover.CriticalNodes },
	};

	for (const FNodeList& NodeList : NodeLists)
	{
		for (const FString& NodeId : NodeList.List->ItemNames)
		{
			if (!Cluster->Nodes.Contains(NodeId))
			{
				const FText Message = FText::Format(
					LOCTEXT("Result_FailoverNodeNotFound", "Failover list '{0}' of @@ names cluster node '{1}', which doesn't exist."),
					NodeList.Name,
					FText::FromString(NodeId));

				GetCompilerResults().Error(*Message.ToString(), Cluster);
			}
		}
	}

	return true;
}

bool UDisplayClusterConfigurationValidator_Cluster::Validate_PrimaryNodePorts(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData)
{
	// Ports below 1024 are reserved by the OS; uint16 can't exceed 65535
	constexpr int32 MinPort = 1024;

	const UDisplayClusterConfigurationCluster* Cluster = ConfigData->Cluster;
	const FDisplayClusterConfigurationPrimaryNodePorts& Ports = Cluster->PrimaryNode.Ports;

	struct FNamedPort
	{
		const TCHAR* Name;
		int32 Port;
	};

	const TArray<FNamedPort> NamedPorts =
	{
		{ GET_MEMBER_NAME_STRING_CHECKED(FDisplayClusterConfigurationPrimaryNodePorts, ClusterSync), Ports.ClusterSync },
		{ GET_MEMBER_NAME_STRING_CHECKED(FDisplayClusterConfigurationPrimaryNodePorts, ClusterEventsJson), Ports.ClusterEventsJson },
		{ GET_MEMBER_NAME_STRING_CHECKED(FDisplayClusterConfigurationPrimaryNodePorts, ClusterEventsBinary), Ports.ClusterEventsBinary },
	};

	for (int32 Index = 0; Index < NamedPorts.Num(); ++Index)
	{
		const FNamedPort& NamedPort = NamedPorts[Index];

		if (NamedPort.Port < MinPort)
		{
			const FText Message = FText::Format(
				LOCTEXT("Result_PortOutOfRange", "Primary node port {0} of @@ is {1}. Ports must be in the range 1024-65535."),
				FText::FromString(FString(NamedPort.Name)),
				FText::AsNumber(NamedPort.Port, &FNumberFormattingOptions::DefaultNoGrouping()));

			GetCompilerResults().Error(*Message.ToString(), Cluster);
		}

		for (int32 OtherIndex = Index + 1; OtherIndex < NamedPorts.Num(); ++OtherIndex)
		{
			if (NamedPort.Port == NamedPorts[OtherIndex].Port)
			{
				const FText Message = FText::Format(
					LOCTEXT("Result_DuplicatePort", "Primary node ports {0} and {1} of @@ both use port {2}. Each port must be different."),
					FText::FromString(FString(NamedPort.Name)),
					FText::FromString(FString(NamedPorts[OtherIndex].Name)),
					FText::AsNumber(NamedPort.Port, &FNumberFormattingOptions::DefaultNoGrouping()));

				GetCompilerResults().Error(*Message.ToString(), Cluster);
			}
		}
	}

	return true;
}

bool UDisplayClusterConfigurationValidator_Cluster::Validate_SyncPolicies(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData)
{
	using namespace DisplayClusterConfigurationStrings::config::cluster;

	const UDisplayClusterConfigurationCluster* Cluster = ConfigData->Cluster;

	// The names the runtime accepts. UDisplayClusterConfigurationData::RenderSyncPolicies lists only the ones the editor offers.
	const TArray<FString> RenderSyncTypes =
	{
		render_sync::None,
		render_sync::Ethernet,
		render_sync::EthernetBarrier,
		render_sync::Nvidia,
		render_sync::NvidiaSwapBarrier,
		render_sync::NvidiaSwapGroup,
		render_sync::NvidiaPresentBarrier,
	};

	const TArray<FString> InputSyncTypes =
	{
		input_sync::InputSyncPolicyNone,
		input_sync::InputSyncPolicyReplicatePrimary,
	};

	auto ValidatePolicy = [Cluster](const FDisplayClusterConfigurationPolymorphicEntity& Policy, const TArray<FString>& KnownTypes, const FText& PolicyName)
	{
#if WITH_EDITORONLY_DATA
		// Custom policies are registered at runtime by other plugins
		if (Policy.bIsCustom)
		{
			return;
		}
#endif

		const bool bIsKnown = KnownTypes.ContainsByPredicate([&Policy](const FString& KnownType)
			{
				return KnownType.Equals(Policy.Type, ESearchCase::IgnoreCase);
			});

		// A warning, as a plugin can register more types at runtime
		if (!bIsKnown)
		{
			const FText Message = FText::Format(
				LOCTEXT("Result_UnknownSyncPolicy", "{0} type '{1}' of @@ is not a built-in type ({2}). It works only if a plugin registers it at runtime."),
				PolicyName,
				FText::FromString(Policy.Type),
				FText::FromString(FString::Join(KnownTypes, TEXT(", "))));

			GetCompilerResults().Warning(*Message.ToString(), Cluster);
		}
	};

	ValidatePolicy(Cluster->Sync.RenderSyncPolicy, RenderSyncTypes, LOCTEXT("RenderSyncPolicyName", "Render sync policy"));
	ValidatePolicy(Cluster->Sync.InputSyncPolicy, InputSyncTypes, LOCTEXT("InputSyncPolicyName", "Input sync policy"));

	return true;
}

#undef LOCTEXT_NAMESPACE
