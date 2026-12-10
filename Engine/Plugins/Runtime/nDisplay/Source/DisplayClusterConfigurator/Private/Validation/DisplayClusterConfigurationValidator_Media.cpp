// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Validation/DisplayClusterConfigurationValidator_Media.h"

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Components/DisplayClusterICVFXCameraComponent.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Kismet2/CompilerResultsLog.h"

#include "DisplayClusterConfigurationTypes.h"

#define LOCTEXT_NAMESPACE "DCCfgValidator_Media"


UDisplayClusterConfigurationValidator::EValidationPhase UDisplayClusterConfigurationValidator_Media::GetValidationPhase() const
{
	return EValidationPhase::Default;
}

FText UDisplayClusterConfigurationValidator_Media::GetValidatorName() const
{
	return LOCTEXT("Validator_Name", "Media");
}

void UDisplayClusterConfigurationValidator_Media::Validate(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData)
{
	check(IsValid(DCBlueprint));
	check(IsValid(ConfigData));

	if (!IsValid(ConfigData->Cluster))
	{
		LogMissingObject(GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationData, Cluster));
		return;
	}

	// Clean before
	ResetTempData();

	// Save for the validation methods
	ConfigDataBeingValidated = ConfigData;

	// Clean after
	ON_SCOPE_EXIT
	{
		ResetTempData();
	};

	// Validation functions
	using FValidatorFunc = void(UDisplayClusterConfigurationValidator_Media::*)(const UDisplayClusterBlueprint*, const UDisplayClusterConfigurationData*);
	const TArray<FValidatorFunc> ValidationFunctions =
	{
		&UDisplayClusterConfigurationValidator_Media::Validate_Backbuffer,
		&UDisplayClusterConfigurationValidator_Media::Validate_Viewports,
		&UDisplayClusterConfigurationValidator_Media::Validate_Cameras,
	};

	// Validate...
	for (FValidatorFunc ValidationFunc : ValidationFunctions)
	{
		(this->*ValidationFunc)(DCBlueprint, ConfigData);
	}
}

void UDisplayClusterConfigurationValidator_Media::Validate_Backbuffer(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData)
{
	for (const auto& [Id, Node] : ConfigData->Cluster->Nodes)
	{
		if (!IsValid(Node))
		{
			continue;
		}

		const FDisplayClusterConfigurationMediaNodeBackbuffer& MediaSettings = Node->MediaSettings;

		// Skip if media disabled
		if (!MediaSettings.bEnable)
		{
			continue;
		}

		// Enabled, but no media assigned
		{
			const bool bHasMediaAssigned = MediaSettings.IsMediaOutputAssigned();
			if (!bHasMediaAssigned)
			{
				GetCompilerResults().Warning(*LOCTEXT("Result_Node_EnabledWithNoMedia", "Node @@ has enabled media, but no media configured").ToString(), Node);
				continue;
			}
		}

		// Fullframe output
		{
			const bool bHasInvalidMedia = MediaSettings.MediaOutputs.ContainsByPredicate(
				[](const FDisplayClusterConfigurationMediaOutput& Item)
				{
					return !IsValid(Item.MediaOutput);
				});

			if (bHasInvalidMedia)
			{
				GetCompilerResults().Warning(*LOCTEXT("Result_Node_InvalidFullFrameMedia", "Node @@ has invalid full frame media output configuration").ToString(), Node);
			}
		}

		// Tiled output
		{
			// If disabled, skip tiles validation
			if (MediaSettings.TiledSplitLayout == FIntPoint{1, 1})
			{
				continue;
			}

			// Validate layout
			{
				const FIntPoint MaxLayout = UE::nDisplay::Configuration::Media::GetMaxTileLayout();
				const bool bValidLayout = UE::nDisplay::Configuration::Media::IsValidLayout(MediaSettings.TiledSplitLayout, MaxLayout);
				if (!bValidLayout)
				{
					GetCompilerResults().Warning(*LOCTEXT("Result_Node_InvalidTileLayout", "Node @@ has invalid tile layout").ToString(), Node);
				}
			}

			// Validate tiles
			for (const FDisplayClusterConfigurationMediaUniformTileOutput& TileOutput : MediaSettings.TiledMediaOutputs)
			{
				const FText PosX = FText::AsNumber(TileOutput.Position.X);
				const FText PosY = FText::AsNumber(TileOutput.Position.Y);

				// Validate tile coordinate
				const bool bValidTilePos = UE::nDisplay::Configuration::Media::IsValidTileCoordinate(TileOutput.Position, MediaSettings.TiledSplitLayout);
				if (!bValidTilePos)
				{
					GetCompilerResults().Warning(
						*FText::Format(
							LOCTEXT("Result_Node_InvalidTilePos", "Node @@ has an invalid tile coordinate: {0}x{1}"),
							PosX,
							PosY
						).ToString(),
						Node
					);
				}

				// Validate tile media
				if (bValidTilePos && !IsValid(TileOutput.MediaOutput))
				{
					GetCompilerResults().Warning(
						*FText::Format(
							LOCTEXT("Result_Node_InvalidTileMedia", "Node @@ has an invalid media configuration: {0}x{1}"),
							PosX,
							PosY
						).ToString(),
						Node
					);
				}
			}
		}
	}
}

