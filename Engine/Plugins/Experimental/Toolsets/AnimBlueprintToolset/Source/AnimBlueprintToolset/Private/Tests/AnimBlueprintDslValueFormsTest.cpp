// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimBlueprintDslTestKit.h"

#include "AnimGraphNode_Base.h"
#include "AnimGraphNode_BlendListByBool.h"
#include "AnimGraphNode_ModifyCurve.h"
#include "Animation/AnimBlueprint.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "GraphDsl/GraphDslService.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"

namespace AnimBlueprintDslValueFormsTestScope
{
	using namespace AnimBlueprintDslTestKit;

	constexpr EAutomationTestFlags SpecFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	UAnimGraphNode_Base* FindNodeOfClass(UAnimBlueprint* Blueprint, const UClass* NodeClass)
	{
		const TArray<FEntry> Entries = CollectEntries(Blueprint);
		const FEntry* Entry = FindEntry(Entries, TEXT("AnimGraph"));
		if (Entry == nullptr)
		{
			return nullptr;
		}
		for (UEdGraphNode* Node : Entry->Graph->Nodes)
		{
			if (Node->GetClass() == NodeClass)
			{
				return Cast<UAnimGraphNode_Base>(Node);
			}
		}
		return nullptr;
	}

	int32 CountExpressionNodes(UAnimBlueprint* Blueprint)
	{
		const TArray<FEntry> Entries = CollectEntries(Blueprint);
		const FEntry* Entry = FindEntry(Entries, TEXT("AnimGraph"));
		if (Entry == nullptr)
		{
			return 0;
		}
		int32 Count = 0;
		for (const UEdGraphNode* Node : Entry->Graph->Nodes)
		{
			Count += Node->IsA<UAnimGraphNode_Base>() ? 0 : 1;
		}
		return Count;
	}

	// Two blend nodes read two outputs of one bind.
	constexpr const TCHAR* TwoPinDoc = TEXT("(animgraph `AnimGraph`\n")
		TEXT("\t(bind ((`bHidden` _hidden) (`bCanBeDamaged` _damageable)) (defaults `Actor`))\n")
		TEXT("\t(bind A (`IdentityPose`))\n")
		TEXT("\t(bind B (`IdentityPose`))\n")
		TEXT("\t(bind C (`IdentityPose`))\n")
		TEXT("\t(bind First (`BlendListByBool` :`BlendPose_0` A :`BlendPose_1` B :`bActiveValue` _hidden))\n")
		TEXT("\t(bind Second (`BlendListByBool` :`BlendPose_0` First :`BlendPose_1` C :`bActiveValue` _damageable))\n")
		TEXT("\t(bind Root_0 (`Root` :`Result` Second)))\n");

	// The read text with the source of its second :`bActiveValue` replaced, or the first source when Replacement is null.
	// Returns an empty string unless the text holds exactly two. Sources are read as bare symbols.
	FString ReplaceSecondActiveSource(const FString& Text, const FString* Replacement)
	{
		const FString Key = TEXT(":`bActiveValue` ");
		TArray<TPair<int32, int32>> Sources;
		for (int32 From = Text.Find(Key); From != INDEX_NONE; From = Text.Find(Key, ESearchCase::CaseSensitive, ESearchDir::FromStart, From + Key.Len()))
		{
			const int32 Start = From + Key.Len();
			int32 End = Start;
			while (End < Text.Len() && Text[End] != TEXT(' ') && Text[End] != TEXT(')') && Text[End] != TEXT('\n'))
			{
				++End;
			}
			Sources.Emplace(Start, End);
		}
		if (Sources.Num() != 2)
		{
			return FString();
		}
		const FString NewSource = Replacement != nullptr ? *Replacement : Text.Mid(Sources[0].Key, Sources[0].Value - Sources[0].Key);
		return Text.Left(Sources[1].Key) + NewSource + Text.Mid(Sources[1].Value);
	}

