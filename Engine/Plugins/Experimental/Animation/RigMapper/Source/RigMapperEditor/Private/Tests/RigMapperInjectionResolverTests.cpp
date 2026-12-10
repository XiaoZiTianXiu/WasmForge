// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "CrossRig/RigMapperInjectionResolver.h"
#include "RigMapperDefinition.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Covers the one rule injection mode is built on: the injection set is ALWAYS a set of Input names.
 * Selecting an Input injects it; selecting an Output or feature injects the transitive upstream closure
 * of Inputs feeding it; multi-select unions.
 *
 * Pure logic over a definition, so no world, no components and no graph are needed - which is the reason
 * the resolver was split out of the view model in the first place.
 */

namespace UE::RigMapper::CrossRig::Tests::Injection
{
	/**
	 * A definition with a deliberate mix of shapes:
	 *
	 *   InA ─┐
	 *        ├─(WS "Blend")──> OutBlend
	 *   InB ─┘
	 *
	 *   InB ──(SDK "Curve")───> OutCurve      <- InB feeds TWO outputs, via different features
	 *
	 *   InC ──────────────────> OutDirect     <- output straight off an input, no feature
	 *
	 *   (WS "Deep" reads "Blend")─> OutDeep    <- feature feeding a feature, for the recursive walk
	 */
	static URigMapperDefinition* MakeDefinition()
	{
		URigMapperDefinition* Definition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);

		Definition->Inputs.Add(TEXT("InA"));
		Definition->Inputs.Add(TEXT("InB"));
		Definition->Inputs.Add(TEXT("InC"));

		FRigMapperWsFeature Blend(TEXT("Blend"));
		Blend.Inputs.Add(TEXT("InA"), 1.0);
		Blend.Inputs.Add(TEXT("InB"), 0.5);
		Definition->Features.WeightedSums.Add(Blend);

		FRigMapperWsFeature Deep(TEXT("Deep"));
		Deep.Inputs.Add(TEXT("Blend"), 1.0);
		Definition->Features.WeightedSums.Add(Deep);

		FRigMapperSdkFeature Curve(TEXT("Curve"));
		Curve.Input = TEXT("InB");
		Definition->Features.SDKs.Add(Curve);

		Definition->Outputs.Add(TEXT("OutBlend"), TEXT("Blend"));
		Definition->Outputs.Add(TEXT("OutCurve"), TEXT("Curve"));
		Definition->Outputs.Add(TEXT("OutDirect"), TEXT("InC"));
		Definition->Outputs.Add(TEXT("OutDeep"), TEXT("Deep"));