void UDisplayClusterConfigurationValidator_Media::Validate_Viewports(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData)
{
	// Iterate through cluster nodes
	for (const auto& [NodeId, ClusterNode] : ConfigData->Cluster->Nodes)
	{
		if (!IsValid(ClusterNode))
		{
			continue;
		}

		// Iterate through viewports
		for (const auto& [VpId, Viewport] : ClusterNode->Viewports)
		{
			if (!IsValid(Viewport))
			{
				continue;
			}

			const FDisplayClusterConfigurationMediaViewport& MediaSettings = Viewport->RenderSettings.Media;

			// Skip if media is disabled
			if (!MediaSettings.bEnable)
			{
				continue;
			}

			// Has any valid media
			{
				const bool bHasMedia = (MediaSettings.IsMediaInputAssigned() || MediaSettings.IsMediaOutputAssigned());
				if (!bHasMedia)
				{
					GetCompilerResults().Warning(
						*LOCTEXT("Result_Viewport_NoMediaConfigured", "Viewport @@ at node @@ has no valid media settings").ToString(),
						Viewport,
						ClusterNode
					);
				}
			}

			// Validate media outputs
			if (MediaSettings.MediaOutputs.Num() > 0)
			{
				for (int32 MediaOutputIdx = 0; MediaOutputIdx < MediaSettings.MediaOutputs.Num(); ++MediaOutputIdx)
				{
					const FDisplayClusterConfigurationMediaOutput& MediaOutputItem = MediaSettings.MediaOutputs[MediaOutputIdx];
					if (!IsValid(MediaOutputItem.MediaOutput))
					{
						GetCompilerResults().Warning(
							*FText::Format(
								LOCTEXT("Result_Viewport_InvalidMediaOutput", "Viewport @@ at node @@ has invalid media output settings at slot #{0}"),
								FText::AsNumber(MediaOutputIdx)
							).ToString(),
							Viewport,
							ClusterNode
						);
					}
				}
			}
		}
	}
}

