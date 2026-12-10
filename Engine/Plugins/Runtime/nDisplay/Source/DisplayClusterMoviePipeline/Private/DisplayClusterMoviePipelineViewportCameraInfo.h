// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "DisplayClusterMoviePipelineRenderSettings.h"
#include "Render/Viewport/Containers/DisplayClusterViewport_Enums.h"
#include "Tokens/IDisplayClusterMoviePipelineToken.h"

class IDisplayClusterViewport;
class UDisplayClusterConfigurationData;
class UDisplayClusterConfigurationClusterNode;

namespace UE::DisplayClusterMoviePipeline
{
	/**
	 * Classifies the nDisplay cluster topology by the arrangement of viewports across nodes.
	 */
	enum class EClusterTopology : uint8
	{
		// One node, one viewport.
		None = 0,

		// One node, multiple viewports.
		PerViewport,

		// Multiple nodes, multiple viewports.
		PerNode
	};

	/** Information about the cluster node that owns a viewport. Captured during Initialize(). */
	struct FClusterNodeInfo
	{
		/**
		 * Collects info about the given cluster node.
		 *
		 * @param InClusterNodeId   Cluster node ID; also the key of this node in FClusterInfo::ClusterNodes.
		 * @param InClusterNodeCfg  Configuration of that cluster node.
		 */
		FClusterNodeInfo(const FString& InClusterNodeId, const UDisplayClusterConfigurationClusterNode& InClusterNodeCfg);
		FClusterNodeInfo() = default;

		/** Cluster node ID. */
		FString Id;

		/** Cluster node host address. */
		FString Host;

		/**
		 * Application window rect of this node on its host desktop. Encloses all viewports on this node.
		 * Taken from UDisplayClusterConfigurationClusterNode::WindowRect, so it is host-local.
		 */
		FIntRect WindowRect;
	};

	/** General information about the nDisplay cluster. Captured during Initialize(). */
	struct FClusterInfo
	{
		/** Collects the cluster node info from the nDisplay configuration data. */
		FClusterInfo(const UDisplayClusterConfigurationData& InCfgData);
		FClusterInfo() = default;

		/**
		 * Info about the given cluster node.
		 * Returns an empty instance when that node is not defined in the configuration data.
		 */
		TSharedRef<const FClusterNodeInfo> GetClusterNodeInfo(const FString& InNodeId) const
		{
			if (const TSharedRef<const FClusterNodeInfo>* ClusterNodeInfo = ClusterNodes.Find(InNodeId))
			{
				return *ClusterNodeInfo;
			}

			return MakeShared<FClusterNodeInfo>();
		}

		/** Register DC Viewport in this structure; collect statistics and topology data. */
		void RegisterViewport(const IDisplayClusterViewport& InViewport);

	public:
		/** Root actor name. */
		FString RootActorName;

		/** Root actor class name. */
		FString RootActorClassName;

		/** Number of viewports on all cluster nodes, before the node and viewport selection of the render pass node. */
		int32 NumClusterViewports = 0;

		/** True if a light card layer is rendered under the inner frustum. */
		uint8 bHasLightCardUnder : 1 = 0;

		/** True if a light card layer is rendered over the inner frustum. */
		uint8 bHasLightCardOver : 1 = 0;

		/** True if a UV light card layer is rendered under the inner frustum. */
		uint8 bHasUVLightCardUnder : 1 = 0;

		/** True if a UV light card layer is rendered over the inner frustum. */
		uint8 bHasUVLightCardOver : 1 = 0;

		/**
		 * ICVFX role name of chromakey viewports: "ChromakeyCard".
		 * Value of {ndisplay_viewport_icvfx}, so it is also the "ndisplay/viewport/icvfx" metadata and a part of the camera name.
		 */
		FString GetChromakeyCardFilenameSuffix() const;

		/**
		 * ICVFX role name of light card viewports: "LightCardUnder" or "LightCardOver".
		 * Returns "LightCard" when "nDisplay.MoviePipeline.ShortICVFXNames" is enabled and the cluster renders light cards
		 * in one layer only. The layers are counted over the whole cluster, before the node and viewport selection of the
		 * render pass node, so the name does not depend on which viewports are rendered.
		 * Value of {ndisplay_viewport_icvfx}, so it is also the "ndisplay/viewport/icvfx" metadata and a part of the camera name.
		 *
		 * @param bOverInnerFrustum  True for the layer rendered over the inner frustum, false for the layer under it.
		 */
		FString GetLightCardFilenameSuffix(const bool bOverInnerFrustum) const;

