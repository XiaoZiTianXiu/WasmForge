// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimBlueprintDslTestKit.h"

#include "AnimGraphNode_TwoWayBlend.h"
#include "AnimStateAliasNode.h"
#include "K2Node_CallFunction.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Misc/AutomationTest.h"

namespace AnimBlueprintDslPropsTestScope
{
	using namespace AnimBlueprintDslTestKit;

	constexpr EAutomationTestFlags SpecFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	UAnimGraphNode_TwoWayBlend* FindBlend(UAnimBlueprint* Blueprint)
	{
		return Cast<UAnimGraphNode_TwoWayBlend>(FindAnimNode(Blueprint, TEXT("Blend")));
	}

	// The flag is protected, so it is read through reflection.
	bool ResetsChildOnActivation(const UAnimGraphNode_TwoWayBlend& Blend)
	{
		const FBoolProperty* Property = CastField<FBoolProperty>(FAnimNode_TwoWayBlend::StaticStruct()->FindPropertyByName(TEXT("bResetChildOnActivation")));
		return Property != nullptr && Property->GetPropertyValue_InContainer(&Blend.BlendNode);
	}

	UAnimStateNode* FindState(UAnimBlueprint* Blueprint, const TCHAR* Name)
	{
		const TArray<FEntry> Entries = CollectEntries(Blueprint);
		const FEntry* Machine = FindEntry(Entries, TEXT("Locomotion"));
		if (Machine != nullptr)
		{
			for (UEdGraphNode* Node : Machine->Graph->Nodes)
			{
				UAnimStateNode* State = Cast<UAnimStateNode>(Node);
				if (State != nullptr && State->GetStateName() == Name)
				{
					return State;
				}
			}
		}
		return nullptr;
	}

	UAnimStateTransitionNode* FindTransition(UAnimBlueprint* Blueprint, const TCHAR* From, const TCHAR* To)
	{
		const TArray<FEntry> Entries = CollectEntries(Blueprint);
		const FEntry* Machine = FindEntry(Entries, TEXT("Locomotion"));
		if (Machine != nullptr)
		{
			for (UEdGraphNode* Node : Machine->Graph->Nodes)
			{
				UAnimStateTransitionNode* Transition = Cast<UAnimStateTransitionNode>(Node);
				if (Transition != nullptr && Transition->GetPreviousState()->GetStateName() == From && Transition->GetNextState()->GetStateName() == To)
				{
					return Transition;
				}
			}
		}
		return nullptr;
	}

	// Adds a node to the event graph that the compiler refuses, so the blueprint has an error before any write.
	void AddCompileError(UAnimBlueprint* Blueprint)
	{
		UEdGraph* EventGraph = Blueprint->UbergraphPages[0];
		FGraphNodeCreator<UK2Node_CallFunction> Creator(*EventGraph);
		UK2Node_CallFunction* Call = Creator.CreateNode();
		Call->FunctionReference.SetExternalMember(TEXT("NoSuchFunction"), UKismetSystemLibrary::StaticClass());
		Creator.Finalize();
	}

	// The alias of two states that a transition leads into: the compiler allows an alias there only when it stands for one state.
	FString DocWithTransitionIntoTwoStateAlias()
	{
		return FString(LocomotionDoc).Replace(TEXT("\t(transition `Idle` `Walk`"),
			TEXT("\t(alias `Both` :`bGlobalAlias` false (of `Idle` `Walk`))\n\t(transition `Idle` `Both` (rule true))\n\t(transition `Idle` `Walk`"));
	}
}

BEGIN_DEFINE_SPEC(FAnimBlueprintDslPropsSpec, "GraphDsl.AnimBlueprint.Props", AnimBlueprintDslPropsTestScope::SpecFlags)
	TUniquePtr<AnimBlueprintDslTestKit::FAnimBlueprintFixture> Fixture;
END_DEFINE_SPEC(FAnimBlueprintDslPropsSpec)

