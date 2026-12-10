// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimTree/UAFAnimTreeCompilationHandler.h"

#include "AnimNode/UAFAnimTreeEdGraph.h"
#include "AnimNode/UAFAnimTree_EditorData.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UncookedOnlyUtils.h"

namespace UE::UAF::AnimNodeEditor
{
	FUAFAnimTreeCompilationHandler::FUAFAnimTreeCompilationHandler(const UObject* InAsset)
		: FAssetCompilationHandler(InAsset)
	{
	}

	UE::UAF::Editor::FCompilationResult FUAFAnimTreeCompilationHandler::GetCompilationResult(TSharedRef<Workspace::IWorkspaceEditor> InWorkspaceEditor, const UObject* InAsset) const
	{
		UE::UAF::Editor::FCompilationResult Result = FAssetCompilationHandler::GetCompilationResult(InWorkspaceEditor, InAsset);

		const UUAFAnimTree* AnimTree = Cast<UUAFAnimTree>(InAsset);
		if (AnimTree)
		{
			if (const UUAFAnimTree_EditorData* EditorData = UncookedOnly::FUtils::GetEditorData<UUAFAnimTree_EditorData>(AnimTree))
			{
				if (const UUAFAnimTreeEdGraph* Graph = EditorData->GetGraph())
				{
					if (Graph->bModifiedSinceCompile)
					{
						// mark dirty if we have a graph, and it has been edited since last compile (old assets may have no graph and don't require a compile)
						Result.Status = FMath::Max(Result.Status, UE::UAF::Editor::ECompileStatus::Dirty);
					}
				}
			}
		}

		return Result;
	}
}
