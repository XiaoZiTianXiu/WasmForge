// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimBlueprintDslTestKit.h"

#include "AnimBlueprintDslToolset.h"
#include "GraphDsl/GraphDslDocs.h"
#include "Misc/AutomationTest.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

namespace AnimBlueprintDslToolsetTestScope
{
	using namespace AnimBlueprintDslTestKit;

	constexpr EAutomationTestFlags SpecFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// Nodes the text places itself, so their positions can be compared.
	constexpr const TCHAR* PositionedDoc = TEXT(
		"(animgraph `AnimGraph`\n"
		"\t(bind A (`IdentityPose` :!pos [10 20]))\n"
		"\t(bind B (`IdentityPose` :!pos [10 220]))\n"
		"\t(bind Blend (`TwoWayBlend` :`A` A :`B` B :`Alpha` 0.5 :!pos [300 120]))\n"
		"\t(bind Root_0 (`Root` :`Result` Blend :!pos [600 120])))\n");

	// The position of a node as "x,y", or "none" when the bind names no node.
	FString PositionOf(UAnimBlueprint* Blueprint, const TCHAR* Bind)
	{
		const UAnimGraphNode_Base* Node = FindAnimNode(Blueprint, Bind);
		return Node != nullptr ? FString::Printf(TEXT("%d,%d"), Node->NodePosX, Node->NodePosY) : FString(TEXT("none"));
	}
}

BEGIN_DEFINE_SPEC(FAnimBlueprintDslToolsetSpec, "GraphDsl.AnimBlueprint.Toolset", AnimBlueprintDslToolsetTestScope::SpecFlags)
	TUniquePtr<AnimBlueprintDslTestKit::FAnimBlueprintFixture> Fixture;
END_DEFINE_SPEC(FAnimBlueprintDslToolsetSpec)