void UDisplayClusterConfigurationValidator_Media::Validate_Cameras(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData)
{
	if (DCBlueprint && DCBlueprint->SimpleConstructionScript)
	{
		const TArray<USCS_Node*>& SCSNodes = DCBlueprint->SimpleConstructionScript->GetAllNodes();

		// Iterate over all SCS nodes
		for (const USCS_Node* const SCSNode : SCSNodes)
		{
			if (SCSNode && SCSNode->ComponentTemplate)
			{
				// Filter ICVFX camera components
				const UActorComponent* const ComponentTemplate = SCSNode->ComponentTemplate;
				if (const UDisplayClusterICVFXCameraComponent* const ICVFXCameraComponent = Cast<UDisplayClusterICVFXCameraComponent>(ComponentTemplate))
				{
					// Validate media settings
					const FDisplayClusterConfigurationMediaICVFX& MediaSettings = ICVFXCameraComponent->CameraSettings.RenderSettings.Media;

					// Skip if media disabled
					if (!MediaSettings.bEnable)
					{
						continue;
					}

					// Validate full frame media
					if (MediaSettings.SplitType == EDisplayClusterConfigurationMediaSplitType::FullFrame)
					{
						const uint32 ValidInputs  = Validate_Camera_Input_Fullframe(ICVFXCameraComponent);
						const uint32 ValidOutputs = Validate_Camera_Output_Fullframe(ICVFXCameraComponent);

						if (ValidInputs == 0 && ValidOutputs == 0)
						{
							GetCompilerResults().Warning(
								*LOCTEXT("Result_Camera_FullFrame_NotValidGroupsFound", "Camera @@ has no valid full frame media groups").ToString(),
								ICVFXCameraComponent
							);
						}
					}
					// Validate tile
					else if (MediaSettings.SplitType == EDisplayClusterConfigurationMediaSplitType::UniformTiles)
					{
						// Validate layout
						{
							const FIntPoint MaxLayout = UE::nDisplay::Configuration::Media::GetMaxTileLayout();
							const bool bValidLayout = UE::nDisplay::Configuration::Media::IsValidLayout(MediaSettings.TiledSplitLayout, MaxLayout);
							if (!bValidLayout)
							{
								GetCompilerResults().Warning(
									*LOCTEXT("Result_Camera_Tiles_InvalidLayout", "Camera @@ has an invalid tiles layout").ToString(),
									ICVFXCameraComponent
								);
							}
						}

						// Validate 'render unbound'
						{
							for (const FString& NodeId : MediaSettings.ClusterNodesToRenderUnboundTiles.ItemNames)
							{
								const bool bValidNodeId = DoesClusterNodeExist(NodeId);
								if (!bValidNodeId)
								{
									GetCompilerResults().Warning(
										*LOCTEXT("Result_Camera_Tiles_InvalidNodeIdForUnboundTile", "Camera @@ has an invalid node ID in the 'Render Unbound Tiles' list").ToString(),
										ICVFXCameraComponent
									);
								}
							}
						}

						// Validate tile input & output
						{
							const uint32 ValidInputs  = Validate_Camera_Input_Tiled(ICVFXCameraComponent);
							const uint32 ValidOutputs = Validate_Camera_Output_Tiled(ICVFXCameraComponent);

							if (ValidInputs == 0 && ValidOutputs == 0)
							{
								GetCompilerResults().Warning(
									*LOCTEXT("Result_Camera_Tiles_NotValidGroupsFound", "Camera @@ has no valid tile media groups").ToString(),
									ICVFXCameraComponent
								);
							}
						}
					}
				}
			}
		}
	}
}

uint32 UDisplayClusterConfigurationValidator_Media::Validate_Camera_Input_Fullframe(const UDisplayClusterICVFXCameraComponent* ICVFXCameraComponent)
{
	const FDisplayClusterConfigurationMediaICVFX& MediaSettings = ICVFXCameraComponent->CameraSettings.RenderSettings.Media;

	uint32 ValidItemsNum = 0;

	for (int32 GroupIdx = 0; GroupIdx < MediaSettings.MediaInputGroups.Num(); ++GroupIdx)
	{
		bool bThisGroupIsConsideredValid = true;

		const FDisplayClusterConfigurationMediaInputGroup& Group = MediaSettings.MediaInputGroups[GroupIdx];

		// Make sure this group is bound to at least one cluster node
		if (Group.ClusterNodes.ItemNames.Num() < 1)
		{
			GetCompilerResults().Warning(
				*FText::Format(
					LOCTEXT("Result_Camera_Input_FullFrame_NotBound", "Camera @@ has no cluster node binding for the full frame media input group #{0}"),
					FText::AsNumber(GroupIdx)
				).ToString(),
				ICVFXCameraComponent
			);

			// This group is considered invalid if it's not bound
			bThisGroupIsConsideredValid = false;
		}

		// Make sure all the node IDs are valid, and the corresponding cluster nodes exist in the cluster configuration
		for (const FString& NodeId : Group.ClusterNodes.ItemNames)
		{
			const bool bValidNodeId = DoesClusterNodeExist(NodeId);
			if (!bValidNodeId)
			{
				GetCompilerResults().Warning(
					*FText::Format(
						LOCTEXT("Result_Camera_Input_FullFrame_InvalidNodeId", "Camera @@ has an invalid node ID in the media input group #{0}"),
						FText::AsNumber(GroupIdx)
					).ToString(),
					ICVFXCameraComponent
				);
			}
		}

		// Make sure the media source is valid for this group
		if (!IsValid(Group.MediaSource))
		{
			GetCompilerResults().Warning(
				*FText::Format(
					LOCTEXT("Result_Camera_Input_FullFrame_InvalidMediaSource", "Camera @@ has an invalid media source in the media input group #{0}"),
					FText::AsNumber(GroupIdx)
				).ToString(),
				ICVFXCameraComponent
			);

			// This group is considered invalid if it's not bound
			bThisGroupIsConsideredValid = false;
		}

		// Count valid groups
		if (bThisGroupIsConsideredValid)
		{
			++ValidItemsNum;
		}
	}

	return ValidItemsNum;
}