void FAnimBlueprintDslPropsSpec::Define()
{
	using namespace AnimBlueprintDslPropsTestScope;

	BeforeEach([this]()
	{
		Fixture = MakeUnique<FAnimBlueprintFixture>(UniquePackageName(TEXT("AnimBlueprintDslPropsTest")));
	});
	AfterEach([this]()
	{
		Fixture.Reset();
	});

	It("writes an anim node property and reads it back", [this]()
	{
		if (!WriteOk(*this, Fixture->Path, BlendDocWith(TEXT(" :`Alpha` 0.25 :`bResetChildOnActivation` true"))))
		{
			return;
		}
		UAnimGraphNode_TwoWayBlend* Blend = FindBlend(Fixture->Asset);
		if (!TestNotNull(TEXT("the blend node"), Blend))
		{
			return;
		}
		TestEqual(TEXT("the alpha property holds the value"), Blend->BlendNode.Alpha, 0.25f);
		TestTrue(TEXT("the flag property holds the value"), ResetsChildOnActivation(*Blend));

		const FString Text = RaisedText(*this, Fixture->Path);
		AddInfo(Text);
		TestTrue(TEXT("the alpha reads back"), Text.Contains(TEXT(":`Alpha` 0.25")));
		TestTrue(TEXT("the flag reads back"), Text.Contains(TEXT(":`bResetChildOnActivation` true")));

		// The text that was read writes back and reads the same.
		if (WriteOk(*this, Fixture->Path, Text))
		{
			TestEqual(TEXT("the read text is stable"), RaisedText(*this, Fixture->Path), Text);
		}
	});

	It("returns a property the text leaves out to its default", [this]()
	{
		if (!WriteOk(*this, Fixture->Path, BlendDocWith(TEXT(" :`Alpha` 0.25 :`bResetChildOnActivation` true"))))
		{
			return;
		}
		if (!WriteOk(*this, Fixture->Path, BlendDocWith(FString())))
		{
			return;
		}
		UAnimGraphNode_TwoWayBlend* Blend = FindBlend(Fixture->Asset);
		if (!TestNotNull(TEXT("the blend node"), Blend))
		{
			return;
		}
		const UAnimGraphNode_TwoWayBlend* Defaults = GetDefault<UAnimGraphNode_TwoWayBlend>();
		TestEqual(TEXT("the alpha is back at its default"), Blend->BlendNode.Alpha, Defaults->BlendNode.Alpha);
		TestEqual(TEXT("the flag is back at its default"), ResetsChildOnActivation(*Blend), ResetsChildOnActivation(*Defaults));

		const FString Text = RaisedText(*this, Fixture->Path);
		TestFalse(TEXT("the alpha no longer reads"), Text.Contains(TEXT(":`Alpha`")));
		TestFalse(TEXT("the flag no longer reads"), Text.Contains(TEXT(":`bResetChildOnActivation`")));
	});

	It("refuses a property the node does not have and leaves the node as it was", [this]()
	{
		if (!WriteOk(*this, Fixture->Path, BlendDocWith(TEXT(" :`Alpha` 0.25"))))
		{
			return;
		}
		ExpectRefusedUnchanged(*this, Fixture->Path, BlendDocWith(TEXT(" :`NoSuchProperty` 1")), Codes::UnknownProperty, "a property the node does not have");
		UAnimGraphNode_TwoWayBlend* Blend = FindBlend(Fixture->Asset);
		if (TestNotNull(TEXT("the blend node"), Blend))
		{
			TestEqual(TEXT("the alpha keeps its value"), Blend->BlendNode.Alpha, 0.25f);
		}
	});

	It("writes a state's properties, reads them back and resets one the text leaves out", [this]()
	{
		const FString WithFlag = FString(LocomotionDoc).Replace(TEXT("(state `Idle`\n"), TEXT("(state `Idle` :`bAlwaysResetOnEntry` true\n"));
		TestFalse(TEXT("the state text differs from the base text"), WithFlag == LocomotionDoc);
		if (!WriteOk(*this, Fixture->Path, WithFlag))
		{
			return;
		}
		UAnimStateNode* Idle = FindState(Fixture->Asset, TEXT("Idle"));
		if (!TestNotNull(TEXT("the Idle state"), Idle))
		{
			return;
		}
		TestTrue(TEXT("the state holds the flag"), Idle->bAlwaysResetOnEntry);
		TestTrue(TEXT("the flag reads back"), RaisedText(*this, Fixture->Path).Contains(TEXT("(state `Idle` :`bAlwaysResetOnEntry` true")));

		if (WriteOk(*this, Fixture->Path, LocomotionDoc))
		{
			TestFalse(TEXT("the flag is back at its default"), FindState(Fixture->Asset, TEXT("Idle"))->bAlwaysResetOnEntry);
			TestFalse(TEXT("and no longer reads"), RaisedText(*this, Fixture->Path).Contains(TEXT(":`bAlwaysResetOnEntry`")));
		}

		ExpectRefusedUnchanged(*this, Fixture->Path, FString(LocomotionDoc).Replace(TEXT("(state `Idle`\n"), TEXT("(state `Idle` :`NoSuchProperty` 1\n")),
			Codes::UnknownProperty, "a property the state does not have");
	});

	It("resets a transition property the text leaves out and refuses one the transition does not have", [this]()
	{
		if (!WriteOk(*this, Fixture->Path, LocomotionDoc))
		{
			return;
		}
		UAnimStateTransitionNode* Forward = FindTransition(Fixture->Asset, TEXT("Idle"), TEXT("Walk"));
		if (!TestNotNull(TEXT("the transition"), Forward))
		{
			return;
		}
		TestEqual(TEXT("the crossfade holds the value"), Forward->CrossfadeDuration, 0.4f);

		ExpectRefusedUnchanged(*this, Fixture->Path, FString(LocomotionDoc).Replace(TEXT(":`CrossfadeDuration` 0.4"), TEXT(":`NoSuchProperty` 0.4")),
			Codes::UnknownProperty, "a property the transition does not have");

		const FString Without = FString(LocomotionDoc).Replace(TEXT(" :`CrossfadeDuration` 0.4"), TEXT(""));
		TestFalse(TEXT("the text without the crossfade differs"), Without == LocomotionDoc);
		if (WriteOk(*this, Fixture->Path, Without))
		{
			TestEqual(TEXT("the crossfade is back at its default"), FindTransition(Fixture->Asset, TEXT("Idle"), TEXT("Walk"))->CrossfadeDuration,
				GetDefault<UAnimStateTransitionNode>()->CrossfadeDuration);
			TestFalse(TEXT("and no longer reads"), RaisedText(*this, Fixture->Path).Contains(TEXT(":`CrossfadeDuration`")));
		}
	});
}

