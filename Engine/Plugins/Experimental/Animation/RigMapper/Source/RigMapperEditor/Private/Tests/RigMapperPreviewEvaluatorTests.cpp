// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "CrossRig/RigMapperPreviewEvaluator.h"
#include "RigMapperDefinition.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Covers the evaluation core only. ApplyToTarget needs two live skeletal mesh components and therefore
 * belongs with the preview scene's own testing - EvaluatePose is deliberately separable from it precisely
 * so the value-packing logic, which is where the correctness risk lives, can be tested without a world.
 */
namespace UE::RigMapper::CrossRig::Tests::Preview
{
	/**
	 * Mark a hand-built fixture as validated, exactly as FRigMapperPreviewViewModel::RefreshFromGraph does
	 * for its scratch definition.
	 *
	 * Without this, FRigMapperProcessor logs "definition was not validated" for every fixture it compiles -
	 * a correct warning (bValidated defaults to false on a fresh object and nothing here had run
	 * validation) but pure noise in a test log, where it buries any warning that would actually matter.
	 * Validation genuinely passes for both fixtures below: each declares non-empty Inputs and Outputs, and
	 * IsDefinitionValid accepts an Output linking directly to an Input as well as to a feature.
	 */
	static URigMapperDefinition* MarkValidated(URigMapperDefinition* InDefinition)
	{
		InDefinition->Validate(nullptr);
		return InDefinition;
	}

	/** Inputs passed straight through to outputs - isolates the packing logic from any feature math. */
	static URigMapperDefinition* MakePassthroughDefinition()
	{
		URigMapperDefinition* Definition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);

		Definition->Inputs.Add(TEXT("SourceA"));
		Definition->Inputs.Add(TEXT("SourceB"));

		// An output may link directly to an input node: inputs are nodes in the compiled graph like any
		// feature, so this is a legal passthrough rather than a test-only shortcut.
		Definition->Outputs.Add(TEXT("TargetA"), TEXT("SourceA"));
		Definition->Outputs.Add(TEXT("TargetB"), TEXT("SourceB"));