uint32 UDisplayClusterConfigurationValidator_Media::Validate_Camera_Input_Tiled(const UDisplayClusterICVFXCameraComponent* ICVFXCameraComponent)
{
	const FDisplayClusterConfigurationMediaICVFX& MediaSettings = ICVFXCameraComponent->CameraSettings.RenderSettings.Media;

	uint32 ValidItemsNum = 0;

	for (int32 GroupIdx = 0; GroupIdx < MediaSettings.TiledMediaInputGroups.Num(); ++GroupIdx)
	{
		bool bThisGroupIsConsideredValid = true;

		const FDisplayClusterConfigurationMediaTiledInputGroup& Group = MediaSettings.TiledMediaInputGroups[GroupIdx];

		// Make sure this group is bound to at least one cluster node
		if (Group.ClusterNodes.ItemNames.Num() < 1)
		{
			GetCompilerResults().Warning(
				*FText::Format(
					LOCTEXT("Result_Camera_Input_Tiles_NotBound", "Camera @@ has no cluster node binding for the tiled media input group #{0}"),
					FText::AsNumber(GroupIdx)
				).ToString(),
				ICVFXCameraComponent
			);

			// This group is considered invalid if it's not bound
			bThisGroupIsConsideredValid = false;
		}

		// Make sure all the node IDs are valid, and the corresponding cluster nodes exist in the cluster configuration
		for (const FString& NodeId : Group.ClusterNodes.ItemNames)
		{
			const bool bValidNodeId = DoesClusterNodeExist(NodeId);
			if (!bValidNodeId)
			{
				GetCompilerResults().Warning(
					*FText::Format(
						LOCTEXT("Result_Camera_Input_Tiles_InvalidNodeId", "Camera @@ has an invalid node ID in the media input group #{0}"),
						FText::AsNumber(GroupIdx)
					).ToString(),
					ICVFXCameraComponent
				);
			}
		}

		// Make sure there is at least one tile
		if (Group.Tiles.Num() < 1)
		{
			GetCompilerResults().Warning(
				*FText::Format(
					LOCTEXT("Result_Camera_Input_Tiles_NoTilesFound", "Camera @@ has no tiles in the media input group #{0}"),
					FText::AsNumber(GroupIdx)
				).ToString(),
				ICVFXCameraComponent
			);

			// This group is considered invalid if it's not bound
			bThisGroupIsConsideredValid = false;
		}

		bool bHasValidTile = false;

		// Validate tiles in the group
		for(int32 TileIdx = 0; TileIdx < Group.Tiles.Num(); ++TileIdx)
		{
			const FDisplayClusterConfigurationMediaUniformTileInput& Tile = Group.Tiles[TileIdx];

			bool bThisTileIsConsideredValid = true;

			// Make sure the tile coordinate is valid
			{
				const bool bValidTilePos = UE::nDisplay::Configuration::Media::IsValidTileCoordinate(Tile.Position, MediaSettings.TiledSplitLayout);
				if (!bValidTilePos)
				{
					GetCompilerResults().Warning(
						*FText::Format(
							LOCTEXT("Result_Camera_Input_Tiles_InvalidTilePos", "Camera @@ has an invalid tile (#{0}) coordinate in the media input group #{1}"),
							FText::AsNumber(TileIdx),
							FText::AsNumber(GroupIdx)
						).ToString(),
						ICVFXCameraComponent
					);

					// Consider this tile as invalid
					bThisTileIsConsideredValid = false;
				}
			}

			// Make sure the media source is valid for this tile
			if (!IsValid(Tile.MediaSource))
			{
				GetCompilerResults().Warning(
					*FText::Format(
						LOCTEXT("Result_Camera_Input_Tiles_InvalidMediaSource", "Camera @@ has an invalid media source in the media input group #{0}, tile (#{1})"),
						FText::AsNumber(GroupIdx),
						FText::AsNumber(TileIdx)
					).ToString(),
					ICVFXCameraComponent
				);

				// Consider this tile as invalid
				bThisTileIsConsideredValid = false;
			}

			bHasValidTile |= bThisTileIsConsideredValid;
		}

		// Invalid if no valid tiles
		bThisGroupIsConsideredValid &= bHasValidTile;

		// Count valid groups
		if (bThisGroupIsConsideredValid)
		{
			++ValidItemsNum;
		}
	}

	return ValidItemsNum;
}

