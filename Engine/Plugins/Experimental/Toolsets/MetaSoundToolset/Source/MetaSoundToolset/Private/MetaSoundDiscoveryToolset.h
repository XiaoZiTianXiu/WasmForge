// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaSoundToolsetTypes.h"
#include "MetasoundEditorDataTypes.h"
#include "MetasoundEditorInterfaceTypes.h"
#include "ToolsetRegistry/ToolsetDefinition.h"

#include "MetaSoundDiscoveryToolset.generated.h"

/**
 * What a MetaSound graph can be built from -- node classes, interfaces, data types and pages.
 *
 * Read-only and builder-agnostic: callable before any builder exists.
 */
UCLASS(BlueprintType, MinimalAPI)
class UMetaSoundDiscoveryToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	//~ Begin UToolsetDefinition interface
	virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End UToolsetDefinition interface

	/**
	 * Registered node classes matching Pattern, best first, one group per node. Highest versions only;
	 * no deprecated classes. No pins: describe the chosen class before wiring it.
	 *
	 * The session's first call waits on the asset scan, so an empty result means nothing matched.
	 *
	 * Every term must match the class triple, display name, description, keywords or category.
	 * Ranked by match strength, an exact name first; ties rank UE before Experimental. Asset
	 * MetaSounds are listed loaded or not, and match by asset name.
	 *
	 * @param Pattern Whitespace-separated terms. Empty matches all.
	 * @param Inputs Keep classes with these input types. Entries AND; "|" ORs within one, e.g.
	 *               ["Audio", "Float|Int32"]. Exact, case-insensitive: "Float" misses "Float:Array".
	 * @param Outputs Same, for outputs.
	 * @param bIncludeNonAddable Include what cannot be added to a graph: Input / Output / Literal /
	 *                           Variable / Template scaffolding, non-Referenceable MetaSounds.
	 * @param MaxResults Groups to return. 0 or less returns all.
	 * @param FirstResult Groups to skip.
	 * @param MaxPerGroup Variants or suffixes to list per group, applied only where it at least
	 *                    halves the list. 0 or less lists all.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MetaSoundDiscoveryToolset")
	static UMetaSoundNodeClassSearchAsyncResult* FindNodeClasses(
		const FString& Pattern,
		const TArray<FString>& Inputs,
		const TArray<FString>& Outputs,
		bool bIncludeNonAddable = false,
		int32 MaxResults = 20,
		int32 FirstResult = 0,
		int32 MaxPerGroup = 8);

	/**
	 * A registered class's default pins, without adding a node. Resolves the highest version. Errors
	 * when no class has that name.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MetaSoundDiscoveryToolset")
	static FMetaSoundNodeClassPins DescribeNodeClass(
		const FString& Namespace,
		const FString& Name,
		const FString& Variant);

	/**
	 * Returns every registered interface at its highest version, sorted by name. Deprecated interfaces are listed too.
	 * Their UClassOptions mark them not modifiable.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MetaSoundDiscoveryToolset")
	static TArray<FMetasoundFrontendVersion> GetAllInterfaces();

	/**
	 * Returns the highest registered version of one interface: its inputs, outputs, description and per-class
	 * options. Errors on an unknown name.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MetaSoundDiscoveryToolset")
	static FMetaSoundInterfaceInfo GetInterfaceInfo(const FString& InterfaceName);

	/**
	 * Lists the data types a graph input, output or variable can use, sorted by name. Array types are not listed.
	 * Check bHasArrayType instead.
	 *
	 * @param Pattern Terms separated by spaces. Each term must appear in the type name, ignoring case. An empty
	 *                pattern lists every type.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MetaSoundDiscoveryToolset")
	static TArray<FMetaSoundDataTypeInfo> FindGraphMemberDataTypes(const FString& Pattern);

	/**
	 * Returns one registered data type. Array types and types that only node pins use are accepted. Errors on an
	 * unknown name.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MetaSoundDiscoveryToolset")
	static FMetaSoundDataTypeInfo GetDataTypeInfo(const FString& DataTypeName);

	/**
	 * Page names the project declares, Default first -- the set AddGraphPage draws from. A name means
	 * the same page on every MetaSound. For the pages one asset carries, read Pages off a graph record.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MetaSoundDiscoveryToolset")
	static TArray<FName> FindRegisteredPages();
};