	// The source pins of the bActiveValue pins that are linked.
	TArray<const UEdGraphPin*> LinkedActiveSources(UAnimBlueprint* Blueprint)
	{
		TArray<const UEdGraphPin*> Sources;
		const TArray<FEntry> Entries = CollectEntries(Blueprint);
		const FEntry* Entry = FindEntry(Entries, TEXT("AnimGraph"));
		if (Entry == nullptr)
		{
			return Sources;
		}
		for (const UEdGraphNode* Node : Entry->Graph->Nodes)
		{
			const UEdGraphPin* ActivePin = Node->IsA<UAnimGraphNode_BlendListByBool>() ? Node->FindPin(TEXT("bActiveValue"), EGPD_Input) : nullptr;
			if (ActivePin != nullptr && !ActivePin->LinkedTo.IsEmpty())
			{
				Sources.Add(ActivePin->LinkedTo[0]);
			}
		}
		return Sources;
	}
}

BEGIN_DEFINE_SPEC(FAnimBlueprintDslValueFormsSpec, "GraphDsl.AnimBlueprint.ValueForms", AnimBlueprintDslValueFormsTestScope::SpecFlags)
	TUniquePtr<AnimBlueprintDslValueFormsTestScope::FAnimBlueprintFixture> Fixture;
END_DEFINE_SPEC(FAnimBlueprintDslValueFormsSpec)