uint32 UDisplayClusterConfigurationValidator_Media::Validate_Camera_Output_Fullframe(const UDisplayClusterICVFXCameraComponent* ICVFXCameraComponent)
{
	const FDisplayClusterConfigurationMediaICVFX& MediaSettings = ICVFXCameraComponent->CameraSettings.RenderSettings.Media;

	uint32 ValidItemsNum = 0;

	for (int32 GroupIdx = 0; GroupIdx < MediaSettings.MediaOutputGroups.Num(); ++GroupIdx)
	{
		bool bThisGroupIsConsideredValid = true;

		const FDisplayClusterConfigurationMediaOutputGroup& Group = MediaSettings.MediaOutputGroups[GroupIdx];

		// Make sure this group is bound to at least one cluster node
		if (Group.ClusterNodes.ItemNames.Num() < 1)
		{
			GetCompilerResults().Warning(
				*FText::Format(
					LOCTEXT("Result_Camera_Output_FullFrame_NotBound", "Camera @@ has no cluster node binding for the full frame media output group #{0}"),
					FText::AsNumber(GroupIdx)
				).ToString(),
				ICVFXCameraComponent
			);

			// This group is considered invalid if it's not bound
			bThisGroupIsConsideredValid = false;
		}

		// Make sure all the node IDs are valid, and the corresponding cluster nodes exist in the cluster configuration
		for (const FString& NodeId : Group.ClusterNodes.ItemNames)
		{
			const bool bValidNodeId = DoesClusterNodeExist(NodeId);
			if (!bValidNodeId)
			{
				GetCompilerResults().Warning(
					*FText::Format(
						LOCTEXT("Result_Camera_Output_FullFrame_InvalidNodeId", "Camera @@ has an invalid node ID in the media output group #{0}"),
						FText::AsNumber(GroupIdx)
					).ToString(),
					ICVFXCameraComponent
				);
			}
		}

		// Make sure the media output is valid for this group
		if (!IsValid(Group.MediaOutput))
		{
			GetCompilerResults().Warning(
				*FText::Format(
					LOCTEXT("Result_Camera_Output_FullFrame_InvalidMediaOutput", "Camera @@ has an invalid media output configuration in the media output group #{0}"),
					FText::AsNumber(GroupIdx)
				).ToString(),
				ICVFXCameraComponent
			);

			// This group is considered invalid if it's not bound
			bThisGroupIsConsideredValid = false;
		}

		// Count valid groups
		if (bThisGroupIsConsideredValid)
		{
			++ValidItemsNum;
		}
	}

	return ValidItemsNum;
}

