// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslTestFixture.h"
#include "BlueprintDslToolset.h"

#include "Animation/SkeletalMeshActor.h"
#include "Engine/StaticMeshActor.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_SpawnActorFromClass.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslRetargetTestScope
{

using namespace BlueprintDslTest;

namespace
{
	const TCHAR* RetargetEntry = TEXT("DslRetarget");

	// The K2_DestroyActor call's target pin, which the retargeted node's output feeds.
	const UEdGraphPin* DestroyTarget(UEdGraph& Graph)
	{
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
			if (Call && Call->GetTargetFunction() && Call->GetTargetFunction()->GetFName() == TEXT("K2_DestroyActor"))
			{
				return GetDefault<UEdGraphSchema_K2>()->FindSelfPin(*Node, EGPD_Input);
			}
		}
		return nullptr;
	}
}

BEGIN_DEFINE_SPEC(FBlueprintDslRetargetSpec, "GraphDsl.Blueprint.Retarget", BlueprintDslTest::SpecFlags)
	FTempBlueprints Temp;
	TUniquePtr<UE::ToolsetRegistry::FToolCallExceptionHandler> Errors;

	UBlueprint* Make(const TCHAR* Name) { return Temp.Make(TEXT("GraphDslRetarget"), Name); }

	// Writes Body as the entry's statements, failing the case with the tool error when the write fails.
	bool WriteEntry(UBlueprint& Blueprint, const FString& Body, const TCHAR* Step)
	{
		return WriteDsl(Blueprint, FString::Printf(TEXT("(event `%s`\n  %s)\n"), RetargetEntry, *Body), Step);
	}

	// Reads the entry and writes it back with Old replaced by New, as an agent's edit of the read does.
	bool EditEntry(UBlueprint& Blueprint, const FString& Old, const FString& New, const TCHAR* Step)
	{
		const FString Dsl = ReadEntry(Blueprint);
		return TestTrue(FString::Printf(TEXT("%s: the read holds %s:\n%s"), Step, *Old, *Dsl), Dsl.Contains(Old, ESearchCase::CaseSensitive))
			&& WriteDsl(Blueprint, Dsl.Replace(*Old, *New, ESearchCase::CaseSensitive), Step);
	}

	bool WriteDsl(UBlueprint& Blueprint, const FString& Dsl, const TCHAR* Step)
	{
		Errors->CaptureErrorsIn([&Blueprint, &Dsl]()
		{
			UBlueprintDslToolset::Write(Blueprint.GetPathName(), Dsl, EntryScope(RetargetEntry));
		});
		const FString Error = Errors->GetException();
		Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
		return TestEqualSensitive(FString::Printf(TEXT("%s writes"), Step), Error, FString());
	}

	FString ReadEntry(UBlueprint& Blueprint)
	{
		FGraphDslReadResult Result;
		Errors->CaptureErrorsIn([&Result, &Blueprint]()
		{
			Result = UBlueprintDslToolset::Read(Blueprint.GetPathName(), EntryScope(RetargetEntry));
		});
		return Result.Dsl;
	}

	template <typename TNode>
	TNode* SoleOf(UBlueprint& Blueprint, const TCHAR* Step)
	{
		TArray<TNode*> Found;
		for (UEdGraphNode* Node : FBlueprintEditorUtils::FindEventGraph(&Blueprint)->Nodes)
		{
			if (TNode* Typed = Cast<TNode>(Node))
			{
				Found.Add(Typed);
			}
		}
		return TestEqual(FString::Printf(TEXT("%s: one %s"), Step, *TNode::StaticClass()->GetName()), Found.Num(), 1) ? Found[0] : nullptr;
	}
END_DEFINE_SPEC(FBlueprintDslRetargetSpec)

