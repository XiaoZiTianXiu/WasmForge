// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class UPCGComponent;
struct FPCGDeltaCollection;
struct FPCGDeltaViewportContext;
struct FPCGSourceDataContainer;

namespace PCG::DeltaViewportExtension::Helpers
{
	/** Returns the mutable delta collection for the context's active storage key, or nullptr if any step in the chain is invalid. */
	FPCGDeltaCollection* GetMutableCollection(const FPCGDeltaViewportContext& Context);

	/** Mark the PCG component and its source data container as dirty, then notify the graph editor. */
	void MarkComponentDirty(UPCGComponent* PCGComponent, FPCGSourceDataContainer* DataContainer);
}