uint32 UDisplayClusterConfigurationValidator_Media::Validate_Camera_Output_Tiled(const UDisplayClusterICVFXCameraComponent* ICVFXCameraComponent)
{
	const FDisplayClusterConfigurationMediaICVFX& MediaSettings = ICVFXCameraComponent->CameraSettings.RenderSettings.Media;

	uint32 ValidItemsNum = 0;

	for (int32 GroupIdx = 0; GroupIdx < MediaSettings.TiledMediaOutputGroups.Num(); ++GroupIdx)
	{
		bool bThisGroupIsConsideredValid = true;

		const FDisplayClusterConfigurationMediaTiledOutputGroup& Group = MediaSettings.TiledMediaOutputGroups[GroupIdx];

		// Make sure this group is bound to at least one cluster node
		if (Group.ClusterNodes.ItemNames.Num() < 1)
		{
			GetCompilerResults().Warning(
				*FText::Format(
					LOCTEXT("Result_Camera_Output_Tiles_NotBound", "Camera @@ has no cluster node binding for the tiled media output group #{0}"),
					FText::AsNumber(GroupIdx)
				).ToString(),
				ICVFXCameraComponent
			);

			// This group is considered invalid if it's not bound
			bThisGroupIsConsideredValid = false;
		}

		// Make sure all the node IDs are valid, and the corresponding cluster nodes exist in the cluster configuration
		for (const FString& NodeId : Group.ClusterNodes.ItemNames)
		{
			const bool bValidNodeId = DoesClusterNodeExist(NodeId);
			if (!bValidNodeId)
			{
				GetCompilerResults().Warning(
					*FText::Format(
						LOCTEXT("Result_Camera_Output_Tiles_InvalidNodeId", "Camera @@ has an invalid node ID in the media output group #{0}"),
						FText::AsNumber(GroupIdx)
					).ToString(),
					ICVFXCameraComponent
				);
			}
		}

		// Make sure there is at least one tile
		if (Group.Tiles.Num() < 1)
		{
			GetCompilerResults().Warning(
				*FText::Format(
					LOCTEXT("Result_Camera_Output_Tiles_NoTilesFound", "Camera @@ has no tiles in the media output group #{0}"),
					FText::AsNumber(GroupIdx)
				).ToString(),
				ICVFXCameraComponent
			);

			// This group is considered invalid if it's not bound
			bThisGroupIsConsideredValid = false;
		}

		bool bHasValidTile = false;

		// Validate tiles in the group
		for (int32 TileIdx = 0; TileIdx < Group.Tiles.Num(); ++TileIdx)
		{
			const FDisplayClusterConfigurationMediaUniformTileOutput& Tile = Group.Tiles[TileIdx];

			bool bThisTileIsConsideredValid = true;

			// Make sure the tile coordinate is valid
			{
				const bool bValidTilePos = UE::nDisplay::Configuration::Media::IsValidTileCoordinate(Tile.Position, MediaSettings.TiledSplitLayout);
				if (!bValidTilePos)
				{
					GetCompilerResults().Warning(
						*FText::Format(
							LOCTEXT("Result_Camera_Output_Tiles_InvalidTilePos", "Camera @@ has an invalid tile (#{0}) coordinate in the media output group #{1}"),
							FText::AsNumber(TileIdx),
							FText::AsNumber(GroupIdx)
						).ToString(),
						ICVFXCameraComponent
					);

					// Consider this tile as invalid
					bThisTileIsConsideredValid = false;
				}
			}

			// Make sure the media output is valid for this tile
			if (!IsValid(Tile.MediaOutput))
			{
				GetCompilerResults().Warning(
					*FText::Format(
						LOCTEXT("Result_Camera_Output_Tiles_InvalidMediaOutput", "Camera @@ has an invalid media output settings in the media output group #{0}, tile #{1}"),
						FText::AsNumber(GroupIdx),
						FText::AsNumber(TileIdx)
					).ToString(),
					ICVFXCameraComponent
				);

				// Consider this tile as invalid
				bThisTileIsConsideredValid = false;
			}

			bHasValidTile |= bThisTileIsConsideredValid;
		}

		// Invalid if no valid tiles
		bThisGroupIsConsideredValid &= bHasValidTile;

		// Count valid groups
		if (bThisGroupIsConsideredValid)
		{
			++ValidItemsNum;
		}
	}

	return ValidItemsNum;
}

bool UDisplayClusterConfigurationValidator_Media::DoesClusterNodeExist(const FString& NodeId) const
{
	if (!IsValid(ConfigDataBeingValidated) || !IsValid(ConfigDataBeingValidated->Cluster))
	{
		return false;
	}

	TSet<FString> NodeIds;
	ConfigDataBeingValidated->Cluster->Nodes.GetKeys(NodeIds);

	return NodeIds.Contains(NodeId);
}

void UDisplayClusterConfigurationValidator_Media::ResetTempData()
{
	ConfigDataBeingValidated = nullptr;
}

#undef LOCTEXT_NAMESPACE
