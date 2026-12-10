// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Internationalization/Text.h"
#include "Widgets/SNullWidget.h"

template <typename FuncType> class TFunctionRef;
enum class EAssetTypeActivationOpenedMethod : uint8;
struct FAssetData;
struct FARFilter;
class FString;
class UObject;
class UPCGGraph;
class UPCGNode;
class SWidget;

namespace PCGEditorUtils
{
	bool IsAssetPCGBlueprint(const FAssetData& InAssetData);

	/** 
	* From an object, get its parent package and a unique name 
	* For example, if you want to create a new asset next to the original object, it will return the parent package of the original package
	* and a unique name for the new asset.
	*/
	void GetParentPackagePathAndUniqueName(const UObject* OriginalObject, const FString& NewAssetTentativeName, FString& OutPackagePath, FString& OutUniqueName);

	/** Collapses nodes and editor extras into an embedded graph, or a new unsaved asset at AssetPath (a full object path).
	 * Returns nullptr and sets OutFailReason on failure. Handles the transaction and editor refresh; the caller decides whether to save.
	 */
	UPCGGraph* CollapseNodesToSubgraph(UPCGGraph* Graph, const TArray<UPCGNode*>& Nodes, TArray<UObject*> ExtraNodesToCollapse, FText& OutFailReason, const FString& AssetPath = FString(), const FText& NewGraphTitle = FText());

	/** Checks editability and sibling display names before renaming an embedded graph, returning a failure reason on rejection. */
	bool CanRenameEmbeddedSubgraph(UPCGGraph* EmbeddedGraph, const FText& Name, FText& OutFailReason);

	/** Renames an embedded graph's display title in a transaction, returning a failure reason on rejection. */
	bool RenameEmbeddedSubgraph(UPCGGraph* EmbeddedGraph, const FText& Name, FText& OutFailReason);

	/** Finds references within the owning package, excluding the graph's ownership hierarchy. */
	TArray<UObject*> GetEmbeddedSubgraphReferencers(UPCGGraph* EmbeddedGraph);

	/** Deletes an embedded graph in a transaction; optionally clears references. Returns a failure reason without displaying dialogs. */
	bool DeleteEmbeddedSubgraph(UPCGGraph* EmbeddedGraph, FText& OutFailReason, bool bAllowReferenced = false);

	/** Methods related to visiting asset data. Ends early if InFunc returns false */
	void ForEachAssetData(const FARFilter& Filter, TFunctionRef<bool(const FAssetData&)> InFunc);

	void ForEachPCGBlueprintAssetData(TFunctionRef<bool(const FAssetData&)> InFunc);
	void ForEachPCGSettingsAssetData(TFunctionRef<bool(const FAssetData&)> InFunc);
	void ForEachPCGGraphAssetData(TFunctionRef<bool(const FAssetData&)> InFunc);
	void ForEachPCGAssetData(TFunctionRef<bool(const FAssetData&)> InFunc);

	/** Asset deprecation methods */
	void ForcePCGBlueprintVariableVisibility();

	/** Opens a template picker dialog. Returns true if user selected 'ok'. */
	bool PickGraphTemplate(FAssetData& OutData, const FText& InTitleOverride = FText());

	/** Open an asset or jumps to an actor/component and select it. Will load it, and won't load a new level*/
	void OpenAssetOrMoveToActorOrComponent(const FSoftObjectPath& InPath);

	/** Returns Edit when the asset can be modified, View for assets that only support read-only opening (e.g. cooked). */
	EAssetTypeActivationOpenedMethod GetAssetOpenMethod(const UObject* InAsset);

	void OpenConfirmationDialog(FText InMessage, TFunction<void()> OnOk, TFunction<void()> OnCancel = [] {}, TSharedPtr<SWidget> InAdditionalContent = SNullWidget::NullWidget);
} // namespace PCGEditorUtils
