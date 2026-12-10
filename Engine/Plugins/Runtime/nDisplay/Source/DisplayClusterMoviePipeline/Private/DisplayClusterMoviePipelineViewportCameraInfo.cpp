// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterMoviePipelineViewportCameraInfo.h"

#include "DisplayClusterConfigurationTypes.h"
#include "Render/Viewport/IDisplayClusterViewport.h"
#include "Tokens/DisplayClusterMoviePipelineTokenRegistry.h"

#include "HAL/IConsoleManager.h"

static int32 GDisplayClusterMoviePipelineShortICVFXNames = 1;
static FAutoConsoleVariableRef CVarDisplayClusterMoviePipelineShortICVFXNames(
	TEXT("nDisplay.MoviePipeline.ShortICVFXNames"),
	GDisplayClusterMoviePipelineShortICVFXNames,
	TEXT("...\n"),
	ECVF_Default
);

namespace UE::DisplayClusterMoviePipeline
{
/**
* Collects info about every cluster node in the configuration data, keyed by cluster node ID.
* @param InCfgData  Configuration data that owns the cluster.
*/
static TMap<FString, TSharedRef<const FClusterNodeInfo>> GetClusterNodes(const UDisplayClusterConfigurationData& InCfgData)
{
	TMap<FString, TSharedRef<const FClusterNodeInfo>> OutClusterNodes;

	const UDisplayClusterConfigurationCluster* Cluster = InCfgData.Cluster;
	if (!Cluster)
	{
		return OutClusterNodes;
	}

	OutClusterNodes.Reserve(Cluster->Nodes.Num());

	for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodeIt : Cluster->Nodes)
	{
		// A node key can outlive its object; there is nothing to describe for a missing node.
		if (!NodeIt.Value)
		{
			continue;
		}

		OutClusterNodes.Add(NodeIt.Key, MakeShared<FClusterNodeInfo>(NodeIt.Key, *NodeIt.Value));
	}

	return OutClusterNodes;
}

//////////////////////////////////////////////////////////////////////////
// FClusterNodeInfo

FClusterNodeInfo::FClusterNodeInfo(
	const FString& InClusterNodeId,
	const UDisplayClusterConfigurationClusterNode& InClusterNodeCfg)
	: Id(InClusterNodeId)
	, Host(InClusterNodeCfg.Host)
	, WindowRect(InClusterNodeCfg.WindowRect.ToRect())
{ }

FClusterInfo::FClusterInfo(const UDisplayClusterConfigurationData& InCfgData)
	// Read the CVars once, so the names stay the same for the whole render.
	: bShortICVFXNames(GDisplayClusterMoviePipelineShortICVFXNames != 0)
	, ClusterNodes(GetClusterNodes(InCfgData))
{ }

/** Register DC Viewport in this structure; collect statistics and topology data. */
void FClusterInfo::RegisterViewport(const IDisplayClusterViewport& InViewport)
{
	// Count total num of viewport in cluster.
	NumClusterViewports++;

	// Collect stat from all viewports of all nodes
	const EDisplayClusterViewportFlags ViewportFlags = InViewport.GetViewportFlags();
	if (EnumHasAllFlags(ViewportFlags,
		EDisplayClusterViewportFlags::ICVFX_LightCard | EDisplayClusterViewportFlags::ICVFX_Modifier_RenderUnderInnerFrustum))
	{
		bHasLightCardUnder = true;
	}
	else if (EnumHasAllFlags(ViewportFlags,
		EDisplayClusterViewportFlags::ICVFX_LightCard | EDisplayClusterViewportFlags::ICVFX_Modifier_RenderOverInnerFrustum))
	{
		bHasLightCardOver = true;
	}
	else if (EnumHasAllFlags(ViewportFlags,
		EDisplayClusterViewportFlags::ICVFX_UVLightCard | EDisplayClusterViewportFlags::ICVFX_Modifier_RenderUnderInnerFrustum))
	{
		bHasUVLightCardUnder = true;
	}
	else if (EnumHasAllFlags(ViewportFlags,
		EDisplayClusterViewportFlags::ICVFX_UVLightCard | EDisplayClusterViewportFlags::ICVFX_Modifier_RenderOverInnerFrustum))
	{
		bHasUVLightCardOver = true;
	}
}

