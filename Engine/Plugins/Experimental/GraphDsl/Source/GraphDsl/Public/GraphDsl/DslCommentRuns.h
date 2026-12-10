// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GraphDsl/DslCommentHeader.h"
#include "GraphDsl/DslForm.h"

// Shared conversion between nested comment-box headers and contiguous runs of eligible forms.
namespace UE::GraphDsl::CommentRuns
{
	// Members are direct; descendants are reached through Parent links.
	struct FDslCommentRun
	{
		FDslCommentHeader Header;
		TArray<int32> Members;
		int32 Parent = INDEX_NONE;
	};

	/** A depth-N header closes open runs at depth N or deeper and nests under the nearest remaining
	 *  parent. Ineligible forms neither join nor close a run. OutRunOf stores the innermost owner. */
	GRAPHDSL_API void PartitionRuns(TArrayView<const FDslForm* const> Items,
		TFunctionRef<bool(const FDslForm&)> JoinsRun,
		TArray<FDslCommentRun>& OutRuns, TArray<int32>& OutRunOf);

	// Queued headers attach to the next emitted form.
	struct FDslRunEmitter
	{
		TArray<FString> Pending;

		// Queues header lines for the next form.
		void Queue(TArray<FString> HeaderLines)
		{
			Pending.Append(MoveTemp(HeaderLines));
		}

		// Moves all queued header lines onto Form.
		void Attach(FDslForm& Form)
		{
			if (!Pending.IsEmpty())
			{
				Form.LeadingCommentLines.Append(MoveTemp(Pending));
				Pending.Reset();
			}
		}
	};
}