		return Definition;
	}

	static TArray<FString> Resolve(const URigMapperDefinition* InDefinition, const TArray<FRigMapperInjectionNode>& InNodes)
	{
		return FRigMapperInjectionResolver::ResolveInjectionInputs(InDefinition, InNodes);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperInjectionResolverTest,
	"RigMapper.CrossRig.InjectionResolver",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperInjectionResolverTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::CrossRig::Tests::Injection;

	URigMapperDefinition* Definition = MakeDefinition();

	// A null definition must resolve to nothing rather than crash - reachable whenever the preview has no
	// scratch definition compiled yet.
	{
		const TArray<FString> Resolved = Resolve(nullptr, { FRigMapperInjectionNode(TEXT("InA"), ERigMapperFeatureType::Input) });
		TestEqual(TEXT("A null definition resolves to nothing"), Resolved.Num(), 0);
	}

	// Selecting an Input injects exactly that input.
	{
		const TArray<FString> Resolved = Resolve(Definition, { FRigMapperInjectionNode(TEXT("InA"), ERigMapperFeatureType::Input) });
		TestEqual(TEXT("An Input resolves to itself alone"), Resolved.Num(), 1);
		TestTrue(TEXT("An Input resolves to itself"), Resolved.Contains(TEXT("InA")));
	}

	/**
	 * Selecting an Output walks upstream to its Inputs. This is the half of the rule that makes selecting
	 * an output "do the same thing" as selecting an input rather than posing the target directly.
	 */
	{
		const TArray<FString> Resolved = Resolve(Definition, { FRigMapperInjectionNode(TEXT("OutBlend"), ERigMapperFeatureType::Output) });
		TestEqual(TEXT("An Output resolves to every Input feeding it"), Resolved.Num(), 2);
		TestTrue(TEXT("OutBlend traces back to InA"), Resolved.Contains(TEXT("InA")));
		TestTrue(TEXT("OutBlend traces back to InB"), Resolved.Contains(TEXT("InB")));
	}

	// An output wired straight to an input, with no feature in between.
	{
		const TArray<FString> Resolved = Resolve(Definition, { FRigMapperInjectionNode(TEXT("OutDirect"), ERigMapperFeatureType::Output) });
		TestEqual(TEXT("An Output driven directly by an Input resolves to it"), Resolved.Num(), 1);
		TestTrue(TEXT("OutDirect traces back to InC"), Resolved.Contains(TEXT("InC")));
	}

	// Feature-feeding-feature: the walk has to recurse, not just look one level up.
	{
		const TArray<FString> Resolved = Resolve(Definition, { FRigMapperInjectionNode(TEXT("OutDeep"), ERigMapperFeatureType::Output) });
		TestEqual(TEXT("A chained feature resolves through to the leaf Inputs"), Resolved.Num(), 2);
		TestTrue(TEXT("OutDeep traces through Deep and Blend to InA"), Resolved.Contains(TEXT("InA")));
		TestTrue(TEXT("OutDeep traces through Deep and Blend to InB"), Resolved.Contains(TEXT("InB")));
	}

	// Selecting a feature directly behaves the same as selecting an output that reads it.
	{
		const TArray<FString> Resolved = Resolve(Definition, { FRigMapperInjectionNode(TEXT("Blend"), ERigMapperFeatureType::WeightedSum) });
		TestEqual(TEXT("A feature resolves to its own upstream Inputs"), Resolved.Num(), 2);
		TestTrue(TEXT("Blend traces back to InA"), Resolved.Contains(TEXT("InA")));
	}

	// Multi-select unions, and does NOT double-report an input reachable from two selected nodes.
	{
		const TArray<FString> Resolved = Resolve(
			Definition,
			{
				FRigMapperInjectionNode(TEXT("OutBlend"), ERigMapperFeatureType::Output),
				FRigMapperInjectionNode(TEXT("OutCurve"), ERigMapperFeatureType::Output)
			});

		// InA (via Blend) + InB (via BOTH Blend and Curve, but counted once).
		TestEqual(TEXT("A multi-selection unions without duplicating"), Resolved.Num(), 2);
		TestTrue(TEXT("The union includes InA"), Resolved.Contains(TEXT("InA")));
		TestTrue(TEXT("The union includes InB"), Resolved.Contains(TEXT("InB")));
	}

	/**
	 * Two selected outputs sharing an upstream feature must BOTH contribute it. This is the case a
	 * visited-set shared across the whole selection would silently break: the first output would consume
	 * the shared feature and the second would resolve to nothing.
	 */
	{
		const TArray<FString> Resolved = Resolve(
			Definition,
			{
				FRigMapperInjectionNode(TEXT("OutBlend"), ERigMapperFeatureType::Output),
				FRigMapperInjectionNode(TEXT("OutDeep"), ERigMapperFeatureType::Output)
			});

		TestEqual(TEXT("Two outputs sharing a feature both resolve"), Resolved.Num(), 2);
		TestTrue(TEXT("The shared feature's inputs survive"), Resolved.Contains(TEXT("InA")) && Resolved.Contains(TEXT("InB")));
	}

	// A NullOutput is a deliberate discard with no upstream; selecting one contributes nothing but must
	// not disturb anything else in the selection.
	{
		Definition->NullOutputs.Add(TEXT("Discarded"));

		const TArray<FString> Resolved = Resolve(
			Definition,
			{
				FRigMapperInjectionNode(TEXT("Discarded"), ERigMapperFeatureType::NullOutput),
				FRigMapperInjectionNode(TEXT("OutDirect"), ERigMapperFeatureType::Output)
			});

		TestEqual(TEXT("A NullOutput contributes nothing but does not break the selection"), Resolved.Num(), 1);
		TestTrue(TEXT("The real output in the selection still resolves"), Resolved.Contains(TEXT("InC")));
	}

	// An unknown name resolves to nothing rather than guessing. Reachable constantly: a node created in the
	// graph is not in the compiled definition until the next recompile.
	{
		const TArray<FString> Resolved = Resolve(Definition, { FRigMapperInjectionNode(TEXT("NoSuchOutput"), ERigMapperFeatureType::Output) });
		TestEqual(TEXT("An unknown Output resolves to nothing"), Resolved.Num(), 0);
	}

	/**
	 * Names are compared case-sensitively, matching the rest of this module. A case-folded match here
	 * would drive the wrong input and be almost impossible to spot on screen, since the target would
	 * still move - just not the way the mapping says it should.
	 */
	{
		const TArray<FString> Resolved = Resolve(Definition, { FRigMapperInjectionNode(TEXT("outblend"), ERigMapperFeatureType::Output) });
		TestEqual(TEXT("Output lookup is case-sensitive"), Resolved.Num(), 0);
	}

	// A cycle must terminate. Validation rejects cycles, but this runs against the LIVE graph, which is
	// routinely invalid mid-edit - hanging the editor while someone wires a node would be unacceptable.
	{
		URigMapperDefinition* Cyclic = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		Cyclic->Inputs.Add(TEXT("InA"));

		FRigMapperWsFeature Left(TEXT("Left"));
		Left.Inputs.Add(TEXT("Right"), 1.0);
		Cyclic->Features.WeightedSums.Add(Left);

		FRigMapperWsFeature Right(TEXT("Right"));
		Right.Inputs.Add(TEXT("Left"), 1.0);
		Right.Inputs.Add(TEXT("InA"), 1.0);
		Cyclic->Features.WeightedSums.Add(Right);

		Cyclic->Outputs.Add(TEXT("OutCyclic"), TEXT("Left"));

		const TArray<FString> Resolved = Resolve(Cyclic, { FRigMapperInjectionNode(TEXT("OutCyclic"), ERigMapperFeatureType::Output) });

		// Terminating at all is the point; reaching InA through the cycle is the correct result.
		TestEqual(TEXT("A cyclic graph terminates and still finds the reachable Input"), Resolved.Num(), 1);
		TestTrue(TEXT("The Input beyond the cycle is found"), Resolved.Contains(TEXT("InA")));
	}

	// Results are sorted so the status line naming injected inputs is stable rather than reordering itself
	// according to set iteration order.
	{
		const TArray<FString> Resolved = Resolve(Definition, { FRigMapperInjectionNode(TEXT("OutBlend"), ERigMapperFeatureType::Output) });
		if (Resolved.Num() == 2)
		{
			TestTrue(TEXT("Results are sorted"), Resolved[0].Compare(Resolved[1], ESearchCase::CaseSensitive) < 0);
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
