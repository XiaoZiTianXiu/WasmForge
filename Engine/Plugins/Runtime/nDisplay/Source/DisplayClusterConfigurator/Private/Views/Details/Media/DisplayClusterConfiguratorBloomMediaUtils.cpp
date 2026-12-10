// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Views/Details/Media/DisplayClusterConfiguratorBloomMediaUtils.h"

#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfigurationTypes_Bloom.h"
#include "IDisplayClusterModularFeatureMediaInitializer.h"
#include "Views/Details/Media/DisplayClusterConfiguratorMediaTileUtils.h"
#include "Views/Details/Media/DisplayClusterConfiguratorMediaUtils.h"

#include "Containers/Map.h"
#include "MediaOutput.h"
#include "MediaSource.h"
#include "UObject/Package.h"

// The dialog's namespace, so the moved messages keep their localization keys
#define LOCTEXT_NAMESPACE "SMediaBloomConfigurationDialog"

namespace UE::DisplayClusterConfigurator::BloomMedia
{
	namespace Private
	{
		/** Joins node or host names for a message. */
		FText JoinNames(TArray<FString> Names)
		{
			Names.Sort();
			return FText::FromString(FString::Join(Names, TEXT(", ")));
		}
	}

	void GetDefaultNodes(const UDisplayClusterConfigurationData& ConfigData, TSet<FString>& OutMapNodes, TSet<FString>& OutRenderNodes)
	{
		OutMapNodes.Reset();
		OutRenderNodes.Reset();
		if (!ConfigData.Cluster)
		{
			return;
		}

		TSet<FString> ClusterNodeIds;
		for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodeIt : ConfigData.Cluster->Nodes)
		{
			if (NodeIt.Value)
			{
				ClusterNodeIds.Add(NodeIt.Key);
			}
		}

		const FDisplayClusterConfiguration_BloomSettings& BloomSettings = ConfigData.StageSettings.BloomSettings;
		for (const FDisplayClusterConfigurationMediaOutputGroup& Group : BloomSettings.MediaOutputGroups)
		{
			OutMapNodes.Append(Group.ClusterNodes.ItemNames);
		}
		for (const FDisplayClusterConfigurationMediaInputGroup& Group : BloomSettings.MediaInputGroups)
		{
			OutRenderNodes.Append(Group.ClusterNodes.ItemNames);
		}
		OutMapNodes = OutMapNodes.Intersect(ClusterNodeIds);
		OutRenderNodes = OutRenderNodes.Intersect(ClusterNodeIds);

		if (!OutMapNodes.IsEmpty() || !OutRenderNodes.IsEmpty())
		{
			return;
		}

