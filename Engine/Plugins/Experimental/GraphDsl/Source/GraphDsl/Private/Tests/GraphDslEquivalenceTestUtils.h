// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslFormatter.h"
#include "GraphDsl/DslParser.h"
#include "GraphDsl/GraphDslService.h"
#include "GraphDsl/GraphDslTestKit.h"
#include "Tests/TestDomain/GraphDslTestAsset.h"
#include "Tests/TestDomain/GraphDslTestDomain.h"
#include "UObject/Package.h"

namespace GraphDslEquivalence
{
	using namespace UE::GraphDsl;

	using FEquivAsset = UE::GraphDsl::TestKit::TGraphDslAssetFixture<UGraphDslTestAsset>;

	/** Returns canonical raised text without automatic positions. Other metadata remains part of
	 * equivalence, and failures are reported separately so two failures cannot compare equal. */
	inline FString RaiseStripped(IGraphDslDomain& Domain, UObject* Asset, bool& bOutOk, FString& OutError)
	{
		TArray<FDslForm> Forms;
		FGraphDslError Error;
		if (!Domain.Raise(Asset, FString(), Forms, Error))
		{
			bOutOk = false;
			OutError = FString::Printf(TEXT("raise failed: %s"), *Error.FormatForModel());
			return FString();
		}
		bOutOk = true;
		RemoveMetaKeywordPairs(Forms, TEXT(":!pos"));
		return FDslFormatter::Format(Forms);
	}

	// Results of applying one transition through incremental Edit and full Write.
	struct FEquivResult
	{
		bool bOk = false;
		FString ErrorText;
		FString FastPathText;
		FString RelowerText;
		bool bUsedFastPath = false;

	// Operations invoked by the incremental path.
		TArray<FString> FastPathEditCallLog;

		// Warnings returned by each path.
		TArray<FString> FastPathWarnings;
		TArray<FString> RelowerWarnings;
	};

	/** Applies Baseline -> Target through Edit and full Write, then captures both canonical graphs.
	 * Fresh services isolate domain state and operation logs. */
	inline FEquivResult RunEquivalence(const TCHAR* NameStem, const FString& Baseline, const FString& Target,
		bool bGranularOpsNotImplemented = false)
	{
		FEquivResult Out;

		FGraphDslService FastService;
		FTestGraphDslDomain FastDomain;

		FGraphDslService RelowerService;
		FTestGraphDslDomain RelowerDomain;

		FEquivAsset FastAsset(*FString::Printf(TEXT("/Temp/GraphDslEquivFast_%s"), NameStem));
		FEquivAsset RelowerAsset(*FString::Printf(TEXT("/Temp/GraphDslEquivRelower_%s"), NameStem));

		// Granular edit path.
		{
			TValueOrError<FGraphDslResult, FGraphDslError> W = FastService.Write(FastDomain, FastAsset.Path, Baseline, FString());
			if (W.HasError()) { Out.ErrorText = FString::Printf(TEXT("fast baseline write: %s"), *W.GetError().FormatForModel()); return Out; }
			TValueOrError<FGraphDslResult, FGraphDslError> R = FastService.Read(FastDomain, FastAsset.Path, FString(), false);
			if (R.HasError()) { Out.ErrorText = FString::Printf(TEXT("fast read: %s"), *R.GetError().FormatForModel()); return Out; }

			// A whole-text replacement still exercises the planner against its annotated baseline.
			FastDomain.bGranularOpsNotImplemented = bGranularOpsNotImplemented;
			FastDomain.CallLog.Reset();
			const TArray<FDslTextEdit> Edits = { { R.GetValue().Dsl, Target, /*bReplaceAll*/ false } };
			TValueOrError<FGraphDslResult, FGraphDslError> E = FastService.Edit(FastDomain, FastAsset.Path, Edits, R.GetValue().Revision, FString());
			if (E.HasError()) { Out.ErrorText = FString::Printf(TEXT("fast edit: %s"), *E.GetError().FormatForModel()); return Out; }
			Out.bUsedFastPath = E.GetValue().bUsedFastPath;
			Out.FastPathEditCallLog = FastDomain.CallLog;
			Out.FastPathWarnings = E.GetValue().Warnings;

			// Display text must reparse before it can be used as an edit baseline.
			TValueOrError<TArray<FDslForm>, FDslParseError> Reparsed = FDslParser::Parse(E.GetValue().Dsl);
			if (Reparsed.HasError())
			{
				Out.ErrorText = FString::Printf(TEXT("fast-path result text does not re-parse: %s"), *Reparsed.GetError().Message);
				return Out;
			}
		}

		// Full re-lower path.
		{
			TValueOrError<FGraphDslResult, FGraphDslError> W1 = RelowerService.Write(RelowerDomain, RelowerAsset.Path, Baseline, FString());
			if (W1.HasError()) { Out.ErrorText = FString::Printf(TEXT("relower baseline write: %s"), *W1.GetError().FormatForModel()); return Out; }
			TValueOrError<FGraphDslResult, FGraphDslError> W2 = RelowerService.Write(RelowerDomain, RelowerAsset.Path, Target, FString());
			if (W2.HasError()) { Out.ErrorText = FString::Printf(TEXT("relower target write: %s"), *W2.GetError().FormatForModel()); return Out; }
			Out.RelowerWarnings = W2.GetValue().Warnings;
		}

		bool bFastRaiseOk = false, bRelowerRaiseOk = false;
		FString FastRaiseErr, RelowerRaiseErr;
		Out.FastPathText = RaiseStripped(FastDomain, FastAsset.Asset, bFastRaiseOk, FastRaiseErr);
		Out.RelowerText = RaiseStripped(RelowerDomain, RelowerAsset.Asset, bRelowerRaiseOk, RelowerRaiseErr);
		if (!bFastRaiseOk || !bRelowerRaiseOk)
		{
			Out.bOk = false;
			Out.ErrorText = !bFastRaiseOk ? FString::Printf(TEXT("fast %s"), *FastRaiseErr)
				: FString::Printf(TEXT("relower %s"), *RelowerRaiseErr);
			return Out;
		}
		Out.bOk = true;
		return Out;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
