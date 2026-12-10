// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslDomain.h"
#include "BlueprintDslTestFixture.h"

#include "EdGraphSchema_K2.h"
#include "GameFramework/Pawn.h"
#include "GraphDsl/GraphDslService.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "UObject/UObjectIterator.h"
#include "WidgetBlueprint.h"

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslRollbackTestScope
{

using namespace UE::GraphDsl;

/** Writes that fail and roll back. Each must leave the editor as it found it: no ensure during the undo, no
 *  Blueprint left queued or mid-compile, and the next write on another Blueprint succeeds. */
BEGIN_DEFINE_SPEC(FBlueprintDslRollbackSpec, "GraphDsl.Blueprint.Rollback", BlueprintDslTest::SpecFlags)
	BlueprintDslTest::FTempBlueprints Temp;

	UBlueprint* Make(const TCHAR* Name)
	{
		return Temp.Make(TEXT("GraphDslRollback"), Name);
	}

	UWidgetBlueprint* MakeWidget(const TCHAR* Name)
	{
		Temp.Assets.Add(MakeUnique<TestKit::TGraphDslAssetFixture<UBlueprint>>(
			*FString::Printf(TEXT("/Temp/GraphDslRollback_%s"), Name), Name,
			[this](UPackage* Package, const TCHAR* AssetName) { return Temp.Fixtures.MakeWidget(Package, AssetName); }));
		UWidgetBlueprint* Blueprint = CastChecked<UWidgetBlueprint>(Temp.Assets.Last()->Asset);
		BlueprintDslTest::ClearEventGraphs(*Blueprint);
		return Blueprint;
	}

	FString ReadOk(UBlueprint& Blueprint)
	{
		const TValueOrError<FGraphDslResult, FGraphDslError> Result = FGraphDslService::Get().Read(
			BlueprintDsl::FBlueprintDslDomain::Get(), Blueprint.GetPathName(), BlueprintDslTest::GraphScope(), /*bIncludePositions*/ false);
		TestFalse(TEXT("the read succeeds"), Result.HasError());
		return Result.HasError() ? FString() : Result.GetValue().Dsl;
	}

	// Writes Doc, which must fail, and checks that the failure rolled the Blueprint back to its prior text.
	void ExpectRolledBack(UBlueprint& Blueprint, const TCHAR* Doc, const TCHAR* ExpectedPiece)
	{
		const FString Before = ReadOk(Blueprint);
		const TValueOrError<FGraphDslResult, FGraphDslError> Result = BlueprintDslTest::WriteDoc(Blueprint, Doc);
		if (!TestTrue(TEXT("the write fails"), Result.HasError()))
		{
			return;
		}
		const FString Message = Result.GetError().FormatForModel();
		TestTrue(FString::Printf(TEXT("the failure says \"%s\" (got: %s)"), ExpectedPiece, *Message), Message.Contains(ExpectedPiece));
		TestEqual(TEXT("the rollback restored the graph"), ReadOk(Blueprint), Before);
		ExpectNoBlueprintMidCompile();
	}

	// A Blueprint left queued or flagged mid-compile breaks the next compile in the session.
	void ExpectNoBlueprintMidCompile()
	{
		for (TObjectIterator<UBlueprint> It; It; ++It)
		{
			TestFalse(FString::Printf(TEXT("%s is not left queued for compilation"), *It->GetPathName()), It->bQueuedForCompilation);
			TestFalse(FString::Printf(TEXT("%s is not left being compiled"), *It->GetPathName()), It->bBeingCompiled);
		}
	}

	// The session still works: a write and compile on another Blueprint succeed.
	void ExpectNextWriteSucceeds()
	{
		UBlueprint* Next = Make(TEXT("Next"));
		const TValueOrError<FGraphDslResult, FGraphDslError> Result = BlueprintDslTest::WriteDoc(*Next, TEXT(
			"(event Probe\n"
			"\t(KismetSystemLibrary.PrintString \"after\"))\n"));
		TestFalse(FString::Printf(TEXT("a later write succeeds (got: %s)"),
			Result.HasError() ? *Result.GetError().FormatForModel() : TEXT("")), Result.HasError());
		TestTrue(TEXT("the later Blueprint compiles"), Next->Status != BS_Error);
	}
END_DEFINE_SPEC(FBlueprintDslRollbackSpec)

void FBlueprintDslRollbackSpec::Define()
{
	AfterEach([this]()
	{
		Temp.Release();
	});

	It(TEXT("RefusedConnect"), [this]()
	{
		UBlueprint* Blueprint = Make(TEXT("RefusedConnect"));
		FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("MyPawn"),
			FEdGraphPinType(UEdGraphSchema_K2::PC_Object, NAME_None, APawn::StaticClass(), EPinContainerType::None, false, FEdGraphTerminalType()));
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
		// GetOwner returns an Actor, which the Pawn variable cannot take without a cast.
		ExpectRolledBack(*Blueprint, TEXT(
			"(event Probe\n"
			"\t(set self.MyPawn (self.GetOwner)))\n"), TEXT("cast"));
		ExpectNextWriteSucceeds();
	});

	It(TEXT("FailedCompile"), [this]()
	{
		// The checked messages are the compiler's English text.
		BlueprintDslTest::FScopedEnglishMessages English;
		UWidgetBlueprint* Blueprint = MakeWidget(TEXT("FailedCompile"));
		BlueprintDslTest::AddWidgetAnimation(*Blueprint, TEXT("FadeIn"));
		// The animation event cannot be bound to a delegate, which only the compile reports, and logs as an error.
		AddExpectedError(TEXT("is not bindable"), EAutomationExpectedErrorFlags::Contains, 0);
		ExpectRolledBack(*Blueprint, TEXT(
			"(event Probe\n"
			"\t(self.BindToAnimationStarted (self.FadeIn) (delegate `WidgetAnimation|FadeIn|Started`)))\n"
			"\n"
			"(event `WidgetAnimation|FadeIn|Started`)\n"), TEXT("not bindable"));
		ExpectNextWriteSucceeds();
	});
}

} // namespace BlueprintDslRollbackTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
