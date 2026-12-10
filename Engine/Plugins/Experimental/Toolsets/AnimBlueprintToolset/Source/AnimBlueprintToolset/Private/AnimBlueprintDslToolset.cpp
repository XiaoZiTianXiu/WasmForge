// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimBlueprintDslToolset.h"

#include "AnimBlueprintDslDomain.h"
#include "GraphDsl/DslTextEdits.h"
#include "GraphDsl/GraphDslDocs.h"
#include "GraphDsl/GraphDslService.h"
#include "Kismet/KismetSystemLibrary.h"

namespace
{
	// Converts the reflected tool input to the core edit type.
	TArray<UE::GraphDsl::FDslTextEdit> ToCoreEdits(const TArray<FGraphDslTextReplacement>& BoundaryEdits)
	{
		TArray<UE::GraphDsl::FDslTextEdit> Out;
		Out.Reserve(BoundaryEdits.Num());
		for (const FGraphDslTextReplacement& Edit : BoundaryEdits)
		{
			UE::GraphDsl::FDslTextEdit CoreEdit;
			CoreEdit.OldString = Edit.OldString;
			CoreEdit.NewString = Edit.NewString;
			CoreEdit.bReplaceAll = Edit.bReplaceAll;
			Out.Add(MoveTemp(CoreEdit));
		}
		return Out;
	}

	// Omits a canonical payload the caller can already reproduce byte-for-byte.
	FGraphDslWriteResult ToWriteResult(UE::GraphDsl::FGraphDslResult&& CoreResult)
	{
		FGraphDslWriteResult Out;
		Out.bDslOmitted = CoreResult.bDslMatchesInput;
		if (!Out.bDslOmitted)
		{
			Out.Dsl = MoveTemp(CoreResult.Dsl);
		}
		Out.Revision = MoveTemp(CoreResult.Revision);
		Out.Warnings = MoveTemp(CoreResult.Warnings);
		return Out;
	}

	UE::GraphDsl::AnimBlueprintDsl::FAnimBlueprintDslDomain& AnimBlueprintDomain()
	{
		return UE::GraphDsl::AnimBlueprintDsl::FAnimBlueprintDslDomain::Get();
	}
}

FGraphDslReadResult UAnimBlueprintDslToolset::Read(const FString& AssetPath, const FString& Scope, bool bIncludePositions)
{
	using namespace UE::GraphDsl;

	TValueOrError<FGraphDslResult, FGraphDslError> Result =
		FGraphDslService::Get().Read(AnimBlueprintDomain(), AssetPath, Scope, bIncludePositions);
	if (Result.HasError())
	{
		UKismetSystemLibrary::RaiseScriptError(Result.GetError().FormatForModel());
		return FGraphDslReadResult();
	}

	FGraphDslResult CoreResult = Result.StealValue();
	FGraphDslReadResult Out;
	Out.Dsl = MoveTemp(CoreResult.Dsl);
	Out.Revision = MoveTemp(CoreResult.Revision);
	return Out;
}

FGraphDslWriteResult UAnimBlueprintDslToolset::Write(const FString& AssetPath, const FString& Dsl, const FString& Scope)
{
	using namespace UE::GraphDsl;

	TValueOrError<FGraphDslResult, FGraphDslError> Result =
		FGraphDslService::Get().Write(AnimBlueprintDomain(), AssetPath, Dsl, Scope);
	if (Result.HasError())
	{
		UKismetSystemLibrary::RaiseScriptError(Result.GetError().FormatForModel());
		return FGraphDslWriteResult();
	}
	return ToWriteResult(Result.StealValue());
}

FGraphDslWriteResult UAnimBlueprintDslToolset::Edit(
	const FString& AssetPath,
	const TArray<FGraphDslTextReplacement>& Edits,
	const FString& Revision,
	const FString& Scope)
{
	using namespace UE::GraphDsl;

	TValueOrError<FGraphDslResult, FGraphDslError> Result =
		FGraphDslService::Get().Edit(AnimBlueprintDomain(), AssetPath, ToCoreEdits(Edits), Revision, Scope);
	if (Result.HasError())
	{
		UKismetSystemLibrary::RaiseScriptError(Result.GetError().FormatForModel());
		return FGraphDslWriteResult();
	}
	return ToWriteResult(Result.StealValue());
}

FString UAnimBlueprintDslToolset::Docs()
{
	using namespace UE::GraphDsl;

	return GetCommonGrammarDocs() + TEXT("\n") + DialectDocsFor(AnimBlueprintDomain());
}

FString UAnimBlueprintDslToolset::Schema(const FString& AssetPath, const FString& NodeType)
{
	using namespace UE::GraphDsl;

	TValueOrError<FString, FGraphDslError> Result =
		FGraphDslService::Get().NodeSchema(AnimBlueprintDomain(), AssetPath, NodeType);
	if (Result.HasError())
	{
		UKismetSystemLibrary::RaiseScriptError(Result.GetError().FormatForModel());
		return FString();
	}
	return Result.StealValue();
}