BEGIN_DEFINE_SPEC(FAnimBlueprintDslCompileSpec, "GraphDsl.AnimBlueprint.Compile", AnimBlueprintDslPropsTestScope::SpecFlags)
	TUniquePtr<AnimBlueprintDslTestKit::FAnimBlueprintFixture> Fixture;
END_DEFINE_SPEC(FAnimBlueprintDslCompileSpec)

void FAnimBlueprintDslCompileSpec::Define()
{
	using namespace AnimBlueprintDslPropsTestScope;

	BeforeEach([this]()
	{
		Fixture = MakeUnique<FAnimBlueprintFixture>(UniquePackageName(TEXT("AnimBlueprintDslCompileTest")));
	});
	AfterEach([this]()
	{
		Fixture.Reset();
	});

	It("leaves a blueprint with no compile error after a good write", [this]()
	{
		if (WriteOk(*this, Fixture->Path, LocomotionDoc))
		{
			TestTrue(TEXT("the blueprint is up to date and has no error"), HasNoCompileError(Fixture->Asset));
		}
	});

	It("rolls back a write that leaves a compile error the blueprint did not have", [this]()
	{
		if (!WriteOk(*this, Fixture->Path, LocomotionDoc))
		{
			return;
		}
		const FString Before = RaisedText(*this, Fixture->Path);
		const FString Bad = DocWithTransitionIntoTwoStateAlias();
		TestFalse(TEXT("the bad text differs from the text before"), Bad == Before);

		ExpectCode(*this, FGraphDslService::Get().Write(Domain(), Fixture->Path, Bad, FString()), Codes::CompileErrors, "a write that leaves a compile error");

		TestEqual(TEXT("the text after the refusal is the text before"), RaisedText(*this, Fixture->Path), Before);
		const TArray<FEntry> Entries = CollectEntries(Fixture->Asset);
		const FEntry* Machine = FindEntry(Entries, TEXT("Locomotion"));
		if (TestNotNull(TEXT("the Locomotion machine"), Machine))
		{
			int32 Aliases = 0;
			int32 Transitions = 0;
			for (UEdGraphNode* Node : Machine->Graph->Nodes)
			{
				Aliases += Node->IsA<UAnimStateAliasNode>() ? 1 : 0;
				Transitions += Node->IsA<UAnimStateTransitionNode>() ? 1 : 0;
			}
			TestEqual(TEXT("the alias is gone"), Aliases, 0);
			TestEqual(TEXT("and the two transitions that were there are the only ones"), Transitions, 2);
		}
	});

	It("still refuses a write that adds an error to a blueprint that already had one", [this]()
	{
		if (!WriteOk(*this, Fixture->Path, LocomotionDoc))
		{
			return;
		}
		AddCompileError(Fixture->Asset);
		const FString Before = RaisedText(*this, Fixture->Path);
		ExpectCode(*this, FGraphDslService::Get().Write(Domain(), Fixture->Path, DocWithTransitionIntoTwoStateAlias(), FString()), Codes::CompileErrors, "a write that adds a compile error");
		TestEqual(TEXT("the text after the refusal is the text before"), RaisedText(*this, Fixture->Path), Before);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
