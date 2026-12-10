// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFAnimTreeWorkspaceAssetUserData.h"

#include "AnimNextAssetWorkspaceAssetUserData.h"
#include "AnimNode/UAFAnimTreeEdGraph.h"
#include "AnimNode/UAFAnimTreeEdGraphNode.h"
#include "AnimNode/UAFAnimTree_EditorData.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/SoftObjectPath.h"
#include "UncookedOnlyUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFAnimTreeWorkspaceAssetUserData)

void UUAFAnimTreeWorkspaceAssetUserData::GetAssetRegistryTags(FAssetRegistryTagsContext Context) const
{
	Super::GetAssetRegistryTags(Context);

	// Update the cached export data outside of the saving call-path, and simply return cached data when actually saving
	if (!Context.IsSaving())
	{
		CachedExports.Exports.Reset();

		UE::UAF::UUAFAnimTree* Asset = CastChecked<UE::UAF::UUAFAnimTree>(GetOuter());
		if (const UUAFAnimTree_EditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFAnimTree_EditorData>(Asset))
		{
			FWorkspaceOutlinerItemExport& RootAssetExport = CachedExports.Exports.Add_GetRef(FWorkspaceOutlinerItemExport(Asset->GetFName(), Asset));
			RootAssetExport.GetData().InitializeAsScriptStruct(FAnimNextSharedVariablesOutlinerData::StaticStruct());
			RootAssetExport.GetData().GetMutable<FAnimNextRigVMAssetOutlinerData>().SoftAssetPtr = Asset;

			UE::UAF::UncookedOnly::FUtils::GetAssetWorkspaceExports(EditorData, CachedExports, Context);
			AppendGraphAssetReferences(*EditorData);
		}
	}

	FString TagValue;
	FWorkspaceOutlinerItemExports::StaticStruct()->ExportText(TagValue, &CachedExports, nullptr, nullptr, PPF_None, nullptr);
	Context.AddTag(FAssetRegistryTag(UE::Workspace::ExportsWorkspaceItemsRegistryTag, TagValue, FAssetRegistryTag::TT_Hidden));
}

void UUAFAnimTreeWorkspaceAssetUserData::AppendGraphAssetReferences(const UUAFAnimTree_EditorData& EditorData) const
{
	const UUAFAnimTreeEdGraph* Graph = EditorData.GetGraph();
	if (Graph == nullptr || CachedExports.Exports.IsEmpty())
	{
		return;
	}

	TArray<FSoftObjectPath> ReferencedAssetPaths;
	for (const TObjectPtr<UEdGraphNode>& Node : Graph->Nodes)
	{
		// for now, return all references (including disabled/disconnected nodes etc.)
		if (const UUAFAnimTreeEdGraphNode* AnimTreeNode = Cast<UUAFAnimTreeEdGraphNode>(Node))
		{
			UE::UAF::UncookedOnly::FUtils::GetStructAssetReferences(
				AnimTreeNode->NodeData.GetScriptStruct(), AnimTreeNode->NodeData.GetMemory(), ReferencedAssetPaths);
		}
	}

	// Copied because the array grows as references are appended to it
	const FWorkspaceOutlinerItemExport RootAssetExport = CachedExports.Exports[0];
	for (const FSoftObjectPath& ReferencedAssetPath : ReferencedAssetPaths)
	{
		CachedExports.Exports.Add(UE::UAF::UncookedOnly::FUtils::MakeAssetReferenceExport(ReferencedAssetPath, RootAssetExport, true));
	}
}
