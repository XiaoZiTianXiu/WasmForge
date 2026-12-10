// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Expressions/Input/TG_Expression_Texture.h"
#include "Expressions/Input/TG_Expression_TexturePath.h"
#include "Job/JobBatch.h"
#include "Model/Mix/MixUpdateCycle.h"
#include "TG_HelperFunctions.h"
#include "TG_Node.h"
#include "TG_Pin.h"
#include "Templates/Function.h"
#include "TextureGraph.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectHash.h"

/**
 * GetGraphIssues evaluates, but must not schedule a render. Preserve pin values/conversion
 * state and the stock image inputs' cross-evaluation caches so the unscheduled batch cannot
 * poison the next render. SetupAndEvaluate copies output SelfVars back into expressions;
 * array evaluation also changes downstream pins' runtime value types.
 *
 * This is deliberately Toolset-local. Normal interactive/render evaluations are unchanged.
 */
class FScopedTextureGraphIssueEvaluation
{
public:
	explicit FScopedTextureGraphIssueEvaluation(UTextureGraph* Graph)
		: SourceGraph(Graph)
	{
		check(IsInGameThread());
		check(Graph && Graph->TextureGraph);

		// Runtime subgraphs are owned beneath their expression nodes. Include them without
		// traversing referenced source assets (which are not the evaluated runtime instances).
		ForEachObjectWithOuter(Graph, [this](UObject* Object)
		{
			if (UTG_Pin* Pin = Cast<UTG_Pin>(Object))
			{
				PreserveVar(Pin->EditSelfVar());
				PreserveVar(Pin->EditConvertedVar());
			}
			else if (UTG_Expression_Texture* Texture = Cast<UTG_Expression_Texture>(Object))
			{
				PreserveImageInput(Texture);
			}
			else if (UTG_Expression_TexturePath* TexturePath = Cast<UTG_Expression_TexturePath>(Object))
			{
				PreserveImageInput(TexturePath);
			}
		}, EGetObjectsFlags::IncludeNestedObjects);

		FTG_HelperFunctions::InitTargets(Graph);
		FInvalidationDetails Details;
		Details.All();
		Details.Mix = Graph;
		Batch = JobBatch::Create(Details);
	}

	~FScopedTextureGraphIssueEvaluation()
	{
		for (TFunction<void()>& Restore : RestoreState)
		{
			Restore();
		}

		// JobBatch::Create installs a shared_ptr back-reference from Cycle to Batch.
		// Merely letting the local Batch go out of scope leaks both and their jobs.
		// End breaks that cycle; it does not schedule, render, or resolve any work.
		Batch->GetCycle()->End();
	}

	const JobBatchPtr& GetBatch() const { return Batch; }

	FScopedTextureGraphIssueEvaluation(const FScopedTextureGraphIssueEvaluation&) = delete;
	FScopedTextureGraphIssueEvaluation& operator=(const FScopedTextureGraphIssueEvaluation&) = delete;

private:
	void PreserveVar(FTG_Var* Var)
	{
		// FTG_Var's copy constructor/operator= share its Concept. CopyFrom explicitly
		// clones it so evaluation cannot mutate our snapshot through the live pin.
		FTG_Var SavedValue(Var->GetId());
		SavedValue.CopyFrom(Var);
		RestoreState.Emplace([Var, SavedValue]()
		{
			// Assignment also restores an initially empty Concept; CopyFrom does not.
			*Var = SavedValue;
		});
	}

	template <typename ExpressionType>
	void PreserveImageInput(ExpressionType* Expression)
	{
		RestoreState.Emplace(
			[Expression, SavedOutput = Expression->Output,
			 SavedOutputPath = Expression->OutputPath]()
			{
				Expression->Output = SavedOutput;
				Expression->OutputPath = SavedOutputPath;
			});
	}

	TStrongObjectPtr<UTextureGraph> SourceGraph;
	TArray<TFunction<void()>> RestoreState;
	JobBatchPtr Batch;
};
