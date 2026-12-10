// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslTestFixture.h"

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslLayoutTestScope
{

using namespace BlueprintDslTest;

namespace
{
	const TCHAR* const ChainDsl = TEXT(
		"(event Chain\n"
		"\t(KismetSystemLibrary.PrintString \"one\")\n"
		"\t(KismetSystemLibrary.PrintString \"two\")\n"
		"\t(KismetSystemLibrary.PrintString \"three\"))\n");
	const TCHAR* const LayoutFirstSecondDsl = TEXT(
		"(event First\n"
		"\t(KismetSystemLibrary.PrintString \"alpha\"))\n"
		"\n"
		"(event Second\n"
		"\t(KismetSystemLibrary.PrintString \"beta\"))\n");
}

// Layout invariants; estimated node sizes make exact pixel assertions inappropriate.
BEGIN_DEFINE_SPEC(FBlueprintDslLayoutSpec, "GraphDsl.Blueprint.Layout", BlueprintDslTest::SpecFlags)
	FTempBlueprints Temp;

	UBlueprint* Make(const TCHAR* Name) { return Temp.Make(TEXT("GraphDslLayout"), Name); }

	// A write whose layout pass ran; the canonical text comes back for rewrites and order checks.
	FString Write(UBlueprint* Blueprint, const FString& Dsl)
	{
		TValueOrError<UE::GraphDsl::FGraphDslResult, UE::GraphDsl::FGraphDslError> Result = WriteDoc(*Blueprint, Dsl);
		if (!TestTrue(TEXT("the write succeeded"), Result.HasValue()))
		{
			return FString();
		}
		TestFalse(TEXT("the layout pass ran"), Result.GetValue().Warnings.ContainsByPredicate(
			[](const FString& Warning) { return Warning.Contains(TEXT("auto-layout skipped")); }));
		return Result.GetValue().Dsl.IsEmpty() ? Dsl : Result.GetValue().Dsl;
	}
END_DEFINE_SPEC(FBlueprintDslLayoutSpec)

void FBlueprintDslLayoutSpec::Define()
{
	AfterEach([this]()
	{
		Temp.Release();
	});

	It(TEXT("is deterministic across twin assets and rewrites"), [this]()
	{
		UBlueprint* A = Make(TEXT("A"));
		UBlueprint* B = Make(TEXT("B"));
		const FString Written = Write(A, ChainDsl);
		const TArray<FIntPoint> First = Positions(*A);
		Write(B, ChainDsl);
		TestEqual(TEXT("twin"), Positions(*B), First);
		Write(A, Written);
		TestEqual(TEXT("rewrite"), Positions(*A), First);
	});

	It(TEXT("holds an exec chain on one row, left to right"), [this]()
	{
		UBlueprint* A = Make(TEXT("A"));
		Write(A, ChainDsl);
		TArray<FIntPoint> Points;
		for (const TCHAR* Marker : { TEXT("one"), TEXT("two"), TEXT("three") })
		{
			UEdGraphNode* Node = PrintOf(*A, Marker);
			if (TestNotNull(Marker, Node))
			{
				Points.Add(PosOf(Node));
			}
		}
		for (int32 Index = 1; Index < Points.Num(); ++Index)
		{
			TestEqual(TEXT("one row"), Points[Index].Y, Points[0].Y);
			TestTrue(TEXT("left to right in distinct columns"), Points[Index].X > Points[Index - 1].X);
		}
	});

	// Bands stack in text order because serialization orders entries by vertical position.
	It(TEXT("bands entries in text order"), [this]()
	{
		UBlueprint* A = Make(TEXT("A"));
		const FString Written = Write(A, LayoutFirstSecondDsl);
		UEdGraphNode* First = EventOf(*A, TEXT("First"));
		UEdGraphNode* Second = EventOf(*A, TEXT("Second"));
		UEdGraphNode* Alpha = PrintOf(*A, TEXT("alpha"));
		if (!TestNotNull(TEXT("First"), First) || !TestNotNull(TEXT("Second"), Second) || !TestNotNull(TEXT("alpha"), Alpha))
		{
			return;
		}
		TestTrue(TEXT("bands stack"), PosOf(First).Y < PosOf(Second).Y);
		TestTrue(TEXT("statement stays in its band"), PosOf(Alpha).Y < PosOf(Second).Y);
		TestTrue(TEXT("text order"), Written.Find(TEXT("First")) < Written.Find(TEXT("Second")));
	});

	It(TEXT("pins an authored :!pos through the layout"), [this]()
	{
		UBlueprint* A = Make(TEXT("A"));
		Write(A, TEXT(
			"(event Pinned\n"
			"\t(bind pa (self.K2_GetActorLocation))\n"
			"\t(bind sum (+ pa pa :!pos [3000 900]))\n"
			"\t(self.K2_SetActorLocation sum)\n"
			"\t(self.K2_SetActorLocation sum))\n"));
		TestEqual(TEXT("one node at the authored position"),
			Nodes(*A).FilterByPredicate([](UEdGraphNode* Node) { return PosOf(Node) == FIntPoint(3000, 900); }).Num(), 1);
	});

	/** The Write guidance tells agents what moves: a write scoped to one entry moves nothing outside that entry, while a write
	 *  without an entry scope can lay out the whole graph again. Each starts from First and Second at known positions. */
	Describe(TEXT("what a write moves"), [this]()
	{
		auto PlaceIslands = [this](UBlueprint* A)
		{
			Write(A, LayoutFirstSecondDsl);
			UEdGraphNode* Second = EventOf(*A, TEXT("Second"));
			UEdGraphNode* Beta = PrintOf(*A, TEXT("beta"));
			if (!TestNotNull(TEXT("Second"), Second) || !TestNotNull(TEXT("beta"), Beta))
			{
				return false;
			}
			Second->NodePosX = 4000;
			Second->NodePosY = 3000;
			Beta->NodePosX = 4400;
			Beta->NodePosY = 3000;
			return true;
		};
		const TCHAR* const FirstWithGamma = TEXT(
			"(event First\n"
			"\t(KismetSystemLibrary.PrintString \"alpha\")\n"
			"\t(KismetSystemLibrary.PrintString \"gamma\"))\n");

		for (const bool bReadFirst : { true, false })
		{
			It(FString::Printf(TEXT("moves no node outside the entry on a scoped write%s"), bReadFirst ? TEXT(" after a read") : TEXT("")),
				[this, PlaceIslands, FirstWithGamma, bReadFirst]()
			{
				UBlueprint* A = Make(TEXT("A"));
				if (!PlaceIslands(A))
				{
					return;
				}
				const FString Scope = TEXT("EventGraph/First");
				if (bReadFirst)
				{
					const TValueOrError<UE::GraphDsl::FGraphDslResult, UE::GraphDsl::FGraphDslError> Read = UE::GraphDsl::FGraphDslService::Get().Read(
						UE::GraphDsl::BlueprintDsl::FBlueprintDslDomain::Get(), A->GetPathName(), Scope, /*bIncludePositions*/ false);
					TestTrue(TEXT("the read succeeded"), Read.HasValue());
				}
				const TValueOrError<UE::GraphDsl::FGraphDslResult, UE::GraphDsl::FGraphDslError> Result = WriteDoc(*A, FirstWithGamma, Scope);
				if (!TestTrue(FString::Printf(TEXT("the write succeeded (%s)"), Result.HasError() ? *Result.GetError().FormatForModel() : TEXT("")), Result.HasValue()))
				{
					return;
				}
				UEdGraphNode* Second = EventOf(*A, TEXT("Second"));
				UEdGraphNode* Beta = PrintOf(*A, TEXT("beta"));
				TestNotNull(TEXT("the new statement was written"), PrintOf(*A, TEXT("gamma")));
				TestTrue(TEXT("the other entry keeps its position"), Second && PosOf(Second) == FIntPoint(4000, 3000));
				TestTrue(TEXT("the other entry's statement keeps its position"), Beta && PosOf(Beta) == FIntPoint(4400, 3000));
			});
		}

		It(TEXT("lays out the other entries again on a write without an entry scope"), [this, PlaceIslands, FirstWithGamma]()
		{
			UBlueprint* A = Make(TEXT("A"));
			if (!PlaceIslands(A))
			{
				return;
			}
			Write(A, FirstWithGamma);
			UEdGraphNode* Second = EventOf(*A, TEXT("Second"));
			UEdGraphNode* Beta = PrintOf(*A, TEXT("beta"));
			if (!TestNotNull(TEXT("Second after"), Second) || !TestNotNull(TEXT("beta after"), Beta))
			{
				return;
			}
			TestNotEqual(TEXT("the untouched event is laid out again"), PosOf(Second), FIntPoint(4000, 3000));
			TestNotEqual(TEXT("the untouched statement is laid out again"), PosOf(Beta), FIntPoint(4400, 3000));
		});
	});

	It(TEXT("wraps a comment box around its members after layout"), [this]()
	{
		UBlueprint* A = Make(TEXT("A"));
		const FString Written = Write(A, TEXT(
			"(event Boxed\n"
			"\t; the box\n"
			"\t(KismetSystemLibrary.PrintString \"inside1\")\n"
			"\t(KismetSystemLibrary.PrintString \"inside2\"))\n"));
		TestTrue(TEXT("box text"), Written.Contains(TEXT("; the box")));
		const TArray<UEdGraphNode_Comment*> Found = Boxes(*A);
		if (!TestEqual(TEXT("one box"), Found.Num(), 1))
		{
			return;
		}
		const UEdGraphNode_Comment* Box = Found[0];
		for (const TCHAR* Marker : { TEXT("inside1"), TEXT("inside2") })
		{
			UEdGraphNode* Node = PrintOf(*A, Marker);
			if (!TestNotNull(Marker, Node))
			{
				continue;
			}
			TestTrue(FString::Printf(TEXT("%s is a member"), Marker), Box->GetNodesUnderComment().Contains(Node));
			const FIntPoint Pos = PosOf(Node);
			TestTrue(FString::Printf(TEXT("%s inside the rect"), Marker),
				Box->NodePosX <= Pos.X && Pos.X <= Box->NodePosX + Box->NodeWidth && Box->NodePosY <= Pos.Y && Pos.Y <= Box->NodePosY + Box->NodeHeight);
		}
	});
}
} // namespace BlueprintDslLayoutTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
