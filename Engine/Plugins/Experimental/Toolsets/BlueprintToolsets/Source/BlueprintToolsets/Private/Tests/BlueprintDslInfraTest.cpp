// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslErrorCodes.h"
#include "BlueprintDslOps.h"
#include "BlueprintDslRaise.h"
#include "BlueprintDslSupport.h"
#include "BlueprintDslTestFixture.h"

#include "BlueprintActionDatabase.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "GameFramework/Actor.h"
#include "K2Node_Composite.h"
#include "K2Node_Literal.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/ObjectKey.h"
#include "UObject/Package.h"

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslInfraTestScope
{

using namespace UE::GraphDsl;
using namespace UE::GraphDsl::BlueprintDsl;

// Graph listing, the actor-reference scan, and the shared test fixtures.
BEGIN_DEFINE_SPEC(FBlueprintDslInfraSpec, "GraphDsl.Blueprint.Infra", BlueprintDslTest::SpecFlags)
	// A scratch Actor Blueprint in the transient package; RF_Transient keeps it out of saves.
	UBlueprint* MakeScratch(const TCHAR* Prefix)
	{
		const FName Name = MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), FName(Prefix));
		UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(
			AActor::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal,
			UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
		if (Blueprint)
		{
			Blueprint->SetFlags(RF_Transient);
			Blueprint->ClearFlags(RF_Standalone);
		}
		return Blueprint;
	}

	static UK2Node_Composite* AddComposite(UEdGraph& Graph)
	{
		FGraphNodeCreator<UK2Node_Composite> Creator(Graph);
		UK2Node_Composite* Composite = Creator.CreateNode(/*bSelectNewNode*/ false);
		Creator.Finalize();
		return Composite;
	}
END_DEFINE_SPEC(FBlueprintDslInfraSpec)