		for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodeIt : ConfigData.Cluster->Nodes)
		{
			const UDisplayClusterConfigurationClusterNode* Node = NodeIt.Value;
			if (!Node)
			{
				continue;
			}

			if (Node->bRenderHeadless || Node->Viewports.IsEmpty())
			{
				OutMapNodes.Add(NodeIt.Key);
			}
			else
			{
				OutRenderNodes.Add(NodeIt.Key);
			}
		}
	}

	TArray<FText> Validate(const UDisplayClusterConfigurationData& ConfigData, const UObject* MediaSource, const UObject* MediaOutput,
		const TSet<FString>& MapNodes, const TSet<FString>& RenderNodes)
	{
		TArray<FText> Errors;

		EMediaStreamPropagationType PropagationTypes = EMediaStreamPropagationType::None;
		const bool bCompatible = MediaSource && MediaOutput && FDisplayClusterConfiguratorMediaUtils::Get().AreMediaObjectsCompatible(MediaSource, MediaOutput)
			&& MediaTiles::GetMediaPropagationTypes(MediaSource, MediaOutput, PropagationTypes);
		const bool bMulticast = bCompatible && EnumHasAnyFlags(PropagationTypes, EMediaStreamPropagationType::Multicast);
		const bool bLocalMulticast = bCompatible && EnumHasAnyFlags(PropagationTypes, EMediaStreamPropagationType::LocalMulticast);
		if (!bMulticast && !bLocalMulticast)
		{
			Errors.Add(LOCTEXT("ErrorMedia", "Pick a media output and source that work together and can reach several render nodes."));
		}

		if (MapNodes.IsEmpty())
		{
			Errors.Add(LOCTEXT("ErrorNoMapNode", "Pick at least one map node."));
		}

		if (RenderNodes.IsEmpty())
		{
			Errors.Add(LOCTEXT("ErrorNoRenderNode", "Pick at least one render node."));
		}

		const TArray<FString> BothLists = MapNodes.Intersect(RenderNodes).Array();
		if (!BothLists.IsEmpty())
		{
			Errors.Add(FText::Format(LOCTEXT("ErrorBothLists", "A node is either a map node or a render node: {0}."), Private::JoinNames(BothLists)));
		}

		if (bMulticast && MapNodes.Num() > 1)
		{
			Errors.Add(LOCTEXT("ErrorMulticastMapNodes", "Network media needs one map node, which sends the map to every render node."));
		}
		else if (!bMulticast && bLocalMulticast)
		{
			TMap<FString, FString> NodeToHost;
			if (ConfigData.Cluster)
			{
				for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodeIt : ConfigData.Cluster->Nodes)
				{
					if (NodeIt.Value)
					{
						NodeToHost.Add(NodeIt.Key, NodeIt.Value->Host);
					}
				}
			}

			TMap<FString, int32> MapNodesPerHost;
			for (const FString& NodeId : MapNodes)
			{
				++MapNodesPerHost.FindOrAdd(NodeToHost.FindRef(NodeId));
			}

			TSet<FString> RenderHosts;
			for (const FString& NodeId : RenderNodes)
			{
				RenderHosts.Add(NodeToHost.FindRef(NodeId));
			}

			TArray<FString> HostsWithoutMapNode;
			TArray<FString> HostsWithSeveralMapNodes;
			for (const FString& Host : RenderHosts)
			{
				const int32 NumMapNodes = MapNodesPerHost.FindRef(Host);
				if (NumMapNodes == 0)
				{
					HostsWithoutMapNode.Add(Host);
				}
				else if (NumMapNodes > 1)
				{
					HostsWithSeveralMapNodes.Add(Host);
				}
			}

			if (!HostsWithoutMapNode.IsEmpty())
			{
				Errors.Add(FText::Format(LOCTEXT("ErrorHostWithoutMapNode", "These hosts have render nodes but no map node: {0}."), Private::JoinNames(HostsWithoutMapNode)));
			}
			if (!HostsWithSeveralMapNodes.IsEmpty())
			{
				Errors.Add(FText::Format(LOCTEXT("ErrorHostWithSeveralMapNodes", "These hosts have more than one map node, which would send under the same name: {0}."), Private::JoinNames(HostsWithSeveralMapNodes)));
			}
		}

		return Errors;
	}

	void Apply(UDisplayClusterConfigurationData& ConfigData, UClass* MediaSourceClass, UClass* MediaOutputClass,
		const TSet<FString>& MapNodes, const TSet<FString>& RenderNodes)
	{
		if (!MediaSourceClass || !MediaOutputClass)
		{
			return;
		}

		const EObjectFlags MediaObjectFlags = ConfigData.IsInBlueprint() ?
			RF_Public | RF_Transactional | RF_ArchetypeObject :
			RF_Public | RF_Transactional;

		const FMediaObjectOwnerInfo OwnerInfo = FDisplayClusterConfiguratorMediaUtils::GetBloomMapOwnerInfo();

		UMediaOutput* NewMediaOutput = NewObject<UMediaOutput>(&ConfigData, MediaOutputClass, NAME_None, MediaObjectFlags);
		FDisplayClusterConfiguratorMediaUtils::Get().InitializeMediaObjectForFullFrame(NewMediaOutput, OwnerInfo);

		UMediaSource* NewMediaSource = NewObject<UMediaSource>(&ConfigData, MediaSourceClass, NAME_None, MediaObjectFlags);
		FDisplayClusterConfiguratorMediaUtils::Get().InitializeMediaObjectForFullFrame(NewMediaSource, OwnerInfo);

		TArray<FString> SortedMapNodes = MapNodes.Array();
		SortedMapNodes.Sort();
		TArray<FString> SortedRenderNodes = RenderNodes.Array();
		SortedRenderNodes.Sort();

		// One group each: every map node sends the same output (on its own host for local media), and every render node
		// receives from the same source.
		FDisplayClusterConfiguration_BloomSettings& BloomSettings = ConfigData.StageSettings.BloomSettings;

		BloomSettings.MediaOutputGroups.Reset(1);
		FDisplayClusterConfigurationMediaOutputGroup& OutputGroup = BloomSettings.MediaOutputGroups.AddDefaulted_GetRef();
		OutputGroup.ClusterNodes.ItemNames = MoveTemp(SortedMapNodes);
		OutputGroup.MediaOutput = NewMediaOutput;

		BloomSettings.MediaInputGroups.Reset(1);
		FDisplayClusterConfigurationMediaInputGroup& InputGroup = BloomSettings.MediaInputGroups.AddDefaulted_GetRef();
		InputGroup.ClusterNodes.ItemNames = MoveTemp(SortedRenderNodes);
		InputGroup.MediaSource = NewMediaSource;
	}
}

#undef LOCTEXT_NAMESPACE
