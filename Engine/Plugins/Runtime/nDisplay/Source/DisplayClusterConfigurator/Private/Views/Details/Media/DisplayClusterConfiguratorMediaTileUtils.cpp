// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Views/Details/Media/DisplayClusterConfiguratorMediaTileUtils.h"
#include "Views/Details/Media/DisplayClusterConfiguratorMediaCustomizationCVars.h"
#include "Views/Details/Media/DisplayClusterConfiguratorMediaUtils.h"
#include "DisplayClusterConfigurationTypes_Bloom.h"

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Components/DisplayClusterICVFXCameraComponent.h"
#include "DisplayClusterConfigurationTypes.h"
#include "IDisplayClusterModularFeatureMediaInitializer.h"

#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Features/IModularFeatures.h"
#include "GameFramework/Actor.h"
#include "MediaOutput.h"
#include "MediaSource.h"


namespace UE::DisplayClusterConfigurator::MediaTiles
{
	namespace Private
	{
		/** Flags of new media objects, as the "Configure Tiles" dialog sets them. */
		EObjectFlags GetMediaObjectFlags(const UObject* Owner)
		{
			return Owner->IsInBlueprint() ?
				RF_Public | RF_Transactional | RF_ArchetypeObject :
				RF_Public | RF_Transactional;
		}

		/** Node to host, and nodes per host, in cluster order. */
		void GetHostMaps(const UDisplayClusterConfigurationData& ConfigData, TMap<FString, FString>& OutNodeToHost, TMap<FString, TSet<FString>>& OutHostToNodes)
		{
			if (!ConfigData.Cluster)
			{
				return;
			}

			for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& Node : ConfigData.Cluster->Nodes)
			{
				if (Node.Value)
				{
					OutNodeToHost.Emplace(Node.Key, Node.Value->Host);
					OutHostToNodes.FindOrAdd(Node.Value->Host).Add(Node.Key);
				}
			}
		}

		bool GetCameraOwnerInfo(const UDisplayClusterICVFXCameraComponent& Camera, TArray<FString> CameraNames, FMediaObjectOwnerInfo& OutOwnerInfo)
		{
			// Sort by name to always keep the same ABC-order
			CameraNames.Sort([](const FString& LHS, const FString& RHS)
				{
					return LHS.Compare(RHS, ESearchCase::IgnoreCase) < 0;
				});

			FString OrigCameraName = Camera.GetName();
			OrigCameraName.RemoveFromEnd(TEXT("_GEN_VARIABLE"));

			for (int32 CameraIdx = 0; CameraIdx < CameraNames.Num(); ++CameraIdx)
			{
				if (CameraNames[CameraIdx].Equals(OrigCameraName, ESearchCase::IgnoreCase))
				{
					OutOwnerInfo.OwnerType = FMediaObjectOwnerInfo::EMediaObjectOwnerType::ICVFXCamera;
					OutOwnerInfo.OwnerName = OrigCameraName;
					OutOwnerInfo.OwnerUniqueIdx = static_cast<uint8>(CameraIdx);
					return true;
				}
			}

			return false;
		}

		bool GetNodeOwnerInfo(const UDisplayClusterConfigurationClusterNode& NodeCfg, FMediaObjectOwnerInfo& OutOwnerInfo)
		{
			// Get cluster object holding the node requested
			if (const UDisplayClusterConfigurationCluster* const ClusterCfg = NodeCfg.GetTypedOuter<UDisplayClusterConfigurationCluster>())
			{
				// Find the pair that holds the node requested
				for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodeIt : ClusterCfg->Nodes)
				{
					if (NodeIt.Value == &NodeCfg)
					{
						// Get ABC-sorted list of the cluster nodes
						TArray<FString> NodeIds;
						ClusterCfg->Nodes.GenerateKeyArray(NodeIds);
						NodeIds.Sort();

						// Find node index
						for (int32 NodeIdx = 0; NodeIdx < NodeIds.Num(); ++NodeIdx)
						{
							if (NodeIds[NodeIdx].Equals(NodeIt.Key, ESearchCase::IgnoreCase))
							{
								checkSlow(NodeIdx < TNumericLimits<uint8>::Max());

								OutOwnerInfo.OwnerType = FMediaObjectOwnerInfo::EMediaObjectOwnerType::Backbuffer;
								OutOwnerInfo.OwnerName = NodeIt.Key;
								OutOwnerInfo.OwnerUniqueIdx = static_cast<uint8>(NodeIdx);
								OutOwnerInfo.ClusterNodeUniqueIdx = static_cast<uint8>(NodeIdx);

								return true;
							}
						}
					}
				}
			}