void FBlueprintDslInfraSpec::Define()
{
	Describe(TEXT("GraphListing"), [this]()
	{
		It(TEXT("ServedSchemaIsJudgedPerGraph"), [this]()
		{
			UBlueprint* Blueprint = MakeScratch(TEXT("GraphDslInfraSchemaBP"));
			if (!TestNotNull(TEXT("scratch Blueprint"), Blueprint))
			{
				return;
			}
			UEdGraph* EventGraph = FBlueprintEditorUtils::FindEventGraph(Blueprint);
			UEdGraph* Foreign = NewObject<UEdGraph>(Blueprint, TEXT("ForeignGraph"));
			Foreign->Schema = UEdGraphSchema::StaticClass();
			TestTrue(TEXT("the K2 event graph has a served schema"), EventGraph && UE::BlueprintDsl::HasServedGraphSchema(*EventGraph));
			TestFalse(TEXT("a plain graph schema is not served"), UE::BlueprintDsl::HasServedGraphSchema(*Foreign));
			TestTrue(TEXT("the event graph is a served top-level graph"), EventGraph && UE::BlueprintDsl::IsServedGraph(*Blueprint, *EventGraph));
		});

		It(TEXT("ListsEveryFunctionOfALargeBlueprint"), [this]()
		{
			UBlueprint* Blueprint = MakeScratch(TEXT("GraphDslInfraManyFnBP"));
			if (!TestNotNull(TEXT("scratch Blueprint"), Blueprint))
			{
				return;
			}
			constexpr int32 FunctionCount = 400;
			for (int32 Index = 0; Index < FunctionCount; ++Index)
			{
				UEdGraph* Function = FBlueprintEditorUtils::CreateNewGraph(Blueprint, FName(*FString::Printf(TEXT("Fn%d"), Index)),
					UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
				FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Function, /*bIsUserCreated*/ true, nullptr);
			}
			FBlueprintDslOps Ops;
			const TArray<FBlueprintDslGraphInfo> Infos = Ops.GetGraphInfos(Blueprint);
			const int32 Listed = Infos.FilterByPredicate([](const FBlueprintDslGraphInfo& Info) { return Info.Name.StartsWith(TEXT("Fn")); }).Num();
			TestEqual(TEXT("every added function is listed"), Listed, FunctionCount);
		});
	});

	Describe(TEXT("ActorReferenceScan"), [this]()
	{
		It(TEXT("CyclicCompositeGraphsEndTheScan"), [this]()
		{
			// Only a corrupt asset has a collapsed graph that contains its own composite.
			UBlueprint* Blueprint = MakeScratch(TEXT("GraphDslInfraCycleBP"));
			UEdGraph* EventGraph = Blueprint ? FBlueprintEditorUtils::FindEventGraph(Blueprint) : nullptr;
			if (!TestNotNull(TEXT("scratch event graph"), EventGraph))
			{
				return;
			}
			check(EventGraph);
			UK2Node_Composite* Outer = AddComposite(*EventGraph);
			UEdGraph* OuterGraph = Outer ? Outer->BoundGraph.Get() : nullptr;
			if (!TestNotNull(TEXT("collapsed graph"), OuterGraph))
			{
				return;
			}
			check(OuterGraph);
			UK2Node_Composite* Inner = AddComposite(*OuterGraph);
			if (!TestNotNull(TEXT("nested composite"), Inner) || !Inner || !TestNotNull(TEXT("nested collapsed graph"), Inner->BoundGraph.Get()))
			{
				return;
			}
			UEdGraph* InnerGraph = Inner->BoundGraph;
			Inner->BoundGraph = OuterGraph;
			ON_SCOPE_EXIT
			{
				Inner->BoundGraph = InnerGraph;
			};

			const UEdGraph* Graphs[] = { EventGraph };
			FGraphDslError Error;
			TestTrue(TEXT("a cycle without actor references passes"), CheckNoLevelActorReferences(Graphs, /*ScopeNodes*/ nullptr, Error));

			FGraphNodeCreator<UK2Node_Literal> LiteralCreator(*OuterGraph);
			LiteralCreator.CreateNode(/*bSelectNewNode*/ false);
			LiteralCreator.Finalize();
			if (TestFalse(TEXT("a literal inside the cycle is refused"), CheckNoLevelActorReferences(Graphs, /*ScopeNodes*/ nullptr, Error)))
			{
				const FString Message = Error.FormatForModel();
				TestTrue(FString::Printf(TEXT("the refusal is level-actor-reference (got: %s)"), *Message),
					TestKit::HasErrorCode(Message, BlueprintDsl::ErrorCodes::LevelActorReference));
				const FString Label = FString::Printf(TEXT("%s/%s:"), *EventGraph->GetName(), *OuterGraph->GetName());
				int32 Listed = 0;
				for (int32 At = Message.Find(Label, ESearchCase::CaseSensitive); At != INDEX_NONE;
					At = Message.Find(Label, ESearchCase::CaseSensitive, ESearchDir::FromStart, At + 1))
				{
					++Listed;
				}
				TestEqual(FString::Printf(TEXT("the literal is listed once (got: %s)"), *Message), Listed, 1);
			}
		});
	});

	Describe(TEXT("Fixtures"), [this]()
	{
		It(TEXT("LevelScriptFixtureLeavesNoActions"), [this]()
		{
			FObjectKey WorldKey;
			FObjectKey BlueprintKey;
			{
				const BlueprintDslTest::FLevelScriptFixture LevelScript;
				WorldKey = FObjectKey(LevelScript.World);
				BlueprintKey = FObjectKey(LevelScript.Blueprint);
				TestTrue(TEXT("the open world has actions registered"), FBlueprintActionDatabase::Get().GetAllActions().Contains(WorldKey));
			}
			TestFalse(TEXT("no actions remain for the torn-down world"), FBlueprintActionDatabase::Get().GetAllActions().Contains(WorldKey));
			TestFalse(TEXT("no actions remain for its level Blueprint"), FBlueprintActionDatabase::Get().GetAllActions().Contains(BlueprintKey));
		});
	});
}

}  // namespace BlueprintDslInfraTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