FString FClusterInfo::GetChromakeyCardFilenameSuffix() const
{
	return TEXT("ChromakeyCard");
}

FString FClusterInfo::GetLightCardFilenameSuffix(const bool bOverInnerFrustum) const
{
	// True if light cards are rendered in both layers, under and over the inner frustum.
	const bool bHasBothLightCardLayers = bHasLightCardUnder && bHasLightCardOver;
	if(!bHasBothLightCardLayers && bShortICVFXNames)
	{
		// entire cluster has only one layer of Light Card - use shorter name.
		return TEXT("LightCard");
	}

	// return full ICVFX name
	return bOverInnerFrustum ? TEXT("LightCardOver") : TEXT("LightCardUnder");
}

FString FClusterInfo::GetUVLightCardFilenameSuffix(const bool bOverInnerFrustum) const
{
	// True if UV light cards are rendered in both layers, under and over the inner frustum.
	const bool bHasBothUVLightCardLayers = bHasUVLightCardUnder && bHasUVLightCardOver;
	if(!bHasBothUVLightCardLayers && bShortICVFXNames)
	{
		// entire cluster has only one layer of UV Light Card - use shorter name.
		return TEXT("UVLightCard");
	}

	// return full ICVFX name
	return bOverInnerFrustum ? TEXT("UVLightCardOver") : TEXT("UVLightCardUnder");
}

bool FClusterInfo::IsNodeTokenEnabled() const
{
	return GetClusterTopology() == EClusterTopology::PerNode;
}

EClusterTopology FClusterInfo::GetClusterTopology() const
{
	// By default always include node as a part of topology
	return EClusterTopology::PerNode;
}

//////////////////////////////////////////////////////////////////////////
// FViewportCameraInfo

FViewportCameraInfo::FViewportCameraInfo(
	const TSharedRef<const FRenderSettings>& InRenderSettings,
	const TSharedRef<const FClusterInfo>& InClusterInfo,
	const TSharedRef<IDisplayClusterViewport,
	ESPMode::ThreadSafe>& InViewport,
	const int32 InContextNum)
	: ClusterInfo(InClusterInfo)
	, ClusterNodeInfo(InClusterInfo->GetClusterNodeInfo(InViewport->GetClusterNodeId()))
	, RenderSettings(InRenderSettings)
	, ViewportId(InViewport->GetId())
	, ViewportBaseId(InViewport->GetBaseId())
	, ViewportFlags(InViewport->GetViewportFlags())
	, ContextNum(InContextNum)
	, bStereoRendering(InViewport->GetContexts().Num() > 1)
	, bVisibleInFinalOutput(InViewport->GetRenderSettings().bVisible)
{
	// Make unique camera name from filename tokens; the {camera_name} token values joined with '_'.
	for (const TSharedRef<const IToken>& CameraNameToken : FTokenRegistry::Get().GetCameraNameTokens())
	{
		if (!CameraNameToken->IsFilenameToken() || !CameraNameToken->IsTokenEnabled(*this))
		{
			continue;
		}

		const FString TokenValue = CameraNameToken->GetTokenValue(*this);
		if (TokenValue.IsEmpty())
		{
			continue;
		}

		if (!UniqueCameraName.IsEmpty())
		{
			UniqueCameraName += TEXT("_");
		}

		UniqueCameraName += TokenValue;
	}

	// Defensive: the viewport ID is unique across the cluster.
	if (UniqueCameraName.IsEmpty())
	{
		UniqueCameraName = ViewportId;
	}
}

} // namespace UE::DisplayClusterMoviePipeline
