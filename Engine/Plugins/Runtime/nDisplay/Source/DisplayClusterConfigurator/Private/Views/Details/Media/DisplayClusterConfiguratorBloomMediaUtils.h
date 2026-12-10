// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "Internationalization/Text.h"

class UClass;
class UDisplayClusterConfigurationData;
class UObject;

/** The seamless bloom map's media setup (Stage Settings > Bloom Settings), shared by the Bloom Media Configuration dialog and scripts. */
namespace UE::DisplayClusterConfigurator::BloomMedia
{
	/**
	 * The map and render nodes a setup starts from: the cluster nodes of the current bloom media, or, without any, the
	 * headless nodes and nodes without viewports as map nodes and the others as render nodes.
	 */
	void GetDefaultNodes(const UDisplayClusterConfigurationData& ConfigData, TSet<FString>& OutMapNodes, TSet<FString>& OutRenderNodes);

	/**
	 * Every reason the setup can't be applied; empty when it can. The media source and output must work together and reach
	 * several render nodes, both node lists must be non-empty and share no node, network media needs a single map node, and
	 * local media needs exactly one map node on each host with render nodes. MediaSource and MediaOutput may be class
	 * default objects.
	 */
	TArray<FText> Validate(const UDisplayClusterConfigurationData& ConfigData, const UObject* MediaSource, const UObject* MediaOutput,
		const TSet<FString>& MapNodes, const TSet<FString>& RenderNodes);

	/**
	 * Replaces the bloom map's media groups with one output group for the map nodes and one input group for the render
	 * nodes, each with a new media object of the given class, owned by ConfigData and set up for the bloom map. Validate
	 * first; the caller records the change in its transaction.
	 */
	void Apply(UDisplayClusterConfigurationData& ConfigData, UClass* MediaSourceClass, UClass* MediaOutputClass,
		const TSet<FString>& MapNodes, const TSet<FString>& RenderNodes);
}
