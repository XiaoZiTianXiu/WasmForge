// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BlueprintDslOps.h"
#include "GraphDsl/GraphDslError.h"

class UBlueprint;
class UEdGraph;
class UEdGraphNode;
class UObject;

/** Helpers shared by the domain's coarse half (BlueprintDslDomain.cpp) and its granular tier
 * (BlueprintDslDomainOps.cpp). Private to the module. */
namespace UE::GraphDsl::BlueprintDsl
{
	// The one production provider. Constructed on first use; editor-only by module gating.
	FBlueprintDslOps& NativeOps();

	/** Accept only Blueprints of a served class (see IsServedBlueprintClass) that are not macro libraries.
	 *  A refused class with a known reason (see GetAssetClassRefusalReason) is refused with that reason. */
	UBlueprint* RequireBlueprint(UObject* Asset, FGraphDslError& OutError);

	// Null means RequireBlueprint refuses the asset or its running mutation is refused; the provider itself always exists.
	FBlueprintDslOps* GranularOps(UObject* Asset);

	// Resolve "", "GraphName", or "GraphName/EntryName" in canonical graph order.
	bool ResolveScope(FBlueprintDslOps& Ops, UObject* Asset, const FString& Scope,
		TArray<TPair<UEdGraph*, FString>>& OutTargets, FGraphDslError& OutError);

	UEdGraph* FindEntryGraphIn(FBlueprintDslOps& Ops, const TArray<FBlueprintDslGraphInfo>& Infos, const FString& EntryName);

	// Prefer a function graph's name over its entry label.
	UEdGraph* FindFunctionGraphIn(FBlueprintDslOps& Ops, const TArray<FBlueprintDslGraphInfo>& Infos, const FString& FnName);

	UEdGraphNode* EntryNodeByLabel(FBlueprintDslOps& Ops, UEdGraph* Graph, const FString& Label);
}
