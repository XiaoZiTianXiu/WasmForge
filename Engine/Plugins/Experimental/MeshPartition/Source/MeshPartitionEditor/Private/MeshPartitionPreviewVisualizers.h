// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ComponentVisualizer.h"

namespace UE::MeshPartition
{
	/**
	 * Visualizer intended to handle clicks on mega mesh preview components, to route the selection to
	 *  the corresponding base section.
	 */
	class FMeshPreviewVisualizer : public FComponentVisualizer
	{
	public:
		virtual bool VisProxyHandleClick(FEditorViewportClient* ViewportClient, HComponentVisProxy* VisProxy, const FViewportClick& Click);
		virtual bool ShouldAutoSelectElementOnHandleClick() const { return false; } // we handle selection in VisProxyHandleClick
	};

} // namespace UE::MeshPartition