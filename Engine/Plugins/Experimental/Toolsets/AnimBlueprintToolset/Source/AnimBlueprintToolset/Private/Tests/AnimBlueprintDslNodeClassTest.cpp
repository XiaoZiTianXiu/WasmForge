// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimBlueprintDslNodeClassTestFixtures.h"
#include "AnimBlueprintDslTestKit.h"

#include "AnimGraphNode_Base.h"
#include "AnimGraphNode_IdentityPose.h"
#include "GraphDsl/GraphDslService.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"

namespace AnimBlueprintDslNodeClassTestScope
{
	using namespace AnimBlueprintDslTestKit;

	constexpr EAutomationTestFlags SpecFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	bool HasNodeOfClass(UAnimBlueprint* Blueprint, const UClass* NodeClass)
	{
		const TArray<FEntry> Entries = CollectEntries(Blueprint);
		const FEntry* Entry = FindEntry(Entries, TEXT("AnimGraph"));
		if (Entry == nullptr)
		{
			return false;
		}
		for (const UEdGraphNode* Node : Entry->Graph->Nodes)
		{
			if (Node->GetClass() == NodeClass)
			{
				return true;
			}
		}
		return false;
	}
}

BEGIN_DEFINE_SPEC(FAnimBlueprintDslNodeClassSpec, "GraphDsl.AnimBlueprint.NodeClass", AnimBlueprintDslNodeClassTestScope::SpecFlags)
	TUniquePtr<AnimBlueprintDslNodeClassTestScope::FAnimBlueprintFixture> Fixture;
END_DEFINE_SPEC(FAnimBlueprintDslNodeClassSpec)

void FAnimBlueprintDslNodeClassSpec::Define()
{
	using namespace AnimBlueprintDslNodeClassTestScope;

	BeforeEach([this]()
	{
		Fixture = MakeUnique<FAnimBlueprintFixture>(FString::Printf(TEXT("/Temp/AnimBlueprintDslNodeClassTest_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	});
	AfterEach([this]()
	{
		Fixture.Reset();
	});

	It("keeps spelling a prefixed class without its prefix", [this]()
	{
		TestEqual(TEXT("the spelling drops the prefix"), NodeTypeNameFor(UAnimGraphNode_IdentityPose::StaticClass()), FString(TEXT("IdentityPose")));
		TestEqual(TEXT("the short spelling resolves"), FindAnimNodeClass(TEXT("IdentityPose")), UAnimGraphNode_IdentityPose::StaticClass());
		TestEqual(TEXT("the prefixed spelling resolves"), FindAnimNodeClass(TEXT("AnimGraphNode_IdentityPose")), UAnimGraphNode_IdentityPose::StaticClass());
	});

	It("spells a class without the prefix by its whole name and resolves it", [this]()
	{
		UClass* PlainClass = UDslTestPlainAnimNode::StaticClass();
		TestEqual(TEXT("the spelling is the class name"), NodeTypeNameFor(PlainClass), FString(TEXT("DslTestPlainAnimNode")));
		TestEqual(TEXT("the class name resolves"), FindAnimNodeClass(TEXT("DslTestPlainAnimNode")), PlainClass);
		TestEqual(TEXT("the class path resolves"), FindAnimNodeClass(PlainClass->GetPathName()), PlainClass);
	});

	It("spells a class by its path when a prefixed class has the same short name", [this]()
	{
		UClass* PrefixedClass = UAnimGraphNode_DslTestShadow::StaticClass();
		UClass* PlainClass = UDslTestShadow::StaticClass();
		TestEqual(TEXT("the prefixed class keeps the short spelling"), NodeTypeNameFor(PrefixedClass), FString(TEXT("DslTestShadow")));
		TestEqual(TEXT("the short spelling resolves to the prefixed class"), FindAnimNodeClass(TEXT("DslTestShadow")), PrefixedClass);
		TestEqual(TEXT("the plain class is spelled by its path"), NodeTypeNameFor(PlainClass), PlainClass->GetPathName());
		TestEqual(TEXT("the path resolves to the plain class"), FindAnimNodeClass(NodeTypeNameFor(PlainClass)), PlainClass);
	});

	It("resolves nothing for a name that is not an anim graph node class", [this]()
	{
		TestNull(TEXT("an unknown name"), FindAnimNodeClass(TEXT("NoSuchNodeAnywhere")));
		TestNull(TEXT("an unknown path"), FindAnimNodeClass(TEXT("/Script/NoSuchModule.NoSuchNodeAnywhere")));
		TestNull(TEXT("a class that is not a node"), FindAnimNodeClass(TEXT("/Script/Engine.Actor")));
		TestNull(TEXT("an abstract node class"), FindAnimNodeClass(TEXT("/Script/AnimGraph.AnimGraphNode_Base")));
	});

	It("writes and reads back a node whose class has no prefix", [this]()
	{
		const FString Doc =
			TEXT("(animgraph `AnimGraph`\n")
			TEXT("\t(bind Plain (`DslTestPlainAnimNode`))\n")
			TEXT("\t(bind Root_0 (`Root` :`Result` Plain)))\n");
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (!TestFalse(*FString::Printf(TEXT("the write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			return;
		}
		TestTrue(TEXT("the node has the class the text names"), HasNodeOfClass(Fixture->Asset, UDslTestPlainAnimNode::StaticClass()));
		const FString Text = RaisedText(*this, Fixture->Path);
		TestTrue(TEXT("the text names the class"), Text.Contains(TEXT("(`DslTestPlainAnimNode`")));

		TValueOrError<FGraphDslResult, FGraphDslError> Again = FGraphDslService::Get().Write(Domain(), Fixture->Path, Text, FString());
		TestFalse(*FString::Printf(TEXT("the text writes back (%s)"), *ErrorText(Again)), Again.HasError());
		TestEqual(TEXT("the text is stable"), RaisedText(*this, Fixture->Path), Text);
	});

	It("writes and reads back both nodes of a shared short name", [this]()
	{
		const FString Plain = NodeTypeNameFor(UDslTestShadow::StaticClass());
		const FString Doc = FString::Printf(
			TEXT("(animgraph `AnimGraph`\n")
			TEXT("\t(bind Prefixed (`DslTestShadow`))\n")
			TEXT("\t(bind Plain (`%s`))\n")
			TEXT("\t(bind Blend (`TwoWayBlend` :`A` Prefixed :`B` Plain))\n")
			TEXT("\t(bind Root_0 (`Root` :`Result` Blend)))\n"), *Plain);
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (!TestFalse(*FString::Printf(TEXT("the write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			return;
		}
		TestTrue(TEXT("the prefixed class is placed"), HasNodeOfClass(Fixture->Asset, UAnimGraphNode_DslTestShadow::StaticClass()));
		TestTrue(TEXT("the plain class is placed"), HasNodeOfClass(Fixture->Asset, UDslTestShadow::StaticClass()));
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