		/**
		 * ICVFX role name of UV light card viewports: "UVLightCardUnder" or "UVLightCardOver".
		 * Returns "UVLightCard" when "nDisplay.MoviePipeline.ShortICVFXNames" is enabled and the cluster renders UV light cards
		 * in one layer only. The layers are counted over the whole cluster, before the node and viewport selection of the
		 * render pass node, so the name does not depend on which viewports are rendered.
		 * Value of {ndisplay_viewport_icvfx}, so it is also the "ndisplay/viewport/icvfx" metadata and a part of the camera name.
		 *
		 * @param bOverInnerFrustum  True for the layer rendered over the inner frustum, false for the layer under it.
		 */
		FString GetUVLightCardFilenameSuffix(const bool bOverInnerFrustum) const;

		/**
		 * Cluster topology used for camera names and {camera_name} tokens.
		 * Always PerNode, unless "nDisplay.MoviePipeline.ShortCameraNames" is enabled. Then it is classified from
		 * NumClusterViewports and NumClusterNodes: None for one viewport, PerViewport for one node, PerNode otherwise.
		 * The counts cover the whole cluster, before the node and viewport selection of the render pass node,
		 * so the camera names do not depend on which viewports are rendered.
		 */
		EClusterTopology GetClusterTopology() const;

		/**
		 * Returns true if the node tokens ({ndisplay_node}, {ndisplay_node_host}) can be used: the topology is PerNode.
		 * Checked by FNodeToken::IsTokenEnabled().
		 */
		bool IsNodeTokenEnabled() const;

	private:
		/** Value of "nDisplay.MoviePipeline.ShortICVFXNames", read once when constructed from the configuration data (render start). */
		uint8 bShortICVFXNames : 1 = 0;

		/**
		 * Info for each cluster node, keyed by cluster node ID. Holds an entry for every node in the
		 * configuration data, including nodes that this render session does not render.
		 *
		 * Entries are handed out to FViewportCameraInfo::ClusterNodeInfo, so the camera entries of
		 * the same node reference one instance instead of each copying the node data.
		 */
		const TMap<FString, TSharedRef<const FClusterNodeInfo>> ClusterNodes;
	};

	/**
	 * Maps a MRG camera index to a specific nDisplay viewport and stereo context.
	 * One entry is created per viewport context (mono = 1, stereo = 2 per viewport).
	 */
	struct FViewportCameraInfo
	{
		/** Explicit copy constructor required because all members are const. */
		FViewportCameraInfo(const FViewportCameraInfo& In)
			: ClusterInfo(In.ClusterInfo)
			, ClusterNodeInfo(In.ClusterNodeInfo)
			, RenderSettings(In.RenderSettings)
			, ViewportId(In.ViewportId)
			, ViewportBaseId(In.ViewportBaseId)
			, ViewportFlags(In.ViewportFlags)
			, ContextNum(In.ContextNum)
			, bStereoRendering(In.bStereoRendering)
			, bVisibleInFinalOutput(In.bVisibleInFinalOutput)
			, UniqueCameraName(In.UniqueCameraName) { }

		/**
		 * Constructs a camera entry from an nDisplay viewport.
		 *
		 * @param InRenderSettings  Render settings captured from the render pass node during Initialize().
		 * @param InClusterInfo     Cluster-level info, shared by every camera entry of the cluster.
		 * @param InViewport        nDisplay viewport to derive camera name, viewport ID, and cluster node from.
		 * @param InContextNum      Stereo context index (0 = mono/left eye, 1 = right eye).
		 */
		FViewportCameraInfo(
			const TSharedRef<const UE::DisplayClusterMoviePipeline::FRenderSettings>& InRenderSettings,
			const TSharedRef<const FClusterInfo>& InClusterInfo,
			const TSharedRef<IDisplayClusterViewport, ESPMode::ThreadSafe>& InViewport,
			const int32 InContextNum);

		/** Returns unique camera name used by MRG to identify this viewport. */
		inline const FString& GetUniqueCameraName() const
		{
			return UniqueCameraName;
		}

	public:
		/** Cluster info. */
		const TSharedRef<const FClusterInfo> ClusterInfo;

		/** Cluster node info. */
		const TSharedRef<const FClusterNodeInfo> ClusterNodeInfo;

		/** Render settings. */
		const TSharedRef<const UE::DisplayClusterMoviePipeline::FRenderSettings> RenderSettings;

	public:
		/** Unique runtime ID of the nDisplay viewport. */
		const FString ViewportId;

		/** Viewport base ID. */
		const FString ViewportBaseId;

		/** nDisplay role flags of the source viewport (ICVFX inner frustum, chromakey, light card, ...). */
		const EDisplayClusterViewportFlags ViewportFlags = EDisplayClusterViewportFlags::None;

		/** Stereo context index: 0 = mono or left eye, 1 = right eye. */
		const int32 ContextNum = 0;

		/** True if this viewport use stereo rendering. */
		const uint8 bStereoRendering : 1 = 0;

		/** Whether this viewport is visible in the final output frame (backbuffer). */
		const uint8 bVisibleInFinalOutput : 1 = 0;

	private:
		/** Unique camera name used by MRG to identify this viewport. */
		FString UniqueCameraName;
	};
} //~ namespace UE::DisplayClusterMoviePipeline

