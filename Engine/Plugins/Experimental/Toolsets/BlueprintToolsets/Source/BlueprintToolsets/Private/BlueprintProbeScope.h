// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Engine/Blueprint.h"
#include "Math/IntPoint.h"
#include "Templates/Tuple.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UEdGraph;
class UEdGraphNode;

namespace UE::BlueprintToolsets
{
	/**
	 * Brackets a probe that creates throwaway nodes or graphs to inspect them. On destruction every
	 * node and graph added since construction is removed from the Blueprint and the package dirty
	 * flag and compile status are put back, so the probe leaves nothing behind. Nodes that existed
	 * at construction are never removed, and any the probe reused and moved go back to where they were.
	 */
	class FBlueprintProbeScope
	{
	public:
		explicit FBlueprintProbeScope(UBlueprint& InBlueprint);
		~FBlueprintProbeScope();

		FBlueprintProbeScope(const FBlueprintProbeScope&) = delete;
		FBlueprintProbeScope& operator=(const FBlueprintProbeScope&) = delete;

	private:
		UBlueprint& Blueprint;
		TSet<const UEdGraph*> GraphsBefore;
		TSet<const UEdGraphNode*> NodesBefore;
		TArray<TPair<TWeakObjectPtr<UEdGraphNode>, FIntPoint>> PositionsBefore;
		EBlueprintStatus StatusBefore;
		bool bWasDirty = false;
	};
}