void FAnimBlueprintDslValueFormsSpec::Define()
{
	using namespace AnimBlueprintDslValueFormsTestScope;

	BeforeEach([this]()
	{
		Fixture = MakeUnique<FAnimBlueprintFixture>(FString::Printf(TEXT("/Temp/AnimBlueprintDslValueFormsTest_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	});
	AfterEach([this]()
	{
		Fixture.Reset();
	});

	It("feeds a pin from an output the bind names by member", [this]()
	{
		const FString Doc =
			TEXT("(animgraph `AnimGraph`\n")
			TEXT("\t(bind ((`bHidden` _hidden)) (defaults `Actor`))\n")
			TEXT("\t(bind A (`IdentityPose`))\n")
			TEXT("\t(bind B (`IdentityPose`))\n")
			TEXT("\t(bind Pick (`BlendListByBool` :`BlendPose_0` A :`BlendPose_1` B :`bActiveValue` _hidden))\n")
			TEXT("\t(bind Root_0 (`Root` :`Result` Pick)))\n");
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (!TestFalse(*FString::Printf(TEXT("the write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			return;
		}
		const UAnimGraphNode_Base* Pick = FindNodeOfClass(Fixture->Asset, UAnimGraphNode_BlendListByBool::StaticClass());
		if (!TestNotNull(TEXT("the blend node exists"), Pick))
		{
			return;
		}
		const UEdGraphPin* ActivePin = Pick->FindPin(TEXT("bActiveValue"), EGPD_Input);
		if (ActivePin == nullptr || ActivePin->LinkedTo.IsEmpty())
		{
			AddError(TEXT("the pin is not fed"));
			return;
		}
		TestEqual(TEXT("the pin is fed by the output the bind names"), ActivePin->LinkedTo[0]->PinName.ToString(), TEXT("bHidden"));
	});

	It("writes a map value on a node that shows the property as a pin", [this]()
	{
		const FString Doc =
			TEXT("(animgraph `AnimGraph`\n")
			TEXT("\t(bind Src (`IdentityPose`))\n")
			TEXT("\t(bind Mod (`ModifyCurve` :`SourcePose` Src :`CurveMap` (map (GlowCurve 0.5))))\n")
			TEXT("\t(bind Root_0 (`Root` :`Result` Mod)))\n");
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (!TestFalse(*FString::Printf(TEXT("the write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			return;
		}
		const UAnimGraphNode_Base* Mod = FindNodeOfClass(Fixture->Asset, UAnimGraphNode_ModifyCurve::StaticClass());
		if (!TestNotNull(TEXT("the node exists"), Mod))
		{
			return;
		}
		const UEdGraphPin* CurveMapPin = Mod->FindPin(TEXT("CurveMap"), EGPD_Input);
		TestTrue(TEXT("no expression feeds the map"), CurveMapPin == nullptr || CurveMapPin->LinkedTo.IsEmpty());
		const FString Text = RaisedText(*this, Fixture->Path);
		TestTrue(TEXT("the map reads back"), Text.Contains(TEXT("(map (GlowCurve 0.5))")));

		TValueOrError<FGraphDslResult, FGraphDslError> Again = FGraphDslService::Get().Write(Domain(), Fixture->Path, Text, FString());
		TestFalse(*FString::Printf(TEXT("the text writes back (%s)"), *ErrorText(Again)), Again.HasError());
		TestEqual(TEXT("the text is stable"), RaisedText(*this, Fixture->Path), Text);
	});

	It("keeps one node behind a bind when one of the pins that read it changes", [this]()
	{
		TValueOrError<FGraphDslResult, FGraphDslError> First = FGraphDslService::Get().Write(Domain(), Fixture->Path, TwoPinDoc, FString());
		if (!TestFalse(*FString::Printf(TEXT("the first write succeeds (%s)"), *ErrorText(First)), First.HasError()))
		{
			return;
		}
		const int32 NodesBefore = CountExpressionNodes(Fixture->Asset);
		const FString Edited = ReplaceSecondActiveSource(RaisedText(*this, Fixture->Path), nullptr);
		if (!TestFalse(TEXT("the read gives both blend pins a source"), Edited.IsEmpty()))
		{
			return;
		}
		TValueOrError<FGraphDslResult, FGraphDslError> Second = FGraphDslService::Get().Write(Domain(), Fixture->Path, Edited, FString());
		if (!TestFalse(*FString::Printf(TEXT("the second write succeeds (%s)"), *ErrorText(Second)), Second.HasError()))
		{
			return;
		}
		TestEqual(TEXT("the bind still has one node"), CountExpressionNodes(Fixture->Asset), NodesBefore);
		const TArray<const UEdGraphPin*> Sources = LinkedActiveSources(Fixture->Asset);
		if (TestEqual(TEXT("both pins are fed"), Sources.Num(), 2))
		{
			TestTrue(TEXT("by the same output"), Sources[0] == Sources[1]);
		}
	});

	It("leaves the other pins alone when the pin that changes reads no bind", [this]()
	{
		TValueOrError<FGraphDslResult, FGraphDslError> First = FGraphDslService::Get().Write(Domain(), Fixture->Path, TwoPinDoc, FString());
		if (!TestFalse(*FString::Printf(TEXT("the first write succeeds (%s)"), *ErrorText(First)), First.HasError()))
		{
			return;
		}
		const int32 NodesBefore = CountExpressionNodes(Fixture->Asset);
		// A rebuilt bind has new nodes, so the node that feeds the unchanged pin keeps its guid only when that pin is left alone.
		const TArray<const UEdGraphPin*> SourcesBefore = LinkedActiveSources(Fixture->Asset);
		if (!TestEqual(TEXT("both pins are fed"), SourcesBefore.Num(), 2))
		{
			return;
		}
		const FGuid SourceGuid = SourcesBefore[0]->GetOwningNode()->NodeGuid;
		const FString Literal = TEXT("true");
		const FString Edited = ReplaceSecondActiveSource(RaisedText(*this, Fixture->Path), &Literal);
		if (!TestFalse(TEXT("the read gives both blend pins a source"), Edited.IsEmpty()))
		{
			return;
		}
		TValueOrError<FGraphDslResult, FGraphDslError> Second = FGraphDslService::Get().Write(Domain(), Fixture->Path, Edited, FString());
		if (!TestFalse(*FString::Printf(TEXT("the second write succeeds (%s)"), *ErrorText(Second)), Second.HasError()))
		{
			return;
		}
		TestEqual(TEXT("the bind still has one node"), CountExpressionNodes(Fixture->Asset), NodesBefore);
		const TArray<const UEdGraphPin*> SourcesAfter = LinkedActiveSources(Fixture->Asset);
		if (TestEqual(TEXT("one pin is still fed"), SourcesAfter.Num(), 1))
		{
			TestTrue(TEXT("by the node it was fed by before"), SourcesAfter[0]->GetOwningNode()->NodeGuid == SourceGuid);
		}
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