void FAnimBlueprintDslToolsetSpec::Define()
{
	using namespace AnimBlueprintDslToolsetTestScope;

	BeforeEach([this]()
	{
		Fixture = MakeUnique<FAnimBlueprintFixture>(UniquePackageName(TEXT("AnimBlueprintDslToolsetTest")));
	});
	AfterEach([this]()
	{
		Fixture.Reset();
	});

	It("registers the toolset class when the module starts", [this]()
	{
		TestTrue(TEXT("the toolset class is registered"), UToolsetRegistry::IsToolsetClassRegistered(UAnimBlueprintDslToolset::StaticClass()));
	});

	It("declares the access mode of every tool, so a read is not scheduled as a write", [this]()
	{
		const TPair<FName, const TCHAR*> Modes[] = {
			{ GET_FUNCTION_NAME_CHECKED(UAnimBlueprintDslToolset, Read), TEXT("Read") },
			{ GET_FUNCTION_NAME_CHECKED(UAnimBlueprintDslToolset, Docs), TEXT("Read") },
			{ GET_FUNCTION_NAME_CHECKED(UAnimBlueprintDslToolset, Schema), TEXT("Read") },
			{ GET_FUNCTION_NAME_CHECKED(UAnimBlueprintDslToolset, Write), TEXT("Write") },
			{ GET_FUNCTION_NAME_CHECKED(UAnimBlueprintDslToolset, Edit), TEXT("Write") },
		};
		for (const TPair<FName, const TCHAR*>& Mode : Modes)
		{
			const UFunction* Function = UAnimBlueprintDslToolset::StaticClass()->FindFunctionByName(Mode.Key);
			TestNotNull(*FString::Printf(TEXT("%s is a function of the toolset"), *Mode.Key.ToString()), Function);
			if (Function != nullptr)
			{
				TestEqual(*FString::Printf(TEXT("%s declares its access mode"), *Mode.Key.ToString()), Function->GetMetaData(TEXT("AIAccessMode")), FString(Mode.Value));
			}
		}
	});

	It("documents every head of the vocabulary after the common grammar", [this]()
	{
		const FString Docs = UAnimBlueprintDslToolset::Docs();
		TestTrue(TEXT("the docs start with the common grammar"), Docs.StartsWith(GetCommonGrammarDocs()));
		TestTrue(TEXT("and hold the dialect reference"), Docs.Contains(DialectDocsFor(Domain())));
		const TArray<FString>& Vocabulary = Domain().GetInfo().Vocabulary;
		TestTrue(TEXT("the vocabulary is not empty"), Vocabulary.Num() > 0);
		for (const FString& Head : Vocabulary)
		{
			TestTrue(*FString::Printf(TEXT("the docs show a (%s ...) form"), *Head), Docs.Contains(FString::Printf(TEXT("(%s "), *Head), ESearchCase::CaseSensitive));
		}
	});

	It("reads through the service and returns the revision Edit needs", [this]()
	{
		if (!WriteOk(*this, Fixture->Path, LocomotionDoc))
		{
			return;
		}
		const FGraphDslReadResult Read = UAnimBlueprintDslToolset::Read(Fixture->Path, FString(), false);
		const TValueOrError<FGraphDslResult, FGraphDslError> Direct = FGraphDslService::Get().Read(Domain(), Fixture->Path, FString(), false);
		if (!TestFalse(TEXT("the service read succeeds"), Direct.HasError()))
		{
			return;
		}
		TestEqual(TEXT("the toolset returns the text the service reads"), Read.Dsl, Direct.GetValue().Dsl);
		TestFalse(TEXT("the revision is not empty"), Read.Revision.IsEmpty());
		TestEqual(TEXT("and is the service's revision"), Read.Revision, Direct.GetValue().Revision);

		const FGraphDslReadResult Scoped = UAnimBlueprintDslToolset::Read(Fixture->Path, TEXT("Locomotion"), false);
		TestTrue(TEXT("a scope reads one entry"), Scoped.Dsl.StartsWith(TEXT("(statemachine `Locomotion`")));
		TestFalse(TEXT("and leaves the other entry out"), Scoped.Dsl.Contains(TEXT("(animgraph ")));
	});

	It("writes through the service and leaves out the canonical text when it matches the input", [this]()
	{
		const FGraphDslWriteResult First = UAnimBlueprintDslToolset::Write(Fixture->Path, LocomotionDoc, FString());
		TestFalse(TEXT("the first write returns a revision"), First.Revision.IsEmpty());
		const FString Canonical = First.bDslOmitted ? FString(LocomotionDoc) : First.Dsl;
		if (!TestFalse(TEXT("the canonical text is known"), Canonical.IsEmpty()))
		{
			return;
		}
		TestEqual(TEXT("the asset reads as the canonical text"), RaisedText(*this, Fixture->Path), Canonical);

		// Canonical input is omitted from the result; the revision is still returned.
		const FGraphDslWriteResult Same = UAnimBlueprintDslToolset::Write(Fixture->Path, Canonical, FString());
		TestTrue(TEXT("the text is omitted when it matches the input"), Same.bDslOmitted);
		TestTrue(TEXT("and the result holds no text"), Same.Dsl.IsEmpty());
		TestEqual(TEXT("the revision is the one a read gives"), Same.Revision, UAnimBlueprintDslToolset::Read(Fixture->Path, FString(), false).Revision);

		// Input that is not canonical comes back in canonical form.
		const FGraphDslWriteResult Padded = UAnimBlueprintDslToolset::Write(Fixture->Path, Canonical + TEXT("\n\n"), FString());
		TestFalse(TEXT("the text is not omitted when it differs from the input"), Padded.bDslOmitted);
		TestEqual(TEXT("and is the canonical text"), Padded.Dsl, Canonical);
	});

	It("edits through the service with the revision a read gave", [this]()
	{
		if (!WriteOk(*this, Fixture->Path, LocomotionDoc))
		{
			return;
		}
		const FGraphDslReadResult Read = UAnimBlueprintDslToolset::Read(Fixture->Path, FString(), false);
		FGraphDslTextReplacement Replacement;
		Replacement.OldString = TEXT("5.0");
		Replacement.NewString = TEXT("7.5");
		const FGraphDslWriteResult Edited = UAnimBlueprintDslToolset::Edit(Fixture->Path, { Replacement }, Read.Revision, FString());
		TestFalse(TEXT("the edit returns a revision"), Edited.Revision.IsEmpty());
		TestTrue(TEXT("the text is omitted because it is the text the edit patched"), Edited.bDslOmitted);
		const FString After = RaisedText(*this, Fixture->Path);
		TestTrue(TEXT("the threshold changed"), After.Contains(TEXT("(> (`self.Speed`) 7.5)")));
		TestEqual(TEXT("the edit revision is the one a read now gives"), Edited.Revision, UAnimBlueprintDslToolset::Read(Fixture->Path, FString(), false).Revision);
	});

	It("describes a node type through the service", [this]()
	{
		const FString Schema = UAnimBlueprintDslToolset::Schema(Fixture->Path, TEXT("TwoWayBlend"));
		const TValueOrError<FString, FGraphDslError> Direct = FGraphDslService::Get().NodeSchema(Domain(), Fixture->Path, TEXT("TwoWayBlend"));
		if (TestFalse(TEXT("the service describes the node"), Direct.HasError()))
		{
			TestFalse(TEXT("the schema is not empty"), Schema.IsEmpty());
			TestEqual(TEXT("the toolset returns the service's schema"), Schema, Direct.GetValue());
		}
	});

	It("writes node positions and reads them back only when they are asked for", [this]()
	{
		if (!WriteOk(*this, Fixture->Path, PositionedDoc))
		{
			return;
		}
		TestEqual(TEXT("node A is where the text put it"), PositionOf(Fixture->Asset, TEXT("A")), FString(TEXT("10,20")));
		TestEqual(TEXT("the blend is where the text put it"), PositionOf(Fixture->Asset, TEXT("Blend")), FString(TEXT("300,120")));

		TestFalse(TEXT("positions are left out by default"), RaisedText(*this, Fixture->Path).Contains(TEXT(":!pos")));
		const FString WithPositions = RaisedText(*this, Fixture->Path, FString(), true);
		TestTrue(TEXT("a position of A is read when asked for"), WithPositions.Contains(TEXT(":!pos [10 20]")));
		TestTrue(TEXT("and a position of the blend"), WithPositions.Contains(TEXT(":!pos [300 120]")));
		TestEqual(TEXT("the toolset gives the same text"), UAnimBlueprintDslToolset::Read(Fixture->Path, FString(), true).Dsl, WithPositions);

		// The text with positions writes back and leaves every node where it was.
		if (WriteOk(*this, Fixture->Path, WithPositions))
		{
			TestEqual(TEXT("the positions read the same"), RaisedText(*this, Fixture->Path, FString(), true), WithPositions);
			TestEqual(TEXT("node A did not move"), PositionOf(Fixture->Asset, TEXT("A")), FString(TEXT("10,20")));
			TestEqual(TEXT("the root did not move"), PositionOf(Fixture->Asset, TEXT("Root_0")), FString(TEXT("600,120")));
		}

		// A position in the text moves its node.
		if (WriteOk(*this, Fixture->Path, WithPositions.Replace(TEXT(":!pos [300 120]"), TEXT(":!pos [320 140]"))))
		{
			TestEqual(TEXT("the blend moved"), PositionOf(Fixture->Asset, TEXT("Blend")), FString(TEXT("320,140")));
			TestEqual(TEXT("and the others stayed"), PositionOf(Fixture->Asset, TEXT("A")), FString(TEXT("10,20")));
		}
	});

	It("finds the animation getter references through the node reference lookup", [this]()
	{
		FMachineFixture Machine(UniquePackageName(TEXT("AnimBlueprintDslGetterTest")));
		const FString Getter = FString::Printf(TEXT("(`AnimGetter|GetInstanceCurrentStateElapsedTime@%s`)"), *Machine.MachineName());
		const FString Base = RaisedText(*this, Machine.Path);
		const FString WithGetter = Base.Replace(TEXT("(rule false)"), *FString::Printf(TEXT("(rule (> %s 1.0))"), *Getter));
		TestFalse(TEXT("the rule text differs"), WithGetter == Base);
		if (!WriteOk(*this, Machine.Path, WithGetter))
		{
			return;
		}
		const FString After = RaisedText(*this, Machine.Path);
		TestTrue(TEXT("the getter reads back under the reference that made it"), After.Contains(FString::Printf(TEXT("(rule (> %s 1.0))"), *Getter)));
		TestFalse(TEXT("and is not an opaque marker"), After.Contains(TEXT("(opaque")));
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
