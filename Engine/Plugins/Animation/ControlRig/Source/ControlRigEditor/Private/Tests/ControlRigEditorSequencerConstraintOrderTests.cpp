// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigSequencerEditorLibrary.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/SkeletalMeshActor.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Tests/ControlRigEditorSequencerTestUtilities.h"
#include "Transform/TransformConstraint.h"
#include "UObject/Package.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerConstraintOrderTest, "AI.ControlRigEditorSequencer.ConstraintOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerConstraintOrderTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open"), Fixture.IsValid()))
	{
		return false;
	}
	FBoundSkeletalCube First(Fixture, FTransform(FVector(100.0, 0.0, 0.0)));
	FBoundSkeletalCube Second(Fixture, FTransform(FVector(0.0, 100.0, 0.0)));
	FBoundSkeletalCube Third(Fixture, FTransform(FVector(100.0, 100.0, 0.0)));
	if (!TestTrue(TEXT("Three more actors are bound in the sequence"), First.IsValid() && Second.IsValid() && Third.IsValid()))
	{
		return false;
	}
	UWorld* World = Fixture.World;
	AActor* Parent = Fixture.Actor.Get();
	UTickableConstraint* FirstConstraint = nullptr;
	UTickableConstraint* SecondConstraint = nullptr;
	UTickableConstraint* ThirdConstraint = nullptr;
	ON_SCOPE_EXIT
	{
		for (UTickableConstraint* Constraint : { FirstConstraint, SecondConstraint, ThirdConstraint })
		{
			if (Constraint)
			{
				UControlRigSequencerEditorLibrary::RemoveConstraint(World, Constraint, false);
			}
		}
	};
	TArray<FString> Errors = CaptureScriptErrors([World, Parent, &First, &Second, &Third, &FirstConstraint, &SecondConstraint, &ThirdConstraint]()
	{
		FirstConstraint = UControlRigSequencerEditorLibrary::AddConstraintBetween(World, ETransformConstraintType::Translation, First.Actor.Get(), NAME_None, Parent, NAME_None, true);
		SecondConstraint = UControlRigSequencerEditorLibrary::AddConstraintBetween(World, ETransformConstraintType::Translation, Second.Actor.Get(), NAME_None, Parent, NAME_None, true);
		ThirdConstraint = UControlRigSequencerEditorLibrary::AddConstraintBetween(World, ETransformConstraintType::Translation, Third.Actor.Get(), NAME_None, Parent, NAME_None, true);
	});
	if (!TestTrue(TEXT("All three actors are constrained to the fixture actor"), Errors.IsEmpty() && FirstConstraint && SecondConstraint && ThirdConstraint))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
		return false;
	}

	auto IndexOf = [World](const UTickableConstraint* InConstraint)
	{
		return UControlRigSequencerEditorLibrary::GetConstraintEvaluationOrder(World).IndexOfByKey(InConstraint);
	};
	const int32 FirstIndex = IndexOf(FirstConstraint);
	const int32 SecondIndex = IndexOf(SecondConstraint);
	if (!TestTrue(TEXT("Both constraints are in the evaluation order"), FirstIndex != INDEX_NONE && SecondIndex != INDEX_NONE))
	{
		return false;
	}
	UTickableConstraint* Earlier = FirstIndex < SecondIndex ? FirstConstraint : SecondConstraint;
	UTickableConstraint* Later = FirstIndex < SecondIndex ? SecondConstraint : FirstConstraint;
	const int32 EarlierIndex = FMath::Min(FirstIndex, SecondIndex);
	Errors = CaptureScriptErrors([World, Later, EarlierIndex]()
	{
		UControlRigSequencerEditorLibrary::MoveConstraintToIndex(World, Later, EarlierIndex);
	});
	if (!TestTrue(TEXT("Moving the later constraint before the earlier one raises nothing"), Errors.IsEmpty()))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	TestEqual(TEXT("The moved constraint is at the index"), IndexOf(Later), EarlierIndex);
	TestTrue(TEXT("The other constraint now evaluates after it"), IndexOf(Earlier) > IndexOf(Later));

	const int32 NumConstraints = UControlRigSequencerEditorLibrary::GetConstraintEvaluationOrder(World).Num();
	Errors = CaptureScriptErrors([World, Later, NumConstraints]()
	{
		UControlRigSequencerEditorLibrary::MoveConstraintToIndex(World, Later, NumConstraints);
	});
	TestTrue(TEXT("An index past the evaluation order raises"), IsSingleError(Errors, TEXT("is outside the evaluation order")));
	Errors = CaptureScriptErrors([World]()
	{
		UControlRigSequencerEditorLibrary::MoveConstraintToIndex(World, nullptr, 0);
	});
	TestTrue(TEXT("A null constraint raises"), IsSingleError(Errors, TEXT("The constraint is null")));
	UTickableConstraint* NotInWorld = NewObject<UTickableTranslationConstraint>(GetTransientPackage());
	Errors = CaptureScriptErrors([World, NotInWorld]()
	{
		UControlRigSequencerEditorLibrary::MoveConstraintToIndex(World, NotInWorld, 0);
	});
	TestTrue(TEXT("A constraint that is not in the world raises"), IsSingleError(Errors, TEXT("is not in the world")));
	Errors = CaptureScriptErrors([]()
	{
		UControlRigSequencerEditorLibrary::GetConstraintEvaluationOrder(nullptr);
	});
	TestTrue(TEXT("A null world raises"), IsSingleError(Errors, TEXT("The world is null")));
	Errors = CaptureScriptErrors([Later]()
	{
		UControlRigSequencerEditorLibrary::MoveConstraintToIndex(nullptr, Later, 0);
	});
	TestTrue(TEXT("Moving in a null world raises"), IsSingleError(Errors, TEXT("The world is null")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