		return MarkValidated(Definition);
	}

	/** A weighted sum, so values must actually travel through feature math to reach the output. */
	static URigMapperDefinition* MakeWeightedSumDefinition()
	{
		URigMapperDefinition* Definition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);

		Definition->Inputs.Add(TEXT("SourceA"));
		Definition->Inputs.Add(TEXT("SourceB"));

		FRigMapperWsFeature Blend(TEXT("Blend"));
		Blend.Inputs.Add(TEXT("SourceA"), 0.5);
		Blend.Inputs.Add(TEXT("SourceB"), 0.25);
		Definition->Features.WeightedSums.Add(Blend);

		Definition->Outputs.Add(TEXT("TargetBlend"), TEXT("Blend"));

		return MarkValidated(Definition);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperPreviewEvaluatorTest,
	"RigMapper.CrossRig.PreviewEvaluator",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPreviewEvaluatorTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::CrossRig::Tests::Preview;

	// A fresh evaluator drives nothing, and must say so rather than crashing.
	{
		FRigMapperPreviewEvaluator Evaluator;
		TestFalse(TEXT("An evaluator with no definition is not ready"), Evaluator.IsReadyToEvaluate());

		TMap<FName, float> OutCurves;
		TestFalse(TEXT("Evaluating without a definition fails"), Evaluator.EvaluatePose({ { TEXT("SourceA"), 1.0f } }, OutCurves));
		TestTrue(TEXT("A failed evaluation is reported as failed"), Evaluator.GetLastStats().bEvaluationFailed);

		Evaluator.SetDefinition(nullptr);
		TestFalse(TEXT("Setting a null definition leaves the evaluator unready"), Evaluator.IsReadyToEvaluate());
	}

	// Full match: every declared input present on the source.
	{
		FRigMapperPreviewEvaluator Evaluator;
		Evaluator.SetDefinition(MakePassthroughDefinition());

		TMap<FName, float> OutCurves;
		const bool bEvaluated = Evaluator.EvaluatePose(
			{ { TEXT("SourceA"), 0.25f }, { TEXT("SourceB"), 0.75f } },
			OutCurves);

		TestTrue(TEXT("A fully matched pose evaluates"), bEvaluated);
		TestTrue(TEXT("The evaluator is ready after a successful evaluation"), Evaluator.IsReadyToEvaluate());

		if (const float* TargetA = OutCurves.Find(TEXT("TargetA")))
		{
			TestTrue(TEXT("TargetA carries SourceA's value"), FMath::IsNearlyEqual(*TargetA, 0.25f, KINDA_SMALL_NUMBER));
		}
		else
		{
			AddError(TEXT("Expected an output curve named TargetA"));
		}

		if (const float* TargetB = OutCurves.Find(TEXT("TargetB")))
		{
			TestTrue(TEXT("TargetB carries SourceB's value"), FMath::IsNearlyEqual(*TargetB, 0.75f, KINDA_SMALL_NUMBER));
		}
		else
		{
			AddError(TEXT("Expected an output curve named TargetB"));
		}

		const FRigMapperPreviewStats& Stats = Evaluator.GetLastStats();
		TestEqual(TEXT("Both inputs are reported as matched"), Stats.MatchedInputCount, 2);
		TestEqual(TEXT("The definition's input count is reported"), Stats.DefinitionInputCount, 2);
		TestEqual(TEXT("The source curve count is reported"), Stats.SourceCurveCount, 2);
		TestFalse(TEXT("A successful evaluation is not flagged as failed"), Stats.bEvaluationFailed);

		// The stats exist to explain a motionless target; they must survive for the UI to read.
		TestEqual(TEXT("The last output curves are retained"), Evaluator.GetLastOutputCurves().Num(), OutCurves.Num());
	}

	/**
	 * Partial match. This is the case the stats exist for: a definition authored against a different
	 * source rig still evaluates, but drives almost nothing, and the user needs to be told which of those
	 * two things happened.
	 */
	{
		FRigMapperPreviewEvaluator Evaluator;
		Evaluator.SetDefinition(MakePassthroughDefinition());

		TMap<FName, float> OutCurves;
		TestTrue(TEXT("A partially matched pose still evaluates"),
			Evaluator.EvaluatePose({ { TEXT("SourceA"), 0.5f } }, OutCurves));

		const FRigMapperPreviewStats& Stats = Evaluator.GetLastStats();
		TestEqual(TEXT("Only the present input is counted as matched"), Stats.MatchedInputCount, 1);
		TestEqual(TEXT("The definition's full input count is still reported"), Stats.DefinitionInputCount, 2);

		TestTrue(TEXT("The matched input still produces its output"), OutCurves.Contains(TEXT("TargetA")));

		// An input the source rig does not have is left UNSET rather than defaulted to zero, so its output
		// is omitted instead of being reported as a real zero the definition never produced.
		TestFalse(TEXT("An unmatched input produces no output curve"), OutCurves.Contains(TEXT("TargetB")));
	}

	// Curves the definition does not declare must be ignored, not appended or mistaken for inputs.
	{
		FRigMapperPreviewEvaluator Evaluator;
		Evaluator.SetDefinition(MakePassthroughDefinition());

		TMap<FName, float> OutCurves;
		TestTrue(TEXT("Extra source curves do not break evaluation"),
			Evaluator.EvaluatePose(
				{ { TEXT("SourceA"), 0.5f }, { TEXT("SourceB"), 0.5f }, { TEXT("UnrelatedCurve"), 1.0f } },
				OutCurves));

		const FRigMapperPreviewStats& Stats = Evaluator.GetLastStats();
		TestEqual(TEXT("The unrelated curve counts toward the source total"), Stats.SourceCurveCount, 3);
		TestEqual(TEXT("The unrelated curve does not count as a matched input"), Stats.MatchedInputCount, 2);
		TestFalse(TEXT("The unrelated curve does not appear in the output"), OutCurves.Contains(TEXT("UnrelatedCurve")));
	}

	// Values must survive actual feature math, not just passthrough wiring.
	{
		FRigMapperPreviewEvaluator Evaluator;
		Evaluator.SetDefinition(MakeWeightedSumDefinition());

		TMap<FName, float> OutCurves;
		TestTrue(TEXT("A weighted sum definition evaluates"),
			Evaluator.EvaluatePose({ { TEXT("SourceA"), 1.0f }, { TEXT("SourceB"), 1.0f } }, OutCurves));

		if (const float* Blend = OutCurves.Find(TEXT("TargetBlend")))
		{
			// 1.0 * 0.5 + 1.0 * 0.25
			TestTrue(TEXT("The weighted sum applies its weights"), FMath::IsNearlyEqual(*Blend, 0.75f, KINDA_SMALL_NUMBER));
		}
		else
		{
			AddError(TEXT("Expected an output curve named TargetBlend"));
		}
	}

	/**
	 * Invalidate must force a recompile. Without it a live preview would keep showing the mapping as it
	 * was before an edit, because the definitions singleton caches compiled rig mappers by asset path.
	 */
	{
		FRigMapperPreviewEvaluator Evaluator;
		URigMapperDefinition* Definition = MakePassthroughDefinition();
		Evaluator.SetDefinition(Definition);

		TMap<FName, float> OutCurves;
		TestTrue(TEXT("The definition evaluates before editing"),
			Evaluator.EvaluatePose({ { TEXT("SourceA"), 1.0f } }, OutCurves));
		TestTrue(TEXT("TargetA is driven before editing"), OutCurves.Contains(TEXT("TargetA")));

		// Retarget the output at a different input, exactly as a graph edit would.
		Definition->Outputs.Reset();
		Definition->Outputs.Add(TEXT("TargetRenamed"), TEXT("SourceA"));
		Evaluator.Invalidate();

		TestFalse(TEXT("Invalidate clears the ready state until the next evaluation"), Evaluator.IsReadyToEvaluate());

		TestTrue(TEXT("The edited definition evaluates"),
			Evaluator.EvaluatePose({ { TEXT("SourceA"), 1.0f } }, OutCurves));

		TestTrue(TEXT("The edited output name is used"), OutCurves.Contains(TEXT("TargetRenamed")));
		TestFalse(TEXT("The pre-edit output name is gone"), OutCurves.Contains(TEXT("TargetA")));
	}

	// The stats must produce a non-empty explanation in every state, since the UI shows it verbatim.
	{
		FRigMapperPreviewStats Stats;
		TestFalse(TEXT("A default stats block still explains itself"), Stats.ToString().IsEmpty());

		Stats.bEvaluationFailed = true;
		TestFalse(TEXT("A failed stats block explains itself"), Stats.ToString().IsEmpty());

		Stats.bEvaluationFailed = false;
		Stats.DefinitionInputCount = 4;
		Stats.SourceCurveCount = 10;
		Stats.MatchedInputCount = 0;

		const FString ZeroMatchText = Stats.ToString();

		/**
		 * Asserts a checklist, not a cause. The previous assertion here locked in the claim that zero
		 * matches means the definition was authored against a different rig - which is wrong often
		 * enough to be harmful: the usual cause is simply that no source animation is driving the rig,
		 * and the same definition then matches most of its inputs.
		 */
		TestTrue(TEXT("A zero-match explanation points at the source animation first"), ZeroMatchText.Contains(TEXT("source animation")));

		// The source curve count must stay out of the text - see ToString on why it is a misleading
		// denominator. 10 appears nowhere else in the message, so its absence is a real check.
		TestFalse(TEXT("The source curve count is not shown to the user"), ZeroMatchText.Contains(TEXT("10")));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
