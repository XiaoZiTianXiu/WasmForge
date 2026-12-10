// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PCGEditorScriptingTypes.h"
#include "PCGGraph.h"
#include "PCGSubgraph.h"
#include "PCGVolume.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

namespace PCGEditorScripting
{
	namespace Json
	{
		TSharedPtr<FJsonObject> ParseJson(const FString& JsonString);
		FString ToJsonString(const TSharedPtr<FJsonObject>& JsonObject);
		FString ToJsonString(const TArray<TSharedPtr<FJsonValue>>& JsonArray);
	}

	namespace Graph
	{
		// Clones SourceBag, excluding internal PCG params (see Constants::PrimitiveInternalParamNames).
		FInstancedPropertyBag BuildFilteredBag(const FInstancedPropertyBag& SourceBag);

		// Marks each top-level key in JsonKeys as an override on the graph instance's parameter bag.
		void EnablePropertyOverrides(UPCGGraphInstance* GraphInstance, const TSharedPtr<FJsonObject>& JsonKeys);

		// True for PCG-internal params that should never be shown or edited by the LLM.
		bool IsPrimitiveInternalParam(const FProperty* Property);

		// Re-raises captured errors/warnings from a scoped call as script errors to the tool caller.
		void RaiseScopedErrors(const PCGUtils::FScopedCall& ScopedCall);

		// Maps a log verbosity to the short severity label used in FPCGNodeExecutionMessage.
		FString VerbosityToString(ELogVerbosity::Type Verbosity);

		// Returns Graph's user-parameters bag, minus internal params.
		FInstancedPropertyBag GetGraphParams(const UPCGGraph* Graph);

		// Returns only the params the subgraph node overrides from its graph defaults.
		FInstancedPropertyBag GetSubgraphNodeParamOverrides(const UPCGSubgraphSettings* SubgraphSettings, const UPCGGraph* Subgraph);

		// Applies JSON param values to the graph instance's overrides bag and marks each as overridden.
		bool SetGraphInstanceParams(UPCGGraphInstance* GraphInstance, const FString& JsonParams);

		// Returns FPCGNodeInfo for every node in Graph (including the synthetic input/output nodes).
		TArray<FPCGNodeInfo> GetGraphNodesInfo(const UPCGGraph* Graph);

		// Returns the editable, LLM-visible FPropertys defined on InSettingsClass (stops at UPCGSettings).
		TArray<FProperty*> GetNodePropertiesFromSettings(TSubclassOf<UPCGSettings> InSettingsClass);

		// Builds the "display title -> default settings" lookup for exposed native PCG settings classes currently loaded.
		TMap<FName, UPCGSettings*> GetNodeNameToSettingsMap();

		// Returns the display-ready info (name, position, type, overrides) for a single node.
		FPCGNodeInfo GetNodeInfo(const UPCGNode* Node);

		// Converts PCG pin properties into FPCGPinInfo records for schema output.
		TArray<FPCGPinInfo> GetNodePinsSchema(const TArray<FPCGPinProperties>& PinProperties);

		// Returns every edge in Graph as FPCGEdgeInfo (src/dest node + pin labels).
		TArray<FPCGEdgeInfo> GetGraphEdges(const UPCGGraph* Graph);

		// Returns a cached fresh instance of PCGSettingClass (avoids stale CDO defaults).
		UPCGSettings* GetRealDefaultObject(UClass* PCGSettingClass);

		// Finds PCG graph assets in the given package paths, optionally filtered by a path-substring predicate.
		TArray<FString> FindGraphPaths(const TSet<FName>& PackagePaths, TFunctionRef<bool(const FString& /*PathName*/)> PathPredicate = [](const FString&) { return true; });
	}

	namespace Constants
	{
		static const TSet<FString> PrimitiveInternalParamNames = {
			TEXT("InputsProcessingGraph"), TEXT("InputsFallbackGraph"), TEXT("CoreProcessGraph"), TEXT("PrepareOutputsGraph")
		};

	}

}