void FBlueprintDslRetargetSpec::Define()
{
	BeforeEach([this]()
	{
		Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
	});

	AfterEach([this]()
	{
		TestEqualSensitive(TEXT("no unexpected tool error"), Errors->GetException(), FString());
		Errors.Reset();
		Temp.Release();
	});

	// Changing the class a matched statement names moves the node to that class; links its new pins accept stay.
	It(TEXT("ClassChangeInPlace"), [this]()
	{
		{
			UBlueprint& Blueprint = *Make(TEXT("Cast"));
			AddObjectVariable(Blueprint, TEXT("DslTarget"), AActor::StaticClass(), false);
			FKismetEditorUtilities::CompileBlueprint(&Blueprint);
			auto Body = [](const TCHAR* Class)
			{
				return FString::Printf(TEXT("(bind _cast (cast `%s` (`self.DslTarget`)))\n  (`Actor.K2_DestroyActor` _cast)"), Class);
			};
			if (WriteEntry(Blueprint, Body(TEXT("Pawn")), TEXT("the pawn cast")))
			{
				UK2Node_DynamicCast* Before = SoleOf<UK2Node_DynamicCast>(Blueprint, TEXT("pawn cast"));
				if (Before && EditEntry(Blueprint, TEXT("(cast `Pawn`"), TEXT("(cast `Character`"), TEXT("the character cast")))
				{
					UK2Node_DynamicCast* After = SoleOf<UK2Node_DynamicCast>(Blueprint, TEXT("character cast"));
					TestTrue(TEXT("the cast keeps its node"), After == Before);
					TestTrue(TEXT("the cast now targets Character"), After && After->TargetType == ACharacter::StaticClass());
					const UEdGraphPin* Target = DestroyTarget(*FBlueprintEditorUtils::FindEventGraph(&Blueprint));
					TestTrue(TEXT("the cast's output still feeds the call"), After && Target && Target->LinkedTo.Num() == 1
						&& Target->LinkedTo[0] == After->GetCastResultPin());
					const UEdGraphPin* Object = After ? After->GetCastSourcePin() : nullptr;
					TestTrue(TEXT("the cast's object is still wired"), Object && Object->LinkedTo.Num() == 1);
					const FString Dsl = ReadEntry(Blueprint);
					TestTrue(FString::Printf(TEXT("the read names the new class:\n%s"), *Dsl), Dsl.Contains(TEXT("(cast `Character`")));
				}
			}
		}
		{
			UBlueprint& Blueprint = *Make(TEXT("Spawn"));
			auto Body = [](const UClass* Class)
			{
				return FString::Printf(TEXT("(bind _spawned (`|SpawnActorFromClass` :`Class` \"%s\" :`SpawnTransform` (`Actor.GetTransform` self)))\n  (`Actor.K2_DestroyActor` _spawned)"),
					*Class->GetPathName());
			};
			if (WriteEntry(Blueprint, Body(AStaticMeshActor::StaticClass()), TEXT("the static mesh spawn")))
			{
				UK2Node_SpawnActorFromClass* Before = SoleOf<UK2Node_SpawnActorFromClass>(Blueprint, TEXT("static mesh spawn"));
				if (Before && EditEntry(Blueprint, AStaticMeshActor::StaticClass()->GetPathName(), ASkeletalMeshActor::StaticClass()->GetPathName(), TEXT("the skeletal mesh spawn")))
				{
					UK2Node_SpawnActorFromClass* After = SoleOf<UK2Node_SpawnActorFromClass>(Blueprint, TEXT("skeletal mesh spawn"));
					TestTrue(TEXT("the spawn keeps its node"), After == Before);
					const UEdGraphPin* Class = After ? After->GetClassPin() : nullptr;
					TestTrue(TEXT("the spawn now makes a skeletal mesh actor"), Class && Class->DefaultObject == ASkeletalMeshActor::StaticClass());
					const UEdGraphPin* Target = DestroyTarget(*FBlueprintEditorUtils::FindEventGraph(&Blueprint));
					TestTrue(TEXT("the spawn's result still feeds the call"), After && Target && Target->LinkedTo.Num() == 1
						&& Target->LinkedTo[0] == After->GetResultPin());
					const UEdGraphPin* Transform = After ? After->FindPin(TEXT("SpawnTransform"), EGPD_Input) : nullptr;
					TestTrue(TEXT("the spawn's transform is still wired"), Transform && Transform->LinkedTo.Num() == 1);
				}
			}
		}
	});
}
} // namespace BlueprintDslRetargetTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