			return false;
		}

		bool GetViewportOwnerInfo(const UDisplayClusterConfigurationViewport& ViewportCfg, FMediaObjectOwnerInfo& OutOwnerInfo)
		{
			// Get cluster node that holds the viewport requested
			if (const UDisplayClusterConfigurationClusterNode* const ClusterNodeCfg = ViewportCfg.GetTypedOuter<UDisplayClusterConfigurationClusterNode>())
			{
				// Find the pair that holds the viewport requested
				for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& ViewportIt : ClusterNodeCfg->Viewports)
				{
					if (ViewportIt.Value == &ViewportCfg)
					{
						// Get ABC-sorted list of the viewport IDs
						TArray<FString> ViewportIds;
						ClusterNodeCfg->Viewports.GenerateKeyArray(ViewportIds);
						ViewportIds.Sort();

						// Find viewport index
						for (int32 ViewportIdx = 0; ViewportIdx < ViewportIds.Num(); ++ViewportIdx)
						{
							if (ViewportIds[ViewportIdx].Equals(ViewportIt.Key, ESearchCase::IgnoreCase))
							{
								checkSlow(ViewportIdx < TNumericLimits<uint8>::Max());

								OutOwnerInfo.OwnerType = FMediaObjectOwnerInfo::EMediaObjectOwnerType::Viewport;
								OutOwnerInfo.OwnerName = ViewportIt.Key;
								OutOwnerInfo.OwnerUniqueIdx = static_cast<uint8>(ViewportIdx);

								// Here we leverage cluster node data provider to get unique cluster node index
								FMediaObjectOwnerInfo TempNodeInfo;
								if (GetNodeOwnerInfo(*ClusterNodeCfg, TempNodeInfo))
								{
									OutOwnerInfo.ClusterNodeUniqueIdx = TempNodeInfo.ClusterNodeUniqueIdx;
								}

								return true;
							}
						}
					}
				}
			}

			return false;
		}

		/** A media object of an asset, with the object holding it and its tile (null for full frame). */
		using FMediaObjectVisitor = TFunctionRef<void(UObject* /*Owner*/, UObject* /*MediaObject*/, const FIntPoint* /*Tile*/)>;

		void ForEachMediaObject(UDisplayClusterBlueprint& Blueprint, const UObject* OnlyOwner, bool bTilesOnly, FMediaObjectVisitor Visitor)
		{
			UDisplayClusterConfigurationData* ConfigData = Blueprint.GetOrLoadConfig();
			if (ConfigData && ConfigData->Cluster)
			{
				for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodeIt : ConfigData->Cluster->Nodes)
				{
					UDisplayClusterConfigurationClusterNode* Node = NodeIt.Value;
					if (!Node)
					{
						continue;
					}

					if (!OnlyOwner || OnlyOwner == Node)
					{
						for (FDisplayClusterConfigurationMediaOutput& Output : Node->MediaSettings.MediaOutputs)
						{
							if (!bTilesOnly)
							{
								Visitor(Node, Output.MediaOutput.Get(), nullptr);
							}
						}

						for (FDisplayClusterConfigurationMediaUniformTileOutput& Tile : Node->MediaSettings.TiledMediaOutputs)
						{
							Visitor(Node, Tile.MediaOutput.Get(), &Tile.Position);
						}
					}

					for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& ViewportIt : Node->Viewports)
					{
						UDisplayClusterConfigurationViewport* Viewport = ViewportIt.Value;
						if (!Viewport || bTilesOnly || (OnlyOwner && OnlyOwner != Viewport))
						{
							continue;
						}

						FDisplayClusterConfigurationMediaViewport& Media = Viewport->RenderSettings.Media;
						Visitor(Viewport, Media.MediaInput.MediaSource.Get(), nullptr);
						for (FDisplayClusterConfigurationMediaOutput& Output : Media.MediaOutputs)
						{
							Visitor(Viewport, Output.MediaOutput.Get(), nullptr);
						}
					}
				}
			}

			if (!Blueprint.SimpleConstructionScript)
			{
				return;
			}

			for (USCS_Node* SCSNode : Blueprint.SimpleConstructionScript->GetAllNodes())
			{
				UDisplayClusterICVFXCameraComponent* Camera = SCSNode ? Cast<UDisplayClusterICVFXCameraComponent>(SCSNode->ComponentTemplate) : nullptr;
				if (!Camera || (OnlyOwner && OnlyOwner != Camera))
				{
					continue;
				}

				FDisplayClusterConfigurationMediaICVFX& Media = Camera->CameraSettings.RenderSettings.Media;
				if (!bTilesOnly)
				{
					for (FDisplayClusterConfigurationMediaInputGroup& Group : Media.MediaInputGroups)
					{
						Visitor(Camera, Group.MediaSource.Get(), nullptr);
					}

					for (FDisplayClusterConfigurationMediaOutputGroup& Group : Media.MediaOutputGroups)
					{
						Visitor(Camera, Group.MediaOutput.Get(), nullptr);
					}
				}

				for (FDisplayClusterConfigurationMediaTiledInputGroup& Group : Media.TiledMediaInputGroups)
				{
					for (FDisplayClusterConfigurationMediaUniformTileInput& Tile : Group.Tiles)
					{
						Visitor(Camera, Tile.MediaSource.Get(), &Tile.Position);
					}
				}

				for (FDisplayClusterConfigurationMediaTiledOutputGroup& Group : Media.TiledMediaOutputGroups)
				{
					for (FDisplayClusterConfigurationMediaUniformTileOutput& Tile : Group.Tiles)
					{
						Visitor(Camera, Tile.MediaOutput.Get(), &Tile.Position);
					}
				}
			}
		}

		/**
		 * Initializes the media of the seamless bloom maps held by OnlyOwner (all of them when null): the stage's map (owner:
		 * the asset's config) and each ICVFX camera's (its Bloom Map). Returns how many were initialized.
		 */
		int32 InitializeBloomMapMedia(UDisplayClusterBlueprint& Blueprint, const UObject* OnlyOwner, const TArray<FString>& CameraNames)
		{
			int32 NumInitialized = 0;
			auto InitializeGroups = [&NumInitialized](TArray<FDisplayClusterConfigurationMediaOutputGroup>& OutputGroups,
				TArray<FDisplayClusterConfigurationMediaInputGroup>& InputGroups, const FMediaObjectOwnerInfo& OwnerInfo)
				{
					TArray<UObject*> MediaObjects;
					for (FDisplayClusterConfigurationMediaOutputGroup& Group : OutputGroups)
					{
						MediaObjects.Add(Group.MediaOutput.Get());
					}
					for (FDisplayClusterConfigurationMediaInputGroup& Group : InputGroups)
					{
						MediaObjects.Add(Group.MediaSource.Get());
					}

					for (UObject* MediaObject : MediaObjects)
					{
						IDisplayClusterModularFeatureMediaInitializer* Initializer = FindMediaInitializer(MediaObject);
						if (Initializer)
						{
							MediaObject->Modify();
							if (InitializeMediaObject(MediaObject, OwnerInfo, nullptr, Initializer))
							{
								++NumInitialized;
							}
						}
					}
				};

			UDisplayClusterConfigurationData* ConfigData = Blueprint.GetOrLoadConfig();
			if (ConfigData && (!OnlyOwner || OnlyOwner == ConfigData))
			{
				FDisplayClusterConfiguration_BloomSettings& BloomSettings = ConfigData->StageSettings.BloomSettings;
				InitializeGroups(BloomSettings.MediaOutputGroups, BloomSettings.MediaInputGroups, FDisplayClusterConfiguratorMediaUtils::GetBloomMapOwnerInfo());
			}

			if (!Blueprint.SimpleConstructionScript)
			{
				return NumInitialized;
			}

			for (USCS_Node* SCSNode : Blueprint.SimpleConstructionScript->GetAllNodes())
			{
				UDisplayClusterICVFXCameraComponent* Camera = SCSNode ? Cast<UDisplayClusterICVFXCameraComponent>(SCSNode->ComponentTemplate) : nullptr;
				FMediaObjectOwnerInfo CameraOwnerInfo;
				if (!Camera || (OnlyOwner && OnlyOwner != Camera) || !GetCameraOwnerInfo(*Camera, CameraNames, CameraOwnerInfo))
				{
					continue;
				}

				FDisplayClusterConfiguration_BloomCameraMap& BloomMap = Camera->CameraSettings.RenderSettings.BloomMap;
				InitializeGroups(BloomMap.MediaOutputGroups, BloomMap.MediaInputGroups,
					FDisplayClusterConfiguratorMediaUtils::GetBloomMapOwnerInfo(CameraOwnerInfo.OwnerName, CameraOwnerInfo.OwnerUniqueIdx));
			}

			return NumInitialized;
		}

		/** Checks that every id names a node of the cluster, and returns the ids as spelled in the cluster, without duplicates. */
		bool ValidateNodeIds(const UDisplayClusterConfigurationCluster& Cluster, const TArray<FString>& NodeIds, const TCHAR* ListName, TArray<FString>& OutNodeIds, FString& OutError)
		{
			OutNodeIds.Reset();
			for (const FString& NodeId : NodeIds)
			{
				const FString* ClusterNodeId = nullptr;
				for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodeIt : Cluster.Nodes)
				{
					if (NodeIt.Value && NodeIt.Key.Equals(NodeId, ESearchCase::IgnoreCase))
					{
						ClusterNodeId = &NodeIt.Key;
						break;
					}
				}

				if (!ClusterNodeId)
				{
					OutError = FString::Printf(TEXT("%s contains '%s', which is not a cluster node of the asset"), ListName, *NodeId);
					return false;
				}

				OutNodeIds.AddUnique(*ClusterNodeId);
			}

			return true;
		}

		/** Checks that Class is a concrete subclass of BaseClass. Null is allowed only when bAllowNull. */
		bool ValidateMediaClass(const UClass* Class, const UClass* BaseClass, bool bAllowNull, const TCHAR* FieldName, FString& OutError)
		{
			if (!Class)
			{
				if (!bAllowNull)
				{
					OutError = FString::Printf(TEXT("%s is null"), FieldName);
				}

				return bAllowNull;
			}

			if (!Class->IsChildOf(BaseClass))
			{
				OutError = FString::Printf(TEXT("%s %s is not a %s"), FieldName, *Class->GetName(), *BaseClass->GetName());
				return false;
			}

			if (Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
			{
				OutError = FString::Printf(TEXT("%s %s is abstract or deprecated"), FieldName, *Class->GetName());
				return false;
			}

			return true;
		}
	}

	TArray<IDisplayClusterModularFeatureMediaInitializer*> GetMediaInitializers()
	{
		// Queried on each call, so initializers registered after startup (e.g. by tests) are seen
		IModularFeatures& ModularFeatures = IModularFeatures::Get();
		IModularFeatures::FScopedLockModularFeatureList ScopedLock;
		return ModularFeatures.GetModularFeatureImplementations<IDisplayClusterModularFeatureMediaInitializer>(IDisplayClusterModularFeatureMediaInitializer::ModularFeatureName);
	}

	IDisplayClusterModularFeatureMediaInitializer* FindMediaInitializer(const UObject* MediaObject)
	{
		if (!MediaObject)
		{
			return nullptr;
		}

		for (IDisplayClusterModularFeatureMediaInitializer* Initializer : GetMediaInitializers())
		{
			if (Initializer && Initializer->IsMediaObjectSupported(MediaObject))
			{
				return Initializer;
			}
		}

		return nullptr;
	}

	bool GetMediaPropagationTypes(const UObject* MediaSource, const UObject* MediaOutput, EMediaStreamPropagationType& OutPropagationTypes)
	{
		for (IDisplayClusterModularFeatureMediaInitializer* Initializer : GetMediaInitializers())
		{
			// Find corresponding media initializer, and get its media propagation compatibilities
			if (Initializer && Initializer->GetSupportedMediaPropagationTypes(MediaSource, MediaOutput, OutPropagationTypes))
			{
				return true;
			}
		}

		return false;
	}

	bool IsMediaAutoInitializationEnabled()
	{
		return CVarMediaAutoInitializationEnabled.GetValueOnGameThread();
	}

	TArray<FString> GetICVFXCameraNames(const AActor* Actor)
	{
		TArray<FString> Names;
		if (Actor)
		{
			TArray<UDisplayClusterICVFXCameraComponent*> ICVFXCameras;
			Actor->GetComponents(ICVFXCameras);
			for (const UDisplayClusterICVFXCameraComponent* Camera : ICVFXCameras)
			{
				if (Camera)
				{
					Names.Add(Camera->GetName());
				}
			}
		}

		return Names;
	}

	TArray<FString> GetICVFXCameraNames(const UDisplayClusterBlueprint* Blueprint)
	{
		TArray<FString> Names;
		if (Blueprint && Blueprint->SimpleConstructionScript)
		{
			for (const USCS_Node* SCSNode : Blueprint->SimpleConstructionScript->GetAllNodes())
			{
				if (SCSNode && Cast<UDisplayClusterICVFXCameraComponent>(SCSNode->ComponentTemplate))
				{
					Names.Add(SCSNode->GetVariableName().ToString());
				}
			}
		}

		return Names;
	}

	UDisplayClusterICVFXCameraComponent* FindICVFXCameraTemplate(const UDisplayClusterBlueprint* Blueprint, const FString& CameraName)
	{
		if (!Blueprint || !Blueprint->SimpleConstructionScript || CameraName.IsEmpty())
		{
			return nullptr;
		}

		for (const USCS_Node* SCSNode : Blueprint->SimpleConstructionScript->GetAllNodes())
		{
			if (SCSNode && SCSNode->GetVariableName().ToString().Equals(CameraName, ESearchCase::IgnoreCase))
			{
				return Cast<UDisplayClusterICVFXCameraComponent>(SCSNode->ComponentTemplate);
			}
		}

		return nullptr;
	}

	bool GetOwnerInfo(const UObject* Owner, const TArray<FString>& ICVFXCameraNames, FMediaObjectOwnerInfo& OutOwnerInfo)
	{
		if (const UDisplayClusterICVFXCameraComponent* ICVFXCameraComponent = Cast<UDisplayClusterICVFXCameraComponent>(Owner))
		{
			return Private::GetCameraOwnerInfo(*ICVFXCameraComponent, ICVFXCameraNames, OutOwnerInfo);
		}
		else if (const UDisplayClusterConfigurationViewport* ViewportCfg = Cast<UDisplayClusterConfigurationViewport>(Owner))
		{
			return Private::GetViewportOwnerInfo(*ViewportCfg, OutOwnerInfo);
		}
		else if (const UDisplayClusterConfigurationClusterNode* NodeCfg = Cast<UDisplayClusterConfigurationClusterNode>(Owner))
		{
			return Private::GetNodeOwnerInfo(*NodeCfg, OutOwnerInfo);
		}

		return false;
	}

	bool InitializeMediaObject(UObject* MediaObject, const FMediaObjectOwnerInfo& OwnerInfo, const FIntPoint* Tile, IDisplayClusterModularFeatureMediaInitializer* Initializer)
	{
		if (!MediaObject)
		{
			return false;
		}

		if (!Initializer)
		{
			Initializer = FindMediaInitializer(MediaObject);
			if (!Initializer)
			{
				return false;
			}
		}

		if (Tile)
		{
			Initializer->InitializeMediaObjectForTile(MediaObject, OwnerInfo, *Tile);
		}
		else
		{
			Initializer->InitializeMediaObjectForFullFrame(MediaObject, OwnerInfo);
		}

		return true;
	}

	int32 InitializeMediaObjects(UDisplayClusterBlueprint* Blueprint, const UObject* OnlyOwner, bool bTilesOnly)
	{
		if (!Blueprint || !IsMediaAutoInitializationEnabled())
		{
			return 0;
		}

		const TArray<FString> CameraNames = GetICVFXCameraNames(Blueprint);
		int32 NumInitialized = 0;

		Private::ForEachMediaObject(*Blueprint, OnlyOwner, bTilesOnly, [&CameraNames, &NumInitialized](UObject* Owner, UObject* MediaObject, const FIntPoint* Tile)
			{
				IDisplayClusterModularFeatureMediaInitializer* Initializer = FindMediaInitializer(MediaObject);
				FMediaObjectOwnerInfo OwnerInfo;
				if (Initializer && GetOwnerInfo(Owner, CameraNames, OwnerInfo))
				{
					MediaObject->Modify();
					if (InitializeMediaObject(MediaObject, OwnerInfo, Tile, Initializer))
					{
						++NumInitialized;
					}
				}
			});

		if (!bTilesOnly)
		{
			NumInitialized += Private::InitializeBloomMapMedia(*Blueprint, OnlyOwner, CameraNames);
		}

		return NumInitialized;
	}

	FTileSenders MakeDefaultTileSenders(const UDisplayClusterConfigurationData& ConfigData, const FIntPoint& Layout, const TArray<FString>& Senders, EDistribution Distribution, bool bAssignEveryTile)
	{
		FTileSenders TileSenders;

		// Max amount of senders according to layout (e.g. would be 6 nodes for 3x2 layout)
		const int32 TilesAmount = Layout.X * Layout.Y;
		if (TilesAmount <= 0)
		{
			return TileSenders;
		}

		// Maps senders to tiles row by row: sender N gets tile N
		auto AssignTiles = [&TileSenders, &Layout, TilesAmount, bAssignEveryTile](const TArray<FString>& SenderNodes)
			{
				if (SenderNodes.IsEmpty())
				{
					return;
				}

				const int32 AssignmentsAmount = bAssignEveryTile ? TilesAmount : FMath::Min(TilesAmount, SenderNodes.Num());
				for (int32 AssignedAmount = 0; AssignedAmount < AssignmentsAmount; ++AssignedAmount)
				{
					const FIntPoint Tile{ AssignedAmount % Layout.X, AssignedAmount / Layout.X };
					TileSenders.FindOrAdd(Tile).Add(SenderNodes[AssignedAmount % SenderNodes.Num()]);
				}
			};

		if (Distribution == EDistribution::Multicast)
		{
			// Multicast implies every tile is produced once by a dedicated node then propagated
			// to all the receivers. We don't care about host-node mapping in this case.
			AssignTiles(Senders);
		}
		else
		{
			// With LocalMulticast, we basically have per-host tile propagation. So every host
			// that has at least one tile receiver, must also have the senders that produce
			// full set of tiles.
			TMap<FString, FString> NodeToHost;
			TMap<FString, TSet<FString>> HostToNodes;
			Private::GetHostMaps(ConfigData, NodeToHost, HostToNodes);

			// Pre-build senders per-host mapping
			TMultiMap<FString, FString> HostToSendersMap;
			for (const FString& NodeId : Senders)
			{
				if (const FString* Host = NodeToHost.Find(NodeId))
				{
					HostToSendersMap.Add(*Host, NodeId);
				}
			}

			// Get list of hosts where we have at least one sender
			TSet<FString> SenderHosts;
			HostToSendersMap.GetKeys(SenderHosts);

			for (const FString& SenderHost : SenderHosts)
			{
				TArray<FString> SenderNodes;
				HostToSendersMap.MultiFind(SenderHost, SenderNodes);

				// Sort alphabetically. This may be handy if user has some naming convention which is kind of typical.
				SenderNodes.Sort();

				AssignTiles(SenderNodes);
			}
		}

		return TileSenders;
	}

	void BuildICVFXTileGroups(const UDisplayClusterConfigurationData& ConfigData, const FIntPoint& Layout, EDistribution Distribution,
		const TSet<FString>& Receivers, const FTileSenders& TileSenders, bool bWithInputs,
		TArray<FDisplayClusterConfigurationMediaTiledInputGroup>& OutInputGroups, TArray<FDisplayClusterConfigurationMediaTiledOutputGroup>& OutOutputGroups,
		TArray<FString>& OutErrors, TArray<FString>& OutWarnings)
	{
		// Currently, nDisplay doesn't allow any loopback-like setups. So it's not allowed the same node
		// to output a tile, and consume the same tile. This requires us to remove any input mapping
		// from the tiles that have already output assigned on the same node. To simplify final configuration,
		// we have a separate input group for each node. Each group has the full set of tiles that
		// follow the limitations mentioned above.

		const TSet<FString> NoSenders;
		auto GetTileSenders = [&TileSenders, &NoSenders](const FIntPoint& Tile) -> const TSet<FString>&
			{
				const TSet<FString>* Senders = TileSenders.Find(Tile);
				return Senders ? *Senders : NoSenders;
			};

		// Adds a group for the receiver, with every tile it doesn't send
		auto AddInputGroup = [&OutInputGroups, &Layout, &GetTileSenders](const FString& ReceiverId)
			{
				FDisplayClusterConfigurationMediaTiledInputGroup& NewInputGroup = OutInputGroups.AddDefaulted_GetRef();

				// One receiver per group
				NewInputGroup.ClusterNodes.ItemNames.Add(ReceiverId);

				for (int32 TileX = 0; TileX < Layout.X; ++TileX)
				{
					for (int32 TileY = 0; TileY < Layout.Y; ++TileY)
					{
						const FIntPoint Tile{ TileX, TileY };

						// Don't allow 'loopback'
						if (!GetTileSenders(Tile).Contains(ReceiverId))
						{
							FDisplayClusterConfigurationMediaUniformTileInput& NewTile = NewInputGroup.Tiles.AddDefaulted_GetRef();
							NewTile.Position = Tile;
						}
					}
				}
			};

		const int32 TilesAmount = Layout.X * Layout.Y;

		if (Distribution == EDistribution::Multicast)
		{
			// In multicast, the data is propagated in OneSender-to-MultipleReceivers way. Each tile
			// is produced by a dedicated sender and propagated to all the receivers, so we have a
			// dedicated output group for every tile/sender.

			//
			// INPUT setup
			//

			OutInputGroups.Reset(bWithInputs ? Receivers.Num() : 0);
			if (bWithInputs)
			{
				if (Receivers.IsEmpty())
				{
					OutErrors.Add(TEXT("No receivers found"));
				}

				// For each receiver, create a separate input group
				for (const FString& ReceiverId : Receivers)
				{
					AddInputGroup(ReceiverId);
				}
			}

			//
			// OUTPUT setup
			//

			// First, remove any existing output mapping
			OutOutputGroups.Reset(TilesAmount);

			// For each tile, we create an output group with a corresponding sender node
			for (int32 TileX = 0; TileX < Layout.X; ++TileX)
			{
				for (int32 TileY = 0; TileY < Layout.Y; ++TileY)
				{
					// Create new output group
					FDisplayClusterConfigurationMediaTiledOutputGroup& NewOutputGroup = OutOutputGroups.AddDefaulted_GetRef();

					// Add cluster nodes bound to this tile
					const FIntPoint Tile{ TileX, TileY };
					const TSet<FString>& SendersOfThisTile = GetTileSenders(Tile);
					const int32 SenderNodesAmount = SendersOfThisTile.Num();

					if (SenderNodesAmount >= 1)
					{
						const FString& SenderNodeId = *SendersOfThisTile.CreateConstIterator();
						NewOutputGroup.ClusterNodes.ItemNames.Add(SenderNodeId);

						// Normally we should have a single sender
						if (SenderNodesAmount > 1)
						{
							OutWarnings.Add(FString::Printf(TEXT("Too many (%d) senders found for tile '%dx%d'. A single one is set up: %s"),
								SenderNodesAmount, TileX, TileY, *SenderNodeId));
						}
					}
					else
					{
						OutErrors.Add(FString::Printf(TEXT("No senders found for tile '%dx%d'"), TileX, TileY));
					}

					// Create new tile in this group
					FDisplayClusterConfigurationMediaUniformTileOutput& NewTileInGroup = NewOutputGroup.Tiles.AddDefaulted_GetRef();
					NewTileInGroup.Position = Tile;
				}
			}

			return;
		}

		// Local multicast implies every host produces and consumes its own set of tiles: separate output
		// groups per tile for every host, and a separate input group for every receiver on that host.

		TMap<FString, FString> NodeToHostMap;
		TMap<FString, TSet<FString>> HostToNodesMap;
		Private::GetHostMaps(ConfigData, NodeToHostMap, HostToNodesMap);

		// All receivers involved
		const TSet<FString> NoReceivers;
		const TSet<FString>& AllReceivers = bWithInputs ? Receivers : NoReceivers;

		// All senders involved
		TSet<FString> AllSenders;
		for (const TPair<FIntPoint, TSet<FString>>& TileData : TileSenders)
		{
			AllSenders.Append(TileData.Value);
		}

		// All nodes (senders and receivers) being used in tiled media
		TSet<FString> HostsWithMedia;
		{
			const TSet<FString> AllNodes = AllSenders.Union(AllReceivers);
			for (const FString& NodeId : AllNodes)
			{
				if (const FString* Host = NodeToHostMap.Find(NodeId))
				{
					HostsWithMedia.Add(*Host);
				}
			}
		}

		// Reset any existing data
		OutInputGroups.Reset(AllReceivers.Num());
		OutOutputGroups.Reset(HostsWithMedia.Num() * TilesAmount);

		// Now, we can generate per-receiver input groups and per-tile output groups for every host.
		for (const FString& Host : HostsWithMedia)
		{
			const TSet<FString>& NodesOnThisHost = HostToNodesMap.FindChecked(Host);

			//
			// INPUT setup
			//

			if (bWithInputs)
			{
				// Find all receivers on this particular host
				const TSet<FString> ReceiversOnThisHost = NodesOnThisHost.Intersect(AllReceivers);

				// We expect at least one to be set
				if (ReceiversOnThisHost.IsEmpty())
				{
					OutErrors.Add(FString::Printf(TEXT("No receivers found on host '%s'"), *Host));
				}

				// For each receiver on this host, add a new input group
				for (const FString& ReceiverId : ReceiversOnThisHost)
				{
					AddInputGroup(ReceiverId);
				}
			}

			//
			// OUTPUT setup
			//

			// For each tile, we create an output group with all the nodes bound to this tile
			for (int32 TileX = 0; TileX < Layout.X; ++TileX)
			{
				for (int32 TileY = 0; TileY < Layout.Y; ++TileY)
				{
					const FIntPoint Tile{ TileX, TileY };

					// Create new output group
					FDisplayClusterConfigurationMediaTiledOutputGroup& NewOutputGroup = OutOutputGroups.AddDefaulted_GetRef();

					// Get all senders of this tile on this particualar host
					const TSet<FString>& AllSendersMappedToThisTile = GetTileSenders(Tile);
					const TSet<FString>  AllSendersOnThisHost = AllSenders.Intersect(NodesOnThisHost);
					const TSet<FString>  SendersOfThisTile = AllSendersOnThisHost.Intersect(AllSendersMappedToThisTile);

					// Find a sender for this tile
					const int32 AmountOfSendersAssignedForThisTile = SendersOfThisTile.Num();
					if (AmountOfSendersAssignedForThisTile >= 1)
					{
						const FString& SenderNodeId = *SendersOfThisTile.CreateConstIterator();
						NewOutputGroup.ClusterNodes.ItemNames.Add(SenderNodeId);

						// Normally we should have a single sender
						if (AmountOfSendersAssignedForThisTile > 1)
						{
							OutWarnings.Add(FString::Printf(TEXT("Too many (%d) senders found for tile '%dx%d' on host '%s'"),
								AmountOfSendersAssignedForThisTile, TileX, TileY, *Host));
						}
					}
					else
					{
						OutErrors.Add(FString::Printf(TEXT("No senders found for tile '%dx%d' on host '%s'"),
							TileX, TileY, *Host));
					}

					// Create new tile in this group
					FDisplayClusterConfigurationMediaUniformTileOutput& NewTileInGroup = NewOutputGroup.Tiles.AddDefaulted_GetRef();
					NewTileInGroup.Position = Tile;
				}
			}
		}
	}

	void CreateTileMediaObjects(UObject* Owner, UClass* InputClass, UClass* OutputClass,
		TArray<FDisplayClusterConfigurationMediaTiledInputGroup>& InOutInputGroups, TArray<FDisplayClusterConfigurationMediaTiledOutputGroup>& InOutOutputGroups)
	{
		if (!Owner)
		{
			return;
		}

		// Object flags for new media source/output objects
		const EObjectFlags MediaObjectFlags = Private::GetMediaObjectFlags(Owner);

		if (InputClass)
		{
			for (FDisplayClusterConfigurationMediaTiledInputGroup& Group : InOutInputGroups)
			{
				for (FDisplayClusterConfigurationMediaUniformTileInput& Tile : Group.Tiles)
				{
					Tile.MediaSource = NewObject<UMediaSource>(Owner, InputClass, NAME_None, MediaObjectFlags);
				}
			}
		}

		if (OutputClass)
		{
			for (FDisplayClusterConfigurationMediaTiledOutputGroup& Group : InOutOutputGroups)
			{
				for (FDisplayClusterConfigurationMediaUniformTileOutput& Tile : Group.Tiles)
				{
					Tile.MediaOutput = NewObject<UMediaOutput>(Owner, OutputClass, NAME_None, MediaObjectFlags);
				}
			}
		}
	}

	bool PlanTileLayout(UDisplayClusterBlueprint* Blueprint, const FDisplayClusterMediaTileSetup& Setup, FTileLayoutPlan& OutPlan, FString& OutError)
	{
		OutPlan = FTileLayoutPlan();

		if (!Blueprint)
		{
			OutError = TEXT("Blueprint is null");
			return false;
		}

		UDisplayClusterConfigurationData* ConfigData = Blueprint->GetOrLoadConfig();
		if (!ConfigData || !ConfigData->Cluster)
		{
			OutError = FString::Printf(TEXT("%s has no cluster configuration"), *Blueprint->GetName());
			return false;
		}

		const UDisplayClusterConfigurationCluster& Cluster = *ConfigData->Cluster;
		const bool bIsBackbuffer = Setup.Target == EDisplayClusterMediaTileTarget::NodeBackbuffer;

		// Target
		if (bIsBackbuffer)
		{
			OutPlan.Node = Cluster.Nodes.FindRef(Setup.TargetName);
			OutPlan.Owner = OutPlan.Node;
			if (!OutPlan.Node)
			{
				OutError = FString::Printf(TEXT("'%s' is not a cluster node of %s"), *Setup.TargetName, *Blueprint->GetName());
				return false;
			}
		}
		else
		{
			OutPlan.Camera = FindICVFXCameraTemplate(Blueprint, Setup.TargetName);
			OutPlan.Owner = OutPlan.Camera;
			if (!OutPlan.Camera)
			{
				OutError = FString::Printf(TEXT("'%s' is not an ICVFX camera component of %s"), *Setup.TargetName, *Blueprint->GetName());
				return false;
			}
		}

		// Layout
		const FIntPoint MaxLayout = UE::nDisplay::Configuration::Media::GetMaxTileLayout();
		if (!UE::nDisplay::Configuration::Media::IsValidLayout(Setup.Layout, MaxLayout))
		{
			OutError = FString::Printf(TEXT("Layout %dx%d is invalid: X and Y must each be 1-%d/1-%d, and 1x1 is not allowed (use full-frame media)"),
				Setup.Layout.X, Setup.Layout.Y, MaxLayout.X, MaxLayout.Y);
			return false;
		}

		OutPlan.Layout = Setup.Layout;

		// Nodes
		TArray<FString> Senders;
		TArray<FString> ReceivingNodeIds;
		if (!Private::ValidateNodeIds(Cluster, Setup.SendingNodeIds, TEXT("SendingNodeIds"), Senders, OutError)
			|| !Private::ValidateNodeIds(Cluster, Setup.ReceivingNodeIds, TEXT("ReceivingNodeIds"), ReceivingNodeIds, OutError))
		{
			return false;
		}

		// Classes
		OutPlan.OutputClass = Setup.OutputClass.Get();
		OutPlan.InputClass = Setup.InputClass.Get();
		if (!Private::ValidateMediaClass(OutPlan.OutputClass, UMediaOutput::StaticClass(), false, TEXT("OutputClass"), OutError)
			|| !Private::ValidateMediaClass(OutPlan.InputClass, UMediaSource::StaticClass(), true, TEXT("InputClass"), OutError))
		{
			return false;
		}

		if (bIsBackbuffer)
		{
			if (OutPlan.InputClass)
			{
				OutError = TEXT("InputClass must be null for a NodeBackbuffer target: a node backbuffer has no media input");
				return false;
			}

			if (!ReceivingNodeIds.IsEmpty())
			{
				OutError = TEXT("ReceivingNodeIds must be empty for a NodeBackbuffer target: a node backbuffer has no media input");
				return false;
			}

			for (const FString& NodeId : Senders)
			{
				if (!NodeId.Equals(Setup.TargetName, ESearchCase::IgnoreCase))
				{
					OutError = FString::Printf(TEXT("SendingNodeIds contains '%s', but a node backbuffer's tiles are sent by the node itself ('%s')"), *NodeId, *Setup.TargetName);
					return false;
				}
			}

			return true;
		}

		// ICVFX: senders, receivers and distribution
		if (Senders.IsEmpty())
		{
			OutError = TEXT("SendingNodeIds is empty: an ICVFX camera's tiles need at least one sending node");
			return false;
		}

		EDistribution Distribution = EDistribution::Multicast;
		switch (Setup.Distribution)
		{
		case EDisplayClusterMediaTileDistribution::Multicast:
			Distribution = EDistribution::Multicast;
			break;

		case EDisplayClusterMediaTileDistribution::LocalMulticast:
			Distribution = EDistribution::LocalMulticast;
			break;

		default:
		{
			// Initializers report propagation types for a source/output pair only
			if (!OutPlan.InputClass)
			{
				OutError = TEXT("Distribution Auto needs an InputClass to ask the media initializer; without media input, set Distribution to Multicast or LocalMulticast");
				return false;
			}

			const UObject* const SourceObject = OutPlan.InputClass ? OutPlan.InputClass->GetDefaultObject() : nullptr;
			const UObject* const OutputObject = OutPlan.OutputClass->GetDefaultObject();

			EMediaStreamPropagationType PropagationTypes = EMediaStreamPropagationType::None;
			if (GetMediaPropagationTypes(SourceObject, OutputObject, PropagationTypes) && EnumHasAnyFlags(PropagationTypes, EMediaStreamPropagationType::Multicast))
			{
				Distribution = EDistribution::Multicast;
			}
			else if (EnumHasAnyFlags(PropagationTypes, EMediaStreamPropagationType::LocalMulticast))
			{
				Distribution = EDistribution::LocalMulticast;
			}
			else
			{
				OutError = FString::Printf(TEXT("No registered media initializer supports tiled %s/%s media; set Distribution to Multicast or LocalMulticast"),
					*GetNameSafe(OutPlan.InputClass), *OutPlan.OutputClass->GetName());
				return false;
			}
			break;
		}
		}

		TSet<FString> Receivers;
		if (Setup.ReceivingNodeIds.IsEmpty())
		{
			for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodeIt : Cluster.Nodes)
			{
				if (NodeIt.Value)
				{
					Receivers.Add(NodeIt.Key);
				}
			}
		}
		else
		{
			Receivers.Append(ReceivingNodeIds);
		}

		const FTileSenders TileSenders = MakeDefaultTileSenders(*ConfigData, OutPlan.Layout, Senders, Distribution, true);

		TArray<FString> Errors;
		TArray<FString> Warnings;
		BuildICVFXTileGroups(*ConfigData, OutPlan.Layout, Distribution, Receivers, TileSenders, OutPlan.InputClass != nullptr,
			OutPlan.InputGroups, OutPlan.OutputGroups, Errors, Warnings);

		if (!Errors.IsEmpty())
		{
			OutError = FString::Printf(TEXT("The tiles can't be laid out with these nodes: %s"), *FString::Join(Errors, TEXT("; ")));
			return false;
		}

		// A receiver that sends every tile receives nothing; an empty group would only fail validation
		OutPlan.InputGroups.RemoveAll([](const FDisplayClusterConfigurationMediaTiledInputGroup& Group)
			{
				return Group.Tiles.IsEmpty();
			});

		return true;
	}

	void ApplyTileLayout(FTileLayoutPlan& Plan)
	{
		if (Plan.Node)
		{
			FDisplayClusterConfigurationMediaNodeBackbuffer& Media = Plan.Node->MediaSettings;
			Media.bEnable = true;
			Media.TiledSplitLayout = Plan.Layout;
			Media.TiledMediaOutputs.Reset(Plan.Layout.X * Plan.Layout.Y);

			const EObjectFlags MediaObjectFlags = Private::GetMediaObjectFlags(Plan.Node);
			for (int32 TileX = 0; TileX < Plan.Layout.X; ++TileX)
			{
				for (int32 TileY = 0; TileY < Plan.Layout.Y; ++TileY)
				{
					FDisplayClusterConfigurationMediaUniformTileOutput& NewTile = Media.TiledMediaOutputs.AddDefaulted_GetRef();
					NewTile.Position = FIntPoint(TileX, TileY);
					NewTile.MediaOutput = NewObject<UMediaOutput>(Plan.Node, Plan.OutputClass, NAME_None, MediaObjectFlags);
				}
			}
		}
		else if (Plan.Camera)
		{
			FDisplayClusterConfigurationMediaICVFX& Media = Plan.Camera->CameraSettings.RenderSettings.Media;
			Media.bEnable = true;
			Media.SplitType = EDisplayClusterConfigurationMediaSplitType::UniformTiles;
			Media.TiledSplitLayout = Plan.Layout;
			Media.TiledMediaInputGroups = MoveTemp(Plan.InputGroups);
			Media.TiledMediaOutputGroups = MoveTemp(Plan.OutputGroups);

			CreateTileMediaObjects(Plan.Camera, Plan.InputClass, Plan.OutputClass, Media.TiledMediaInputGroups, Media.TiledMediaOutputGroups);
		}
	}
}
