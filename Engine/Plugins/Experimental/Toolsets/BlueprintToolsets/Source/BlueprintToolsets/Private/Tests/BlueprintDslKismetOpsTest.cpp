// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslOps.h"
#include "BlueprintDslShared.h"
#include "BlueprintDslTestFixture.h"
#include "Algo/Reverse.h"
#include "EdGraphNode_Comment.h"
#include "Editor.h"

#include "BlueprintActionDatabase.h"
#include "BlueprintNodeBinder.h"
#include "BlueprintNodeSpawner.h"
#include "BlueprintEditorLibrary.h"
#include "BlueprintVariableNodeSpawner.h"
#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "GameFramework/Actor.h"
#include "GameFramework/CheatManager.h"
#include "GameFramework/Pawn.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "GraphDsl/GraphDslTestKit.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CastByteToEnum.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_Event.h"
#include "K2Node_FormatText.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_VariableGet.h"
#include "InputCoreTypes.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "UObject/Class.h"
#include "UObject/Interface.h"
#include "UObject/Package.h"

namespace BlueprintDslKismetOpsTest
{
	constexpr EAutomationTestFlags SpecFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter | EAutomationTestFlags::CriticalPriority;
}

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslKismetOpsTestScope
{

using namespace UE::GraphDsl::BlueprintDsl;

/** Kismet provider coverage. Public operations cannot link schema-hidden pins, so their defensive
 *  handling is outside this suite. */
BEGIN_DEFINE_SPEC(FBlueprintDslKismetOpsSpec, "GraphDsl.Blueprint.KismetOps", BlueprintDslKismetOpsTest::SpecFlags)
	static constexpr const TCHAR* PrintStringType = TEXT("KismetSystemLibrary.PrintString");
	static constexpr const TCHAR* ExecType = TEXT("Exec");
	static constexpr const TCHAR* ParentCallType = TEXT("parent.ReceiveBeginPlay");
	static constexpr const TCHAR* BeginPlayEvent = TEXT("ReceiveBeginPlay");

	TUniquePtr<FBlueprintDslOps> OwnedOps;
	FBlueprintDslOps* Ops = nullptr;
	UBlueprint* Blueprint = nullptr;
	UEdGraph* EventGraph = nullptr;
	// The override chain's base class; only the parent-call tests build one.
	UBlueprint* ParentBlueprint = nullptr;

	/** A /Temp package name no live package uses. Fixture packages outlive the spec, so a fixed name
	 *  would hit CreateBlueprint's check that the name is free when the spec runs again in one session. */
	static FString UniqueTempPackageName(const TCHAR* BaseName)
	{
		return MakeUniqueObjectName(nullptr, UPackage::StaticClass(), FName(BaseName)).ToString();
	}

	bool SetUpScratch()
	{
		OwnedOps = MakeUnique<FBlueprintDslOps>();
		Ops = OwnedOps.Get();
		const FName Name = MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("GraphDslOpsTestBP"));
		Blueprint = FKismetEditorUtilities::CreateBlueprint(
			AActor::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal,
			UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
		if (!TestNotNull(TEXT("scratch Blueprint created"), Blueprint))
		{
			return false;
		}
		check(Blueprint);
		Blueprint->SetFlags(RF_Transient);
		const TArray<FBlueprintDslGraphInfo> Infos = Ops->GetGraphInfos(Blueprint);
		if (!TestTrue(TEXT("GetGraphInfos returned target graphs"), Infos.Num() > 0))
		{
			return false;
		}
		EventGraph = Infos[0].Graph;
		return EventGraph != nullptr;
	}

	/** The page's override node for EventName, adding one when the Blueprint has none. A freshly
	 *  created Actor Blueprint already carries the auto-spawned default event nodes. */
	UEdGraphNode* FindOrAddOverrideEvent(UBlueprint* Owner, UEdGraph* Graph, const TCHAR* EventName)
	{
		const FName Wanted(EventName);
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			const UK2Node_Event* Event = Cast<UK2Node_Event>(Node);
			if (Event != nullptr && Event->bOverrideFunction && Event->EventReference.GetMemberName() == Wanted)
			{
				return Node;
			}
		}
		FGraphNodeCreator<UK2Node_Event> Creator(*Graph);
		UK2Node_Event* Added = Creator.CreateNode();
		Added->EventReference.SetExternalMember(Wanted, AActor::StaticClass());
		Added->bOverrideFunction = true;
		Creator.Finalize();
		// The skeleton must carry the event's function before a parent lookup can resolve it.
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Owner);
		return Added;
	}

	/** Reparents the scratch Blueprint onto a Blueprint that implements BeginPlay. That parent
	 *  implementation is what gives the child's BeginPlay event a callable parent. */
	bool ReparentToBeginPlayOverride()
	{
		const FName Name = MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("GraphDslOpsTestParentBP"));
		ParentBlueprint = FKismetEditorUtilities::CreateBlueprint(
			AActor::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal,
			UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
		if (!TestNotNull(TEXT("parent Blueprint created"), ParentBlueprint))
		{
			return false;
		}
		ParentBlueprint->SetFlags(RF_Transient);
		const TArray<FBlueprintDslGraphInfo> ParentInfos = Ops->GetGraphInfos(ParentBlueprint);
		if (!TestTrue(TEXT("parent Blueprint has an event page"), ParentInfos.Num() > 0))
		{
			return false;
		}
		FindOrAddOverrideEvent(ParentBlueprint, ParentInfos[0].Graph, BeginPlayEvent);
		if (!TestTrue(TEXT("parent Blueprint compiles"), Ops->CompileBlueprint(ParentBlueprint).bSuccess))
		{
			return false;
		}
		UClass* ParentClass = ParentBlueprint->GeneratedClass;
		if (!TestNotNull(TEXT("parent generated class"), ParentClass))
		{
			return false;
		}
		UBlueprintEditorLibrary::ReparentBlueprint(Blueprint, ParentClass);
		// Reparenting recompiles the child, so re-read the page it reports.
		const TArray<FBlueprintDslGraphInfo> Infos = Ops->GetGraphInfos(Blueprint);
		if (!TestTrue(TEXT("child Blueprint has an event page"), Infos.Num() > 0))
		{
			return false;
		}
		EventGraph = Infos[0].Graph;
		return true;
	}

	/** A Blueprint the action database will offer members from. The scratch Blueprint lives in the
	 *  transient package, and palette actions for a Blueprint's own members require a non-transient
	 *  one, so tests that resolve an id against a Blueprint-declared function build these instead. */
	struct FPalettedBlueprint : UE::GraphDsl::TestKit::TGraphDslAssetFixture<UBlueprint>
	{
		/** Give each one a distinct asset name. Two Blueprints named alike generate two classes
		 *  named alike, which makes a member reference ambiguous by name and the test unreadable. */
		FPalettedBlueprint(const TCHAR* PackageName, const TCHAR* AssetName,
			UClass* ParentClass = AActor::StaticClass())
			: TGraphDslAssetFixture<UBlueprint>(PackageName, AssetName,
				[ParentClass](UPackage* OuterPackage, const TCHAR* Name)
				{
					/** These packages outlive the fixture, so a second suite run in one process
					 *  would hit CreateBlueprint's check that the name is free. */
					const FName Unique = MakeUniqueObjectName(OuterPackage, UBlueprint::StaticClass(), FName(Name));
					return FKismetEditorUtilities::CreateBlueprint(
						ParentClass, OuterPackage, Unique, BPTYPE_Normal,
						UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
				})
		{
			Package->ClearFlags(RF_Transient);
		}

		~FPalettedBlueprint()
		{
			/** These Blueprints exist to put a same-named function in the palette. Leaving their
			 *  actions registered would let a later test resolve an id against one of them. */
			if (Asset)
			{
				FBlueprintActionDatabase::Get().ClearAssetActions(Asset);
			}
		}
	};

	/** Adds and compiles a user function. A category gives it the owner-neutral Category|Name
	 *  palette id needed by collision tests. */
	bool AddFunctionAndCompile(UBlueprint* Owner, const TCHAR* FunctionName, const TCHAR* Category = nullptr)
	{
		UEdGraph* Fn = FBlueprintEditorUtils::CreateNewGraph(
			Owner, FName(FunctionName), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		if (!TestNotNull(TEXT("function graph created"), Fn))
		{
			return false;
		}
		FBlueprintEditorUtils::AddFunctionGraph<UClass>(Owner, Fn, /*bIsUserCreated*/ true, nullptr);
		if (Category != nullptr)
		{
			for (UEdGraphNode* Node : Fn->Nodes)
			{
				if (UK2Node_FunctionEntry* Entry = Cast<UK2Node_FunctionEntry>(Node))
				{
					Entry->MetaData.Category = FText::FromString(Category);
				}
			}
		}
		if (!TestTrue(FString::Printf(TEXT("Blueprint compiles with %s"), FunctionName),
			Ops->CompileBlueprint(Owner).bSuccess))
		{
			return false;
		}
		// The function becomes a palette action only after the database rebuilds this asset.
		FBlueprintActionDatabase::Get().RefreshAssetActions(Owner);
		return true;
	}

	/** Builds a paletted Blueprint declaring FunctionName and reports its event page. Two of these
	 *  are unrelated to each other, which is what makes one's members unusable from the other. */
	UBlueprint* MakePalettedWithFunction(const TCHAR* PackageName, const TCHAR* AssetName,
		const TCHAR* FunctionName, TUniquePtr<FPalettedBlueprint>& OutFixture, UEdGraph*& OutPage,
		const TCHAR* Category = nullptr)
	{
		OutPage = nullptr;
		OutFixture = MakeUnique<FPalettedBlueprint>(PackageName, AssetName);
		UBlueprint* Owner = OutFixture->Asset;
		if (!TestNotNull(TEXT("paletted Blueprint created"), Owner)
			|| !AddFunctionAndCompile(Owner, FunctionName, Category))
		{
			return nullptr;
		}
		// Compiling replaces the page, so read it after the function is on the skeleton class.
		const TArray<FBlueprintDslGraphInfo> Infos = Ops->GetGraphInfos(Owner);
		if (!TestTrue(TEXT("paletted Blueprint has an event page"), Infos.Num() > 0))
		{
			return nullptr;
		}
		OutPage = Infos[0].Graph;
		return Owner;
	}

	/** Adds a construction-script component and returns a getter for it, spawned through the
	 *  engine directly so the setup does not depend on the operation under test. Components live
	 *  in the construction script rather than NewVariables, which is what this exercises. */
	UEdGraphNode* AddComponentGetter(const TCHAR* ComponentName)
	{
		USimpleConstructionScript* Scs = Blueprint->SimpleConstructionScript;
		if (!TestNotNull(TEXT("construction script"), Scs))
		{
			return nullptr;
		}
		USCS_Node* Added = Scs->CreateNode(UStaticMeshComponent::StaticClass(), FName(ComponentName));
		if (!TestNotNull(TEXT("component node created"), Added))
		{
			return nullptr;
		}
		Scs->AddNode(Added);
		if (!TestTrue(TEXT("Blueprint compiles with the component"), Ops->CompileBlueprint(Blueprint).bSuccess))
		{
			return nullptr;
		}
		// Compiling replaces the page and the skeleton class, so re-read both.
		const TArray<FBlueprintDslGraphInfo> Infos = Ops->GetGraphInfos(Blueprint);
		if (!TestTrue(TEXT("event page after compile"), Infos.Num() > 0))
		{
			return nullptr;
		}
		EventGraph = Infos[0].Graph;
		const FProperty* Property = Blueprint->SkeletonGeneratedClass
			? Blueprint->SkeletonGeneratedClass->FindPropertyByName(Added->GetVariableName())
			: nullptr;
		if (!TestNotNull(TEXT("component property on the skeleton class"), Property))
		{
			return nullptr;
		}
		UBlueprintVariableNodeSpawner* Spawner = UBlueprintVariableNodeSpawner::CreateFromMemberOrParam(
			UK2Node_VariableGet::StaticClass(), Property);
		return Spawner ? Spawner->Invoke(EventGraph, {}, FVector2D::ZeroVector) : nullptr;
	}

	UEdGraphNode* PrintString(int32 X = 0, int32 Y = 0)
	{
		const FBlueprintDslNodeResult Result = Ops->CreateNode(EventGraph, PrintStringType, FIntPoint(X, Y));
		TestTrue(FString::Printf(TEXT("PrintString created (%s)"), *Result.Error), Result.bSuccess);
		TestNotNull(TEXT("PrintString node"), Result.Node);
		return Result.Node;
	}

	const FBlueprintDslPinInfo* PinOfType(const TArray<FBlueprintDslPinInfo>& Pins, const FString& TypeId)
	{
		for (const FBlueprintDslPinInfo& Pin : Pins)
		{
			if (Pin.TypeId == TypeId)
			{
				return &Pin;
			}
		}
		AddError(FString::Printf(TEXT("no pin of type '%s'"), *TypeId));
		return nullptr;
	}

	const FBlueprintDslPinInfo* PinNamed(const TArray<FBlueprintDslPinInfo>& Pins, const FString& Name)
	{
		for (const FBlueprintDslPinInfo& Pin : Pins)
		{
			if (Pin.Name == Name)
			{
				return &Pin;
			}
		}
		AddError(FString::Printf(TEXT("no pin named '%s'"), *Name));
		return nullptr;
	}

	int32 ExecOutCount(UEdGraphNode* Node)
	{
		int32 Count = 0;
		for (const FBlueprintDslPinInfo& Pin : Ops->GetNodeInfo(Node).OutputPins)
		{
			if (Pin.TypeId == ExecType)
			{
				++Count;
			}
		}
		return Count;
	}

	/** Returns sorted paths for order-independent comparison. The template accepts both the
	 *  operation API's raw pointers and UEdGraph's TObjectPtr array. */
	template <typename NodeArrayType>
	static TArray<FString> Paths(const NodeArrayType& Nodes)
	{
		TArray<FString> Out;
		for (const UEdGraphNode* Node : Nodes)
		{
			if (Node)
			{
				Out.Add(Node->GetPathName());
			}
		}
		Out.Sort();
		return Out;
	}

	static FEdGraphPinType ObjectPinType(UClass* Class)
	{
		FEdGraphPinType Type;
		Type.PinCategory = UEdGraphSchema_K2::PC_Object;
		Type.PinSubCategoryObject = Class;
		return Type;
	}

	static FEdGraphPinType StructPinType(UScriptStruct* Struct)
	{
		FEdGraphPinType Type;
		Type.PinCategory = UEdGraphSchema_K2::PC_Struct;
		Type.PinSubCategoryObject = Struct;
		return Type;
	}

	static FEdGraphPinType DoublePinType()
	{
		FEdGraphPinType Type;
		Type.PinCategory = UEdGraphSchema_K2::PC_Real;
		Type.PinSubCategory = UEdGraphSchema_K2::PC_Double;
		return Type;
	}

	/** A getter node and the name of the output pin carrying its value. The pin is looked up on
	 *  every use, because retyping a node reconstructs it and invalidates held pin pointers. */
	struct FSourcePin
	{
		UEdGraphNode* Node = nullptr;
		FName PinName;

		UEdGraphPin* Pin() const { return Node != nullptr ? Node->FindPin(PinName, EGPD_Output) : nullptr; }
	};

	/** A member variable of ValueType plus a getter for it, as a source of that type. The
	 *  pre-typing helpers read source types off live pins, so tests build their sources this way. */
	FSourcePin AddSourcePin(const FString& VarName, const FEdGraphPinType& ValueType)
	{
		FSourcePin Source;
		if (!TestTrue(FString::Printf(TEXT("member variable %s added"), *VarName),
			FBlueprintEditorUtils::AddMemberVariable(Blueprint, FName(*VarName), ValueType)))
		{
			return Source;
		}
		const FBlueprintDslNodeResult Getter = Ops->CreateNode(
			EventGraph, FString::Printf(TEXT("self.%s"), *VarName), FIntPoint::ZeroValue);
		if (!TestTrue(FString::Printf(TEXT("getter for %s created (%s)"), *VarName, *Getter.Error),
			Getter.bSuccess))
		{
			return Source;
		}
		Source.Node = Getter.Node;
		Source.PinName = FName(*VarName);
		TestNotNull(FString::Printf(TEXT("getter for %s has its output pin"), *VarName), Source.Pin());
		return Source;
	}

	/** The DSL reference naming a live pin, so a test can mix pin-level setup with the pin-ref
	 *  operations. Pins are found by name because retyping a node reconstructs it. */
	FBlueprintDslPinRef RefFor(UEdGraphPin* Pin)
	{
		FBlueprintDslPinRef Ref;
		if (!TestNotNull(TEXT("pin to reference"), Pin))
		{
			return Ref;
		}
		const FBlueprintDslNodeInfo Info = Ops->GetNodeInfo(Pin->GetOwningNodeUnchecked());
		const TArray<FBlueprintDslPinInfo>& Side =
			Pin->Direction == EGPD_Input ? Info.InputPins : Info.OutputPins;
		const FString Name = Pin->PinName.ToString();
		for (const FBlueprintDslPinInfo& Candidate : Side)
		{
			if (Candidate.Name == Name)
			{
				return Candidate.PinId;
			}
		}
		AddError(FString::Printf(TEXT("no pin reference for '%s'"), *Name));
		return Ref;
	}

	bool Ready() const
	{
		return Ops != nullptr && Blueprint != nullptr && EventGraph != nullptr;
	}

	// The references the library's palette lists for Query in Graph.
	static TArray<FString> FindReferences(UEdGraph* Graph, const TCHAR* Query)
	{
		TArray<FString> References;
		for (const FBlueprintNodeReferenceMatch& Match : UE::BlueprintReferences::FindNodeReferences(*Graph, Query))
		{
			References.Add(Match.Reference);
		}
		return References;
	}
END_DEFINE_SPEC(FBlueprintDslKismetOpsSpec)

void FBlueprintDslKismetOpsSpec::Define()
{
	BeforeEach([this]()
	{
		SetUpScratch();
	});
	AfterEach([this]()
	{
		if (Blueprint != nullptr)
		{
			/**
			 * CreateBlueprint applies RF_Standalone. Clear it so the Blueprint, generated class,
			 * and CDO can be collected after each test.
			 */
			Blueprint->ClearFlags(RF_Standalone);
		}
		if (ParentBlueprint != nullptr)
		{
			ParentBlueprint->ClearFlags(RF_Standalone);
		}
		Blueprint = nullptr;
		ParentBlueprint = nullptr;
		EventGraph = nullptr;
		Ops = nullptr;
		OwnedOps.Reset();
	});

	Describe(TEXT("GraphTier"), [this]()
	{
		It(TEXT("classifies and orders the target graphs"), [this]()
		{
			if (!Ready()) { return; }
			const TArray<FBlueprintDslGraphInfo> Infos = Ops->GetGraphInfos(Blueprint);
			if (!TestTrue(TEXT("at least two target graphs"), Infos.Num() >= 2))
			{
				return;
			}
			TestTrue(TEXT("main event page leads"), Infos[0].bMainEventGraph && !Infos[0].bFunctionGraph);
			TestEqual(TEXT("info name is the graph name"), Infos[0].Name, Infos[0].Graph->GetName());
			bool bHasConstructionScript = false;
			bool bSeenFunction = false;
			bool bOrdered = true;
			for (const FBlueprintDslGraphInfo& Info : Infos)
			{
				bHasConstructionScript |= Info.bFunctionGraph && Info.Name == TEXT("UserConstructionScript");
				if (Info.bFunctionGraph)
				{
					bSeenFunction = true;
				}
				else if (bSeenFunction)
				{
					bOrdered = false;
				}
			}
			TestTrue(TEXT("construction script classifies as a function graph"), bHasConstructionScript);
			TestTrue(TEXT("event pages precede function graphs"), bOrdered);
			TestEqual(TEXT("non-Blueprint asset yields none"), Ops->GetGraphInfos(EventGraph).Num(), 0);
		});

		It(TEXT("compiles a fresh Blueprint clean"), [this]()
		{
			if (!Ready()) { return; }
			const FBlueprintDslCompileResult Result = Ops->CompileBlueprint(Blueprint);
			TestTrue(FString::Printf(TEXT("compile op ran (%s)"), *Result.Error), Result.bSuccess);
			TestEqual(TEXT("no node errors"), Result.NodeErrors.Num(), 0);
		});

		It(TEXT("reports an error node as one single-line [Graph] diagnostic"), [this]()
		{
			if (!Ready()) { return; }
			// The checks read the compiler's English message text.
			BlueprintDslTest::FScopedEnglishMessages English;
			AddExpectedMessagePlain(TEXT("name conflicts with a native"), ELogVerbosity::Error,
				EAutomationExpectedMessageFlags::Contains, /*Occurrences*/ -1);
			// The conflict event copies GetOwner's return-param signature, a compiler warning.
			AddExpectedMessagePlain(TEXT("No value will be returned by reference"), ELogVerbosity::Warning,
				EAutomationExpectedMessageFlags::Contains, /*Occurrences*/ -1);
			// A custom event named after a native parent function is a deterministic node error.
			const FBlueprintDslNodeResult Event = Ops->CreateMemberNode(
				EventGraph, TEXT("Custom|Doomed"), EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
			TestTrue(FString::Printf(TEXT("event created (%s)"), *Event.Error), Event.bSuccess);
			UK2Node_CustomEvent* Custom = Cast<UK2Node_CustomEvent>(Event.Node);
			if (!TestNotNull(TEXT("custom event node"), Custom))
			{
				return;
			}
			Custom->Modify();
			Custom->CustomFunctionName = TEXT("GetOwner");
			const FBlueprintDslCompileResult Result = Ops->CompileBlueprint(Blueprint);
			TestTrue(FString::Printf(TEXT("compile op ran (%s)"), *Result.Error), Result.bSuccess);
			if (!TestEqual(TEXT("one diagnostic line"), Result.NodeErrors.Num(), 1))
			{
				return;
			}
			const FString& Line = Result.NodeErrors[0];
			TestTrue(FString::Printf(TEXT("line names the graph (got: %s)"), *Line),
				Line.StartsWith(FString::Printf(TEXT("[%s] \""), *EventGraph->GetName()), ESearchCase::CaseSensitive));
			TestTrue(TEXT("title and message are ':'-separated"), Line.Contains(TEXT("\": "), ESearchCase::CaseSensitive));
			TestTrue(TEXT("line carries the compiler message"),
				Line.Contains(TEXT("name conflicts with a native"), ESearchCase::CaseSensitive));
			TestFalse(TEXT("diagnostic is single-line"), Line.Contains(TEXT("\n")));
		});

		It(TEXT("collapses a multi-line compiler message into its diagnostic line"), [this]()
		{
			if (!Ready()) { return; }
			// The checks read the compiler's English message text.
			BlueprintDslTest::FScopedEnglishMessages English;
			AddExpectedMessagePlain(TEXT("Could not find a function named"), ELogVerbosity::Error,
				EAutomationExpectedMessageFlags::Contains, /*Occurrences*/ -1);
			// A call site whose function graph was deleted errors with a two-line message.
			UEdGraph* Helper = FBlueprintEditorUtils::CreateNewGraph(
				Blueprint, TEXT("Helper"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Helper, /*bIsUserCreated*/ true, nullptr);
			/**
			 * The event is created before the function lookup: node creation recompiles the
			 * skeleton class, which would invalidate an already-resolved UFunction.
			 */
			const FBlueprintDslNodeResult Runner = Ops->CreateMemberNode(
				EventGraph, TEXT("Custom|Runner"), EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
			TestTrue(FString::Printf(TEXT("runner event created (%s)"), *Runner.Error), Runner.bSuccess);
			TestEqual(TEXT("fresh function compiles clean"), Ops->CompileBlueprint(Blueprint).NodeErrors.Num(), 0);
			UClass* Skeleton = Blueprint->SkeletonGeneratedClass
				? Blueprint->SkeletonGeneratedClass : Blueprint->GeneratedClass;
			UFunction* HelperFn = Skeleton ? Skeleton->FindFunctionByName(TEXT("Helper")) : nullptr;
			if (!TestNotNull(TEXT("Helper resolves on the skeleton class"), HelperFn))
			{
				return;
			}
			FGraphNodeCreator<UK2Node_CallFunction> Creator(*EventGraph);
			UK2Node_CallFunction* Call = Creator.CreateNode();
			Call->SetFromFunction(HelperFn);
			Creator.Finalize();
			// Wire the call so pruning cannot skip its validation.
			const FBlueprintDslNodeInfo RunnerInfo = Ops->GetNodeInfo(Runner.Node);
			const FBlueprintDslNodeInfo CallInfo = Ops->GetNodeInfo(Call);
			const FBlueprintDslPinInfo* Then = PinOfType(RunnerInfo.OutputPins, ExecType);
			const FBlueprintDslPinInfo* ExecIn = PinOfType(CallInfo.InputPins, ExecType);
			if (!Then || !ExecIn)
			{
				return;
			}
			TestTrue(TEXT("call wired to the event"), Ops->ConnectPins(Then->PinId, ExecIn->PinId).bSuccess);
			TestTrue(TEXT("function graph removed"), Ops->DeleteGraph(Helper).bSuccess);
			const FBlueprintDslCompileResult Result = Ops->CompileBlueprint(Blueprint);
			TestTrue(FString::Printf(TEXT("compile op ran (%s)"), *Result.Error), Result.bSuccess);
			if (!TestEqual(TEXT("one diagnostic line"), Result.NodeErrors.Num(), 1))
			{
				return;
			}
			const FString& Line = Result.NodeErrors[0];
			TestTrue(FString::Printf(TEXT("line names the missing function (got: %s)"), *Line),
				Line.Contains(TEXT("Could not find a function named \"Helper\""), ESearchCase::CaseSensitive));
			TestTrue(TEXT("the message's second line folded in"), Line.Contains(TEXT("Make sure"), ESearchCase::CaseSensitive));
			TestFalse(TEXT("diagnostic is single-line"), Line.Contains(TEXT("\n")));
		});
	});

	Describe(TEXT("NodeTier"), [this]()
	{
		It(TEXT("returns the graph's nodes and tolerates a null graph"), [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* A = PrintString(0, 0);
			UEdGraphNode* B = PrintString(400, 0);
			const TArray<UEdGraphNode*> Nodes = Ops->GetNodes(EventGraph);
			TestEqual(TEXT("matches the graph's own node list"), Paths(Nodes), Paths(EventGraph->Nodes));
			const TArray<FString> Got = Paths(Nodes);
			TestTrue(TEXT("contains both created nodes"),
				A && B && Got.Contains(A->GetPathName()) && Got.Contains(B->GetPathName()));
			TestEqual(TEXT("null graph yields none"), Ops->GetNodes(nullptr).Num(), 0);
		});

		It(TEXT("rejects an unknown node type with the create guidance"), [this]()
		{
			if (!Ready()) { return; }
			const FBlueprintDslNodeResult Result = Ops->CreateNode(EventGraph, TEXT("No|SuchNodeType"), FIntPoint::ZeroValue);
			TestFalse(TEXT("create fails"), Result.bSuccess);
			TestTrue(FString::Printf(TEXT("error names the input (got: %s)"), *Result.Error),
				Result.Error.Contains(TEXT("No|SuchNodeType")));
		});

		It(TEXT("owner references pick between same-named overloads"), [this]()
		{
			if (!Ready()) { return; }
			/**
			 * Two engine functions share the display name Create Dynamic Material Instance
			 * (UKismetMaterialLibrary's static overload vs UPrimitiveComponent's member); the
			 * owner in the reference picks one. The static one has no Primitive Component self pin.
			 */
			const FBlueprintDslNodeResult Result = Ops->CreateNode(EventGraph,
				TEXT("KismetMaterialLibrary.CreateDynamicMaterialInstance"), FIntPoint::ZeroValue);
			TestTrue(FString::Printf(TEXT("static overload created (%s)"), *Result.Error), Result.bSuccess);
			bool bHasComponentSelf = false;
			for (const FBlueprintDslPinInfo& Pin : Ops->GetNodeInfo(Result.Node).InputPins)
			{
				bHasComponentSelf |= Pin.TypeId.Contains(TEXT("PrimitiveComponent Object Reference"));
			}
			TestFalse(TEXT("the static overload has no Primitive Component self pin"), bHasComponentSelf);

			const FBlueprintDslNodeResult Member = Ops->CreateNode(EventGraph,
				TEXT("PrimitiveComponent.CreateDynamicMaterialInstance"), FIntPoint(0, 300));
			TestTrue(FString::Printf(TEXT("member overload created (%s)"), *Member.Error), Member.bSuccess);
			bool bMemberSelf = false;
			for (const FBlueprintDslPinInfo& Pin : Ops->GetNodeInfo(Member.Node).InputPins)
			{
				bMemberSelf |= Pin.TypeId.Contains(TEXT("PrimitiveComponent Object Reference"));
			}
			TestTrue(TEXT("the member overload targets a Primitive Component"), bMemberSelf);
		});

		It(TEXT("a reference names the function even when a macro shares its name"), [this]()
		{
			if (!Ready()) { return; }
			/**
			 * '/Engine/EditorBlueprintResources/StandardMacros.IsValid' names the engine exec macro; the pure KismetSystemLibrary
			 * function is a member reference. The pure function's node has no exec pins at all.
			 */
			const FBlueprintDslNodeResult Result = Ops->CreateNode(EventGraph,
				TEXT("KismetSystemLibrary.IsValid"), FIntPoint::ZeroValue);
			TestTrue(FString::Printf(TEXT("reference create succeeds (%s)"), *Result.Error), Result.bSuccess);
			bool bHasExecIn = false;
			for (const FBlueprintDslPinInfo& Pin : Ops->GetNodeInfo(Result.Node).InputPins)
			{
				bHasExecIn |= Pin.TypeId == ExecType;
			}
			TestFalse(TEXT("the pure IsValid has no exec pins"), bHasExecIn);

			const FBlueprintDslNodeResult Macro = Ops->CreateNode(EventGraph,
				TEXT("/Engine/EditorBlueprintResources/StandardMacros.IsValid"), FIntPoint(0, 300));
			TestTrue(FString::Printf(TEXT("macro create succeeds (%s)"), *Macro.Error), Macro.bSuccess);
			bool bMacroExec = false;
			for (const FBlueprintDslPinInfo& Pin : Ops->GetNodeInfo(Macro.Node).InputPins)
			{
				bMacroExec |= Pin.TypeId == ExecType;
			}
			TestTrue(TEXT("the macro keeps its exec pins"), bMacroExec);
		});

		It(TEXT("builds full node infos and round-trips the note ops"), [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Node = PrintString(120, 340);
			FBlueprintDslNodeInfo Info = Ops->GetNodeInfo(Node);
			TestEqual(TEXT("type id"), Info.TypeId, FString(PrintStringType));
			TestTrue(TEXT("info carries the node"), Info.Node == Node);
			TestEqual(TEXT("position"), Info.Position, FIntPoint(120, 340));
			TestTrue(TEXT("title is non-empty"), !Info.Title.IsEmpty());
			TestNotNull(TEXT("has an exec input"), PinOfType(Info.InputPins, ExecType));
			for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
			{
				TestTrue(TEXT("input pin refs carry the node"), Pin.PinId.Node == Node && Pin.PinId.Direction == EGPD_Input);
			}
			for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
			{
				TestTrue(TEXT("output pin refs carry the node"), Pin.PinId.Node == Node && Pin.PinId.Direction == EGPD_Output);
			}
			TestEqual(TEXT("fresh node has no note"), Info.Note, FString());
			TestFalse(TEXT("fresh bubble unpinned"), Info.bNotePinned);
			TestTrue(TEXT("SetNodeNote"), Ops->SetNodeNote(Node, TEXT("hi from the seam")).bSuccess);
			TestTrue(TEXT("SetNodeNotePinned"), Ops->SetNodeNotePinned(Node, true).bSuccess);
			Info = Ops->GetNodeInfo(Node);
			TestEqual(TEXT("note round trip"), Info.Note, FString(TEXT("hi from the seam")));
			TestTrue(TEXT("pinned round trip"), Info.bNotePinned);
			TestEqual(TEXT("null node yields default info"), Ops->GetNodeInfo(nullptr).TypeId, FString());
		});

		It(TEXT("batches node infos in input order"), [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* A = PrintString(0, 0);
			UEdGraphNode* B = PrintString(400, 0);
			const TArray<FBlueprintDslNodeInfo> Infos = Ops->GetNodeInfos({ A, B });
			TestEqual(TEXT("one info per input"), Infos.Num(), 2);
			TestTrue(TEXT("order preserved"), Infos.Num() == 2 && Infos[0].Node == A && Infos[1].Node == B);
		});

		It(TEXT("sets a pin's default value"), [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Node = PrintString();
			// PinOfType returns a pointer into this value, so keep it alive through the write.
			FBlueprintDslNodeInfo Info = Ops->GetNodeInfo(Node);
			const FBlueprintDslPinInfo* StringPin = PinOfType(Info.InputPins, TEXT("String"));
			if (!StringPin)
			{
				return;
			}
			const FBlueprintDslOpResult Result = Ops->SetPinValue(StringPin->PinId, TEXT("hello from the seam"));
			TestTrue(FString::Printf(TEXT("SetPinValue succeeds (%s)"), *Result.Error), Result.bSuccess);
			Info = Ops->GetNodeInfo(Node);
			StringPin = PinOfType(Info.InputPins, TEXT("String"));
			TestTrue(TEXT("value round trip"), StringPin && StringPin->Value == TEXT("hello from the seam"));
		});

		It(TEXT("rejects a pin value the schema refuses instead of reporting success"), [this]()
		{
			/**
			 * TrySetDefaultValue preserves the previous value on rejection, so the operation
			 * must report the rejection explicitly.
			 */
			if (!Ready()) { return; }
			UEdGraphNode* Node = PrintString();
			FBlueprintDslNodeInfo Info = Ops->GetNodeInfo(Node);
			const FBlueprintDslPinInfo* Duration = nullptr;
			for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
			{
				if (Pin.Name == TEXT("Duration"))
				{
					Duration = &Pin;
					break;
				}
			}
			if (!TestNotNull(TEXT("PrintString has a Duration pin"), Duration))
			{
				return;
			}
			check(Duration);
			const FString Before = Duration->Value;
			const FBlueprintDslOpResult Rejected = Ops->SetPinValue(Duration->PinId, TEXT("not a number"));
			TestFalse(TEXT("a non-numeric value on a float pin fails"), Rejected.bSuccess);
			TestTrue(FString::Printf(TEXT("the error names the write (%s)"), *Rejected.Error),
				Rejected.Error.Contains(TEXT("Could not set value")));
			Info = Ops->GetNodeInfo(Node);
			bool bFound = false;
			for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
			{
				if (Pin.Name == TEXT("Duration"))
				{
					bFound = true;
					TestEqual(TEXT("the pin keeps its prior value"), Pin.Value, Before);
					const FBlueprintDslOpResult Applied = Ops->SetPinValue(Pin.PinId, TEXT("2.5"));
					TestTrue(FString::Printf(TEXT("a numeric value still applies (%s)"), *Applied.Error),
						Applied.bSuccess);
					break;
				}
			}
			TestTrue(TEXT("Duration pin still present after the rejected write"), bFound);
		});

		It(TEXT("clears an object pin with the empty string, normalizes a stale zero, and refuses other numbers"), [this]()
		{
			/**
			 * An unconnected object pin holds no string at all. K2 rejects every string default
			 * on one, so the empty string is the only value a read can emit and a write replay.
			 */
			if (!Ready()) { return; }
			FEdGraphPinType ActorType;
			ActorType.PinCategory = UEdGraphSchema_K2::PC_Object;
			ActorType.PinSubCategoryObject = AActor::StaticClass();
			if (!TestTrue(TEXT("object member variable added"),
				FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("OpsActorVar"), ActorType)))
			{
				return;
			}
			const FBlueprintDslNodeResult Set = Ops->CreateMemberNode(
				EventGraph, TEXT("self.OpsActorVar"), EBpMemberOpKind::Set, FIntPoint::ZeroValue);
			if (!TestTrue(FString::Printf(TEXT("object setter created (%s)"), *Set.Error), Set.bSuccess))
			{
				return;
			}
			FBlueprintDslNodeInfo Info = Ops->GetNodeInfo(Set.Node);
			const FBlueprintDslPinInfo* ValuePin = nullptr;
			for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
			{
				if (Pin.TypeId.EndsWith(TEXT("Object Reference"), ESearchCase::CaseSensitive))
				{
					ValuePin = &Pin;
					break;
				}
			}
			if (!TestNotNull(TEXT("the setter has an object value pin"), ValuePin))
			{
				return;
			}
			check(ValuePin);
			TestTrue(TEXT("an unset object pin reads back empty"), ValuePin->Value.IsEmpty());
			// Stored null spellings normalize to the empty reference default; other invalid text fails.
			const FBlueprintDslOpResult Numeric = Ops->SetPinValue(ValuePin->PinId, TEXT("0"));
			TestTrue(FString::Printf(TEXT("a stale 0 normalizes to empty (%s)"), *Numeric.Error), Numeric.bSuccess);
			const FBlueprintDslOpResult Other = Ops->SetPinValue(ValuePin->PinId, TEXT("7"));
			TestFalse(TEXT("another number is refused on an object pin"), Other.bSuccess);
			const FBlueprintDslOpResult Cleared = Ops->SetPinValue(ValuePin->PinId, FString());
			TestTrue(FString::Printf(TEXT("the empty string applies (%s)"), *Cleared.Error), Cleared.bSuccess);
		});

		It(TEXT("retypes a promoted operator pin so a scalar literal fits beside a vector"), [this]()
		{
			/** Wiring the vector first promotes both operands to Vector. Retyping the other pin for
			 * the scalar selects the mixed Vector-by-Float overload. */
			if (!Ready()) { return; }
			FEdGraphPinType VectorType;
			VectorType.PinCategory = UEdGraphSchema_K2::PC_Struct;
			VectorType.PinSubCategoryObject = TBaseStructure<FVector>::Get();
			if (!TestTrue(TEXT("vector member variable added"),
				FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("OpsVectorVar"), VectorType)))
			{
				return;
			}
			const FBlueprintDslNodeResult Getter = Ops->CreateNode(
				EventGraph, TEXT("self.OpsVectorVar"), FIntPoint::ZeroValue);
			const FBlueprintDslNodeResult Multiply = Ops->CreateNode(
				EventGraph, TEXT("Utilities|Operators|Multiply"), FIntPoint(400, 0));
			if (!TestTrue(FString::Printf(TEXT("vector getter created (%s)"), *Getter.Error), Getter.bSuccess)
				|| !TestTrue(FString::Printf(TEXT("multiply created (%s)"), *Multiply.Error), Multiply.bSuccess))
			{
				return;
			}
			// Named locals: the pin lookups below return pointers into these infos.
			const FBlueprintDslNodeInfo GetterInfo = Ops->GetNodeInfo(Getter.Node);
			FBlueprintDslNodeInfo MultiplyInfo = Ops->GetNodeInfo(Multiply.Node);
			const FBlueprintDslPinInfo* PinA = PinNamed(MultiplyInfo.InputPins, TEXT("A"));
			if (!TestTrue(TEXT("multiply has an A input and the getter an output"),
				PinA != nullptr && GetterInfo.OutputPins.Num() > 0))
			{
				return;
			}
			check(PinA);
			const FBlueprintDslOpResult Wired = Ops->ConnectPins(GetterInfo.OutputPins[0].PinId, PinA->PinId);
			if (!TestTrue(FString::Printf(TEXT("the vector wires into A (%s)"), *Wired.Error), Wired.bSuccess))
			{
				return;
			}
			// Connecting A promoted B to Vector as well, which is what rejects the scalar.
			MultiplyInfo = Ops->GetNodeInfo(Multiply.Node);
			const FBlueprintDslPinInfo* PinB = PinNamed(MultiplyInfo.InputPins, TEXT("B"));
			if (!TestNotNull(TEXT("multiply still has a B input"), PinB))
			{
				return;
			}
			TestFalse(TEXT("a scalar is refused on the promoted B pin"),
				Ops->SetPinValue(PinB->PinId, TEXT("2.0")).bSuccess);
			const FBlueprintDslBoolResult Retyped = Ops->RetypePinForValue(PinB->PinId, TEXT("2.0"));
			TestTrue(FString::Printf(TEXT("retype ran (%s)"), *Retyped.Error), Retyped.bSuccess);
			if (!TestTrue(TEXT("the operator reports B as retyped"), Retyped.bValue))
			{
				return;
			}
			// Retyping reshapes the node, so find B again before writing.
			MultiplyInfo = Ops->GetNodeInfo(Multiply.Node);
			PinB = PinNamed(MultiplyInfo.InputPins, TEXT("B"));
			if (!TestNotNull(TEXT("B survives the retype"), PinB))
			{
				return;
			}
			TestTrue(TEXT("the scalar now applies"), Ops->SetPinValue(PinB->PinId, TEXT("2.0")).bSuccess);
			// The retype must reselect the mixed overload, not drop the vector operand.
			const FBlueprintDslNodeInfo FinalInfo = Ops->GetNodeInfo(Multiply.Node);
			const FBlueprintDslPinInfo* FinalA = PinNamed(FinalInfo.InputPins, TEXT("A"));
			TestTrue(TEXT("A keeps its vector connection"),
				FinalA != nullptr && FinalA->ConnectedPins.Num() == 1);
		});

		It(TEXT("retypes a scalar-locked operand so a vector literal fits beside a float"), [this]()
		{
			/** The reverse of the case above and the shape real content holds: the float wire lands
			 * first and locks both operands to float, then the other operand's literal is a vector
			 * tuple. The tuple spells a Vector, and the mixed overload keeps the float wire. */
			if (!Ready()) { return; }
			FEdGraphPinType FloatType;
			FloatType.PinCategory = UEdGraphSchema_K2::PC_Real;
			FloatType.PinSubCategory = UEdGraphSchema_K2::PC_Double;
			if (!TestTrue(TEXT("float member variable added"),
				FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("OpsFloatVar"), FloatType)))
			{
				return;
			}
			const FBlueprintDslNodeResult Getter = Ops->CreateNode(
				EventGraph, TEXT("self.OpsFloatVar"), FIntPoint::ZeroValue);
			const FBlueprintDslNodeResult Multiply = Ops->CreateNode(
				EventGraph, TEXT("Utilities|Operators|Multiply"), FIntPoint(400, 0));
			if (!TestTrue(FString::Printf(TEXT("float getter created (%s)"), *Getter.Error), Getter.bSuccess)
				|| !TestTrue(FString::Printf(TEXT("multiply created (%s)"), *Multiply.Error), Multiply.bSuccess))
			{
				return;
			}
			const FBlueprintDslNodeInfo GetterInfo = Ops->GetNodeInfo(Getter.Node);
			FBlueprintDslNodeInfo MultiplyInfo = Ops->GetNodeInfo(Multiply.Node);
			const FBlueprintDslPinInfo* PinA = PinNamed(MultiplyInfo.InputPins, TEXT("A"));
			if (!TestTrue(TEXT("multiply has an A input and the getter an output"),
				PinA != nullptr && GetterInfo.OutputPins.Num() > 0))
			{
				return;
			}
			check(PinA);
			const FBlueprintDslOpResult Wired = Ops->ConnectPins(GetterInfo.OutputPins[0].PinId, PinA->PinId);
			if (!TestTrue(FString::Printf(TEXT("the float wires into A (%s)"), *Wired.Error), Wired.bSuccess))
			{
				return;
			}
			MultiplyInfo = Ops->GetNodeInfo(Multiply.Node);
			const FBlueprintDslPinInfo* PinB = PinNamed(MultiplyInfo.InputPins, TEXT("B"));
			if (!TestNotNull(TEXT("multiply still has a B input"), PinB))
			{
				return;
			}
			const FString Tuple = TEXT("0.000000,0.000000,-4500.000000");
			TestFalse(TEXT("a vector tuple is refused on the float-locked B pin"),
				Ops->SetPinValue(PinB->PinId, Tuple).bSuccess);
			const FBlueprintDslBoolResult Retyped = Ops->RetypePinForValue(PinB->PinId, FString(), TBaseStructure<FVector>::Get());
			TestTrue(FString::Printf(TEXT("retype ran (%s)"), *Retyped.Error), Retyped.bSuccess);
			if (!TestTrue(TEXT("the operator reports B as retyped"), Retyped.bValue))
			{
				return;
			}
			MultiplyInfo = Ops->GetNodeInfo(Multiply.Node);
			PinB = PinNamed(MultiplyInfo.InputPins, TEXT("B"));
			if (!TestNotNull(TEXT("B survives the retype"), PinB))
			{
				return;
			}
			TestTrue(TEXT("the vector tuple now applies"), Ops->SetPinValue(PinB->PinId, Tuple).bSuccess);
			const FBlueprintDslPinInfo* FinalA = PinNamed(MultiplyInfo.InputPins, TEXT("A"));
			TestTrue(TEXT("A keeps its float connection"),
				FinalA != nullptr && FinalA->ConnectedPins.Num() == 1);
		});

		It(TEXT("never reports a retype that dropped the other operand"), [this]()
		{
			/** Retyping either operand reselects the whole overload and may silently drop an
			 * incompatible link. The operation must preserve the link or report failure. */
			if (!Ready()) { return; }
			FEdGraphPinType VectorType;
			VectorType.PinCategory = UEdGraphSchema_K2::PC_Struct;
			VectorType.PinSubCategoryObject = TBaseStructure<FVector>::Get();
			if (!TestTrue(TEXT("vector member variable added"),
				FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("ScalarFirstVec"), VectorType)))
			{
				return;
			}
			const FBlueprintDslNodeResult Getter = Ops->CreateNode(
				EventGraph, TEXT("self.ScalarFirstVec"), FIntPoint::ZeroValue);
			const FBlueprintDslNodeResult Multiply = Ops->CreateNode(
				EventGraph, TEXT("Utilities|Operators|Multiply"), FIntPoint(400, 0));
			if (!TestTrue(FString::Printf(TEXT("getter created (%s)"), *Getter.Error), Getter.bSuccess)
				|| !TestTrue(FString::Printf(TEXT("multiply created (%s)"), *Multiply.Error), Multiply.bSuccess))
			{
				return;
			}
			const FBlueprintDslNodeInfo GetterInfo = Ops->GetNodeInfo(Getter.Node);
			FBlueprintDslNodeInfo MultiplyInfo = Ops->GetNodeInfo(Multiply.Node);
			// The vector goes to B this time, leaving A as the pin a scalar literal must occupy.
			const FBlueprintDslPinInfo* PinB = PinNamed(MultiplyInfo.InputPins, TEXT("B"));
			if (!TestTrue(TEXT("multiply has a B input and the getter an output"),
				PinB != nullptr && GetterInfo.OutputPins.Num() > 0))
			{
				return;
			}
			check(PinB);
			if (!TestTrue(TEXT("the vector wires into B"),
				Ops->ConnectPins(GetterInfo.OutputPins[0].PinId, PinB->PinId).bSuccess))
			{
				return;
			}
			MultiplyInfo = Ops->GetNodeInfo(Multiply.Node);
			const FBlueprintDslPinInfo* PinA = PinNamed(MultiplyInfo.InputPins, TEXT("A"));
			if (!TestNotNull(TEXT("multiply still has an A input"), PinA))
			{
				return;
			}
			const FBlueprintDslBoolResult Retyped = Ops->RetypePinForValue(PinA->PinId, TEXT("2.0"));

			const FBlueprintDslNodeInfo After = Ops->GetNodeInfo(Multiply.Node);
			const FBlueprintDslPinInfo* AfterB = nullptr;
			for (const FBlueprintDslPinInfo& Pin : After.InputPins)
			{
				if (Pin.Name == TEXT("B"))
				{
					AfterB = &Pin;
					break;
				}
			}
			const bool bOperandKept = AfterB != nullptr && AfterB->ConnectedPins.Num() == 1;
			if (Retyped.bSuccess)
			{
				// Reported a usable retype, so the vector operand must still be connected.
				TestTrue(TEXT("a reported retype kept the vector operand"),
					!Retyped.bValue || bOperandKept);
			}
			else
			{
				// Refused, which is the other acceptable outcome; the reason must name the drop.
				TestFalse(TEXT("a refusal reports no retype"), Retyped.bValue);
				TestTrue(FString::Printf(TEXT("the error explains the disconnection (%s)"), *Retyped.Error),
					Retyped.Error.Contains(TEXT("disconnected")));
			}
		});

		It(TEXT("refuses a struct value the compiler could not import"), [this]()
		{
			/**
			 * The schema validates only a few named struct types and waves the rest through, so a
			 * scalar on a Vector2D pin reads as a valid default and only fails when the Blueprint
			 * compiles. A write must learn that at the write.
			 */
			if (!Ready()) { return; }
			FEdGraphPinType Vector2DType;
			Vector2DType.PinCategory = UEdGraphSchema_K2::PC_Struct;
			Vector2DType.PinSubCategoryObject = TBaseStructure<FVector2D>::Get();
			if (!TestTrue(TEXT("vector2d member variable added"),
				FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("ImportVec2"), Vector2DType)))
			{
				return;
			}
			const FBlueprintDslNodeResult Set = Ops->CreateMemberNode(
				EventGraph, TEXT("self.ImportVec2"), EBpMemberOpKind::Set, FIntPoint::ZeroValue);
			if (!TestTrue(FString::Printf(TEXT("setter created (%s)"), *Set.Error), Set.bSuccess))
			{
				return;
			}
			const FBlueprintDslNodeInfo Info = Ops->GetNodeInfo(Set.Node);
			const FBlueprintDslPinInfo* ValuePin = PinNamed(Info.InputPins, TEXT("ImportVec2"));
			if (!TestNotNull(TEXT("the setter has a Vector2D value pin"), ValuePin))
			{
				return;
			}
			const FBlueprintDslOpResult Scalar = Ops->SetPinValue(ValuePin->PinId, TEXT("0.5"));
			TestFalse(TEXT("a bare scalar is refused on a Vector2D pin"), Scalar.bSuccess);
			const FBlueprintDslOpResult Proper = Ops->SetPinValue(ValuePin->PinId, TEXT("(X=1.000,Y=2.000)"));
			TestTrue(FString::Printf(TEXT("a real Vector2D applies (%s)"), *Proper.Error), Proper.bSuccess);
		});

		It(TEXT("leaves a pin alone when no conversion applies"), [this]()
		{
			// A plain function call keeps the pin types it was created with.
			if (!Ready()) { return; }
			UEdGraphNode* Node = PrintString();
			const FBlueprintDslNodeInfo Info = Ops->GetNodeInfo(Node);
			const FBlueprintDslPinInfo* StringPin = PinOfType(Info.InputPins, TEXT("String"));
			if (!TestNotNull(TEXT("PrintString has a String pin"), StringPin))
			{
				return;
			}
			const FBlueprintDslBoolResult Retyped = Ops->RetypePinForValue(StringPin->PinId, TEXT("7"));
			TestTrue(FString::Printf(TEXT("retype ran (%s)"), *Retyped.Error), Retyped.bSuccess);
			TestFalse(TEXT("a non-operator node reports no conversion"), Retyped.bValue);
		});

		It(TEXT("connects and disconnects with pin identity intact"), [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* A = PrintString(0, 0);
			UEdGraphNode* B = PrintString(400, 0);
			// PinOfType returns pointers into these values, so both must outlive the connection.
			FBlueprintDslNodeInfo AInfo = Ops->GetNodeInfo(A);
			const FBlueprintDslNodeInfo BInfo = Ops->GetNodeInfo(B);
			const FBlueprintDslPinInfo* AOut = PinOfType(AInfo.OutputPins, ExecType);
			const FBlueprintDslPinInfo* BIn = PinOfType(BInfo.InputPins, ExecType);
			if (!AOut || !BIn)
			{
				return;
			}
			const FBlueprintDslPinRef AOutRef = AOut->PinId;
			const FBlueprintDslPinRef BInRef = BIn->PinId;
			const FBlueprintDslOpResult Wired = Ops->ConnectPins(AOutRef, BInRef);
			TestTrue(FString::Printf(TEXT("connect succeeds (%s)"), *Wired.Error), Wired.bSuccess);
			AInfo = Ops->GetNodeInfo(A);
			AOut = PinOfType(AInfo.OutputPins, ExecType);
			if (!TestTrue(TEXT("one connection listed"), AOut && AOut->ConnectedPins.Num() == 1))
			{
				return;
			}
			check(AOut);
			TestTrue(TEXT("connection names the destination node"), AOut->ConnectedPins[0].Node == B);
			TestEqual(TEXT("connection carries the destination index id"), AOut->ConnectedPins[0].IndexId, BInRef.IndexId);
			const FBlueprintDslOpResult Cut = Ops->DisconnectPins(AOutRef, BInRef);
			TestTrue(FString::Printf(TEXT("disconnect succeeds (%s)"), *Cut.Error), Cut.bSuccess);
			AInfo = Ops->GetNodeInfo(A);
			AOut = PinOfType(AInfo.OutputPins, ExecType);
			TestTrue(TEXT("no connections after disconnect"), AOut && AOut->ConnectedPins.Num() == 0);
		});

		It(TEXT("answers fresh type pins and refuses an unknown type"), [this]()
		{
			if (!Ready()) { return; }
			const FBlueprintDslNodeInfoResult Result = Ops->GetNodeTypePins(EventGraph, PrintStringType);
			TestTrue(FString::Printf(TEXT("GetNodeTypePins succeeds (%s)"), *Result.Error), Result.bSuccess);
			TestNull(TEXT("template info has no live node"), Result.NodeInfo.Node);
			bool bHasExec = false, bHasString = false;
			for (const FBlueprintDslPinInfo& Pin : Result.NodeInfo.InputPins)
			{
				bHasExec |= Pin.TypeId == ExecType;
				bHasString |= Pin.TypeId == TEXT("String");
			}
			TestTrue(TEXT("template carries the exec and String inputs"), bHasExec && bHasString);
			const FBlueprintDslNodeInfoResult Unknown = Ops->GetNodeTypePins(EventGraph, TEXT("No|SuchNodeType"));
			TestFalse(TEXT("unknown type fails"), Unknown.bSuccess);
			TestTrue(TEXT("unknown type carries error text"), !Unknown.Error.IsEmpty());
		});

		It(TEXT("answers a reference that resolves to nothing with the references like it"), [this]()
		{
			if (!Ready()) { return; }
			const FBlueprintDslNodeResult Result = Ops->CreateNode(EventGraph, TEXT("KismetSystemLibrary.PrintStrin"), FIntPoint::ZeroValue);
			TestFalse(TEXT("create fails"), Result.bSuccess);
			const FString Hint = Ops->SimilarReferencesHint(EventGraph, TEXT("KismetSystemLibrary.PrintStrin"));
			TestTrue(FString::Printf(TEXT("the hint lists the palette's reference (got: %s)"), *Hint),
				Hint.Contains(FString::Printf(TEXT("`%s`"), PrintStringType), ESearchCase::CaseSensitive));
			TestTrue(TEXT("a text the palette lists nothing like has no hint"), Ops->SimilarReferencesHint(EventGraph, TEXT("NoSuch|NodeType")).IsEmpty());
		});

		It(TEXT("still creates a function only another Blueprint declares"), [this]()
		{
			/** Deferring an unrelated Blueprint's action must not lose it: when no self-callable
			 * owner exists it is the only candidate. */
			if (!Ready()) { return; }
			TUniquePtr<FPalettedBlueprint> SiblingScratch;
			TUniquePtr<FPalettedBlueprint> SelfScratch;
			UEdGraph* SiblingPage = nullptr;
			UEdGraph* SelfPage = nullptr;
			if (MakePalettedWithFunction(TEXT("/Temp/GraphDslOpsForeignOnlySib"), TEXT("ForeignSibBP"),
					TEXT("OnlyOnTheSibling"), SiblingScratch, SiblingPage) == nullptr
				|| MakePalettedWithFunction(TEXT("/Temp/GraphDslOpsForeignOnlySelf"), TEXT("ForeignSelfBP"),
					TEXT("Unrelated"), SelfScratch, SelfPage) == nullptr)
			{
				return;
			}
			const TArray<FString> Found = FindReferences(SelfPage, TEXT("OnlyOnTheSibling"));
			if (!TestTrue(FString::Printf(TEXT("the sibling's function is offered (%s)"), *FString::Join(Found, TEXT(", "))),
				Found.Num() > 0))
			{
				return;
			}
			const FBlueprintDslNodeResult Call = Ops->CreateNode(
				SelfPage, Found[0], FIntPoint::ZeroValue);
			TestTrue(FString::Printf(TEXT("call created from id \"%s\" (%s)"), *Found[0], *Call.Error),
				Call.bSuccess);
		});

		It(TEXT("re-registers a Blueprint the action database has dropped"), [this]()
		{
			/** Commandlets do not tick the asset-registry event that registers a new Blueprint's
			 *  actions. Clearing this entry reproduces that window and guards against resolving a
			 *  same-named function from another asset. */
			if (!Ready()) { return; }
			TUniquePtr<FPalettedBlueprint> Scratch;
			UEdGraph* Page = nullptr;
			UBlueprint* Owner = MakePalettedWithFunction(TEXT("/Temp/GraphDslOpsDroppedEntry"),
				TEXT("DroppedEntryBP"), TEXT("OwnFunction"), Scratch, Page);
			if (Owner == nullptr)
			{
				return;
			}
			FBlueprintActionDatabase::Get().ClearAssetActions(Owner);
			const TArray<FString> Found = FindReferences(Page, TEXT("OwnFunction"));
			if (!TestTrue(FString::Printf(TEXT("a dropped Blueprint's function is still offered (%s)"), *FString::Join(Found, TEXT(", "))),
				Found.Num() > 0))
			{
				return;
			}
			// Clear again so the create path performs its own re-registration.
			FBlueprintActionDatabase::Get().ClearAssetActions(Owner);
			const FBlueprintDslNodeResult Call = Ops->CreateNode(
				Page, Found[0], FIntPoint::ZeroValue);
			TestTrue(FString::Printf(TEXT("call created from id \"%s\" (%s)"), *Found[0], *Call.Error),
				Call.bSuccess);
		});

		It(TEXT("resolves a self reference on the skeleton whatever the palette holds"), [this]()
		{
			// self.X resolves on the skeleton and cannot be captured by a same-named foreign member.
			if (!Ready()) { return; }
			TUniquePtr<FPalettedBlueprint> ForeignScratch;
			TUniquePtr<FPalettedBlueprint> SelfScratch;
			UEdGraph* ForeignPage = nullptr;
			UEdGraph* SelfPage = nullptr;
			UBlueprint* Self = MakePalettedWithFunction(TEXT("/Temp/GraphDslOpsIdShapeSelf"),
				TEXT("IdShapeSelfBP"), TEXT("SharedName"), SelfScratch, SelfPage, TEXT("Shared"));
			if (Self == nullptr
				|| MakePalettedWithFunction(TEXT("/Temp/GraphDslOpsIdShapeForeign"), TEXT("IdShapeForeignBP"),
					TEXT("SharedName"), ForeignScratch, ForeignPage, TEXT("Shared")) == nullptr)
			{
				return;
			}

			const FBlueprintDslNodeResult Call = Ops->CreateNode(
				SelfPage, TEXT("self.SharedName"), FIntPoint::ZeroValue);
			if (!TestTrue(FString::Printf(TEXT("call created (%s)"), *Call.Error), Call.bSuccess))
			{
				return;
			}
			const UK2Node_CallFunction* AsCall = Cast<UK2Node_CallFunction>(Call.Node);
			const UFunction* Target = AsCall ? AsCall->GetTargetFunction() : nullptr;
			if (!TestNotNull(TEXT("the call resolved a target function"), Target))
			{
				return;
			}
			check(Target);
			UClass* const Owner = Target->GetOwnerClass();
			const UClass* Skeleton = Self->SkeletonGeneratedClass;
			TestTrue(FString::Printf(TEXT("owner \"%s\" is a class this Blueprint (%s) is"),
				Owner ? *Owner->GetPathName() : TEXT("<null>"),
				Skeleton ? *Skeleton->GetPathName() : TEXT("<no skeleton>")),
				Owner != nullptr && Skeleton != nullptr && Skeleton->IsChildOf(Owner));
			// The read spells the same reference back.
			TestEqual(TEXT("the node reads back as the self reference"),
				Ops->GetNodeInfo(Call.Node).TypeId, FString(TEXT("self.SharedName")));
		});

		It(TEXT("fails a self reference loudly when no such member exists"), [this]()
		{
			// A reference resolves only on the named class; a miss must not fall back to the palette.
			if (!Ready()) { return; }
			const FBlueprintDslNodeResult Call = Ops->CreateNode(
				EventGraph, TEXT("self.NoSuchMemberAnywhere"), FIntPoint::ZeroValue);
			TestFalse(TEXT("create fails"), Call.bSuccess);
			TestTrue(FString::Printf(TEXT("error names the member and the scope (got: %s)"), *Call.Error),
				Call.Error.Contains(TEXT("NoSuchMemberAnywhere"), ESearchCase::CaseSensitive)
					&& Call.Error.Contains(TEXT("names no function"), ESearchCase::CaseSensitive));
		});

		It(TEXT("resolves a self reference to the nearest declaration of a shared native name"), [this]()
		{
			if (!Ready()) { return; }
			/** CheatManager and CheatManagerExtension both declare GetPlayerController under the
			 *  display name Get Player Controller. A self reference on an extension Blueprint must
			 *  bind the extension's declaration, and the read must spell the same reference. */
			const TUniquePtr<FPalettedBlueprint> Scratch = MakeUnique<FPalettedBlueprint>(
				TEXT("/Temp/GraphDslOpsCheatExt"), TEXT("CheatExtBP"), UCheatManagerExtension::StaticClass());
			UBlueprint* Owner = Scratch->Asset;
			if (!TestNotNull(TEXT("cheat extension Blueprint created"), Owner))
			{
				return;
			}
			const TArray<FBlueprintDslGraphInfo> Infos = Ops->GetGraphInfos(Owner);
			if (!TestTrue(TEXT("extension Blueprint has an event page"), Infos.Num() > 0))
			{
				return;
			}
			UEdGraph* Page = Infos[0].Graph;

			const FBlueprintDslNodeResult Call = Ops->CreateNode(
				Page, TEXT("self.GetPlayerController"), FIntPoint::ZeroValue);
			if (!TestTrue(FString::Printf(TEXT("call created (%s)"), *Call.Error), Call.bSuccess))
			{
				return;
			}
			const UK2Node_CallFunction* AsCall = Cast<UK2Node_CallFunction>(Call.Node);
			const UFunction* Target = AsCall ? AsCall->GetTargetFunction() : nullptr;
			TestTrue(TEXT("the call binds the extension's declaration"),
				Target != nullptr && Target->GetOwnerClass() == UCheatManagerExtension::StaticClass());
			TestEqual(TEXT("the node reads back as the self reference"),
				Ops->GetNodeInfo(Call.Node).TypeId, FString(TEXT("self.GetPlayerController")));
		});

		It(TEXT("resets a node for reuse through the editor's default-change path, so a type-determining input retypes its output"), [this]()
		{
			if (!Ready()) { return; }
			const FBlueprintDslNodeResult Call = Ops->CreateNode(EventGraph, TEXT("GameplayStatics.GetActorOfClass"), FIntPoint::ZeroValue);
			if (!TestTrue(FString::Printf(TEXT("call created (%s)"), *Call.Error), Call.bSuccess))
			{
				return;
			}
			UEdGraphPin* ClassPin = Call.Node->FindPin(TEXT("ActorClass"), EGPD_Input);
			const UEdGraphPin* Result = Call.Node->FindPin(UEdGraphSchema_K2::PN_ReturnValue, EGPD_Output);
			if (!TestNotNull(TEXT("the class input"), ClassPin) || !TestNotNull(TEXT("the result"), Result))
			{
				return;
			}
			const UObject* FreshType = Result->PinType.PinSubCategoryObject.Get();
			GetDefault<UEdGraphSchema_K2>()->TrySetDefaultObject(*ClassPin, APawn::StaticClass());
			if (!TestTrue(TEXT("the class retypes the result"), Result->PinType.PinSubCategoryObject.Get() == APawn::StaticClass()))
			{
				return;
			}
			const FBlueprintDslOpResult Reset = Ops->ResetNodeForReuse(Call.Node);
			TestTrue(FString::Printf(TEXT("reset ran (%s)"), *Reset.Error), Reset.bSuccess);
			Result = Call.Node->FindPin(UEdGraphSchema_K2::PN_ReturnValue, EGPD_Output);
			TestTrue(TEXT("the result is typed as a fresh node's"), Result && Result->PinType.PinSubCategoryObject.Get() == FreshType);
		});

		It(TEXT("grows a details-panel compare node through its reflected pin count"), [this]()
		{
			if (!Ready()) { return; }
		/** GameplayTags multi-compares grow through NumberOfPins, not IK2Node_AddPinInterface.
		 *  Without growth, the third positional argument would land on the interface pin. */
			// No reference names this node, so it is placed the way the editor's menu places it.
			UClass* CompareClass = FindFirstObject<UClass>(TEXT("GameplayTagsK2Node_MultiCompareGameplayTagAssetInterfaceSingleTags"), EFindFirstObjectOptions::NativeFirst);
			if (!TestNotNull(TEXT("the GameplayTagsEditor compare class"), CompareClass))
			{
				return;
			}
			UEdGraphNode* Compare = UBlueprintNodeSpawner::Create(CompareClass)->Invoke(EventGraph, IBlueprintNodeBinder::FBindingSet(), FVector2D::ZeroVector);
			if (!TestNotNull(TEXT("compare created"), Compare))
			{
				return;
			}
			auto InputNames = [](const UEdGraphNode* Node)
			{
				TArray<FString> Names;
				for (const UEdGraphPin* Pin : Node->Pins)
				{
					if (Pin->Direction == EGPD_Input)
					{
						Names.Add(Pin->PinName.ToString());
					}
				}
				return Names;
			};
			const int32 Base = InputNames(Compare).Num();
			const FBlueprintDslBoolResult Grow = Ops->GrowNodePin(Compare);
			TestTrue(FString::Printf(TEXT("grow ran (%s)"), *Grow.Error), Grow.bSuccess);
			TestTrue(TEXT("the compare supports growth"), Grow.bValue);
			const TArray<FString> Grown = InputNames(Compare);
			TestEqual(TEXT("one more input"), Grown.Num(), Base + 1);
			TestTrue(TEXT("the new case pin exists"), Grown.Contains(TEXT("TagCase_1")));
		});

		It(TEXT("reports purity unsupported on a non-getter without failing"), [this]()
		{
			if (!Ready()) { return; }
			// Unsupported node kinds succeed with bValue false so callers can try other handling.
			const FBlueprintDslBoolResult Result = Ops->SetNodePurity(PrintString(), true);
			TestTrue(FString::Printf(TEXT("op ran (%s)"), *Result.Error), Result.bSuccess);
			TestFalse(TEXT("non-getter reports unsupported"), Result.bValue);
		});

		It(TEXT("grows sequence and switch pins by node class"), [this]()
		{
			if (!Ready()) { return; }
			const FBlueprintDslNodeResult Sequence = Ops->CreateNode(EventGraph, SequenceType(), FIntPoint::ZeroValue);
			TestTrue(FString::Printf(TEXT("Sequence created (%s)"), *Sequence.Error), Sequence.bSuccess);
			const int32 Base = ExecOutCount(Sequence.Node);
			const FBlueprintDslBoolResult Grow = Ops->GrowNodePin(Sequence.Node);
			TestTrue(FString::Printf(TEXT("grow ran (%s)"), *Grow.Error), Grow.bSuccess);
			TestTrue(TEXT("sequence supports growth"), Grow.bValue);
			TestEqual(TEXT("one more Then output"), ExecOutCount(Sequence.Node), Base + 1);

			const FBlueprintDslNodeResult Switch = Ops->CreateNode(EventGraph,
				TEXT("|SwitchInteger"), FIntPoint(0, 300));
			TestTrue(FString::Printf(TEXT("Switch created (%s)"), *Switch.Error), Switch.bSuccess);
			const int32 SwitchBase = ExecOutCount(Switch.Node);
			const FBlueprintDslBoolResult GrowSwitch = Ops->GrowNodePin(Switch.Node);
			TestTrue(FString::Printf(TEXT("switch grow ran (%s)"), *GrowSwitch.Error), GrowSwitch.bSuccess);
			TestTrue(TEXT("switch supports growth"), GrowSwitch.bValue);
			TestEqual(TEXT("one more case pin"), ExecOutCount(Switch.Node), SwitchBase + 1);
		});

		It(TEXT("reads and refuses create-delegate bindings on the wrong node kind"), [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Node = PrintString();
			const FBlueprintDslStringResult Read = Ops->GetCreateDelegateEventName(Node);
			TestTrue(FString::Printf(TEXT("read ran (%s)"), *Read.Error), Read.bSuccess);
			TestEqual(TEXT("non-delegate reads empty"), Read.Value, FString());
			const FBlueprintDslOpResult Write = Ops->SetCreateDelegateEvent(Node, TEXT("NoSuchFunction"));
			TestFalse(TEXT("write fails"), Write.bSuccess);
			TestTrue(FString::Printf(TEXT("error speaks :!event (got: %s)"), *Write.Error),
				Write.Error.Contains(TEXT(":!event")));
		});

		It(TEXT("deletes nodes and fails cleanly on null"), [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Node = PrintString();
			const FString Path = Node->GetPathName();
			const FBlueprintDslOpResult Result = Ops->DeleteNode(Node);
			TestTrue(FString::Printf(TEXT("delete succeeds (%s)"), *Result.Error), Result.bSuccess);
			TestFalse(TEXT("node gone from the graph"), Paths(Ops->GetNodes(EventGraph)).Contains(Path));
			const FBlueprintDslOpResult Null = Ops->DeleteNode(nullptr);
			TestFalse(TEXT("null delete fails"), Null.bSuccess);
			TestTrue(TEXT("null delete carries error text"), !Null.Error.IsEmpty());
		});

		It(TEXT("refuses a non-deletable node instead of reporting success"), [this]()
		{
			if (!Ready()) { return; }
			UEdGraph* Fn = FBlueprintEditorUtils::CreateNewGraph(
				Blueprint, TEXT("GuardedFn"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Fn, /*bIsUserCreated*/ true, nullptr);
			UEdGraphNode* Entry = nullptr;
			for (UEdGraphNode* Node : Ops->GetNodes(Fn))
			{
				if (Node && !Node->CanUserDeleteNode())
				{
					Entry = Node;
					break;
				}
			}
			if (!TestNotNull(TEXT("the fresh function graph has a non-deletable entry node"), Entry))
			{
				return;
			}
			check(Entry);
			const FString Path = Entry->GetPathName();
			const FBlueprintDslOpResult Result = Ops->DeleteNode(Entry);
			TestFalse(TEXT("delete reports failure"), Result.bSuccess);
			TestTrue(TEXT("error names the refusal"),
				Result.Error.Contains(TEXT("not user-deletable"), ESearchCase::CaseSensitive));
			TestTrue(TEXT("node survives"), Paths(Ops->GetNodes(Fn)).Contains(Path));
		});

		It(TEXT("deletes function graphs and fails cleanly on null"), [this]()
		{
			if (!Ready()) { return; }
			UEdGraph* Fn = FBlueprintEditorUtils::CreateNewGraph(
				Blueprint, TEXT("DoomedFn"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Fn, /*bIsUserCreated*/ true, nullptr);
			auto GraphNames = [this]() -> TSet<FString>
			{
				TSet<FString> Names;
				for (const FBlueprintDslGraphInfo& Info : Ops->GetGraphInfos(Blueprint))
				{
					Names.Add(Info.Name);
				}
				return Names;
			};
			TestTrue(TEXT("new function graph listed"), GraphNames().Contains(TEXT("DoomedFn")));
			const FBlueprintDslOpResult Result = Ops->DeleteGraph(Fn);
			TestTrue(FString::Printf(TEXT("delete succeeds (%s)"), *Result.Error), Result.bSuccess);
			TestFalse(TEXT("function graph gone"), GraphNames().Contains(TEXT("DoomedFn")));
			const FBlueprintDslOpResult Null = Ops->DeleteGraph(nullptr);
			TestFalse(TEXT("null delete fails"), Null.bSuccess);
			TestTrue(TEXT("null delete carries error text"), !Null.Error.IsEmpty());
		});

		It(TEXT("names switch cases per kind and reports the kinds it cannot name"), [this]()
		{
			if (!Ready()) { return; }
			const FBlueprintDslNodeResult Switch = Ops->CreateNode(EventGraph,
				TEXT("|SwitchString"), FIntPoint::ZeroValue);
			if (!TestTrue(FString::Printf(TEXT("String switch created (%s)"), *Switch.Error), Switch.bSuccess))
			{
				return;
			}
			const FBlueprintDslBoolResult Named = Ops->SetSwitchCaseNames(Switch.Node, { TEXT("Alpha"), TEXT("Beta") });
			TestTrue(FString::Printf(TEXT("case names applied (%s)"), *Named.Error), Named.bSuccess);
			TestTrue(TEXT("a String switch reports its cases named"), Named.bValue);
			TSet<FString> ExecOuts;
			for (const FBlueprintDslPinInfo& Pin : Ops->GetNodeInfo(Switch.Node).OutputPins)
			{
				if (Pin.TypeId == ExecType)
				{
					ExecOuts.Add(Pin.Name);
				}
			}
			TestTrue(TEXT("both case pins present"),
				ExecOuts.Contains(TEXT("Alpha")) && ExecOuts.Contains(TEXT("Beta")));
			/** A node that names no cases is a successful no, not a failure: the caller grows
			 *  anonymous pins instead, which is how an enum switch is built. */
			const FBlueprintDslBoolResult Unsupported = Ops->SetSwitchCaseNames(PrintString(), { TEXT("Nope") });
			TestTrue(FString::Printf(TEXT("a non-switch answers without failing (%s)"), *Unsupported.Error),
				Unsupported.bSuccess);
			TestFalse(TEXT("and reports no cases named"), Unsupported.bValue);

			// An integer switch has no case list; its pins run consecutively from StartIndex.
			const FBlueprintDslNodeResult IntSwitch = Ops->CreateNode(EventGraph,
				TEXT("|SwitchInteger"), FIntPoint(0, 400));
			if (!TestTrue(FString::Printf(TEXT("Int switch created (%s)"), *IntSwitch.Error), IntSwitch.bSuccess))
			{
				return;
			}
			const FBlueprintDslBoolResult IntNamed = Ops->SetSwitchCaseNames(IntSwitch.Node,
				{ TEXT("1"), TEXT("2"), TEXT("3") });
			TestTrue(FString::Printf(TEXT("int cases applied (%s)"), *IntNamed.Error), IntNamed.bSuccess);
			TestTrue(TEXT("an Int switch reports its cases named"), IntNamed.bValue);
			TSet<FString> IntOuts;
			for (const FBlueprintDslPinInfo& Pin : Ops->GetNodeInfo(IntSwitch.Node).OutputPins)
			{
				if (Pin.TypeId == ExecType)
				{
					IntOuts.Add(Pin.Name);
				}
			}
			// Growing alone would have produced 0,1,2 and lost the case named 3.
			TestTrue(FString::Printf(TEXT("cases 1..3 present, not 0..2 (got: %s)"),
					*FString::Join(IntOuts.Array(), TEXT(","))),
				IntOuts.Contains(TEXT("1")) && IntOuts.Contains(TEXT("2")) && IntOuts.Contains(TEXT("3")));
			TestFalse(TEXT("no case pin below the lowest case"), IntOuts.Contains(TEXT("0")));
		});

		It(TEXT("creates every fixed node token and reads the same token back"), [this]()
		{
			if (!Ready()) { return; }
			/** The dialect's own tokens must all be registry-backed, and the general class-token
			 *  rule must hold beyond them; FormatText and SpawnActor stand in for the long tail. */
			TArray<FString> Tokens;
			for (const FString& Token : FixedNodeTypeIds())
			{
				Tokens.Add(Token);
			}
			Tokens.Append({ TEXT("|FormatText"), TEXT("|SpawnActorFromClass") });
			// The return node belongs to function graphs; everything else spawns in the event graph.
			UEdGraph* Fn = FBlueprintEditorUtils::CreateNewGraph(
				Blueprint, TEXT("TokenFnProbe"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Fn, /*bIsUserCreated*/ true, nullptr);
			for (const FString& Token : Tokens)
			{
				UEdGraph* Target = Token.Equals(ReturnNodeType(), ESearchCase::CaseSensitive) ? Fn : EventGraph;
				const FBlueprintDslNodeResult Made = Ops->CreateNode(Target, Token, FIntPoint::ZeroValue);
				if (TestTrue(FString::Printf(TEXT("%s created (%s)"), *Token, *Made.Error), Made.bSuccess))
				{
					TestEqual(FString::Printf(TEXT("%s reads back as its token"), *Token),
						Ops->GetNodeInfo(Made.Node).TypeId, Token);
				}
			}
		});

		It(TEXT("binds a create-delegate node to a custom event"), [this]()
		{
			if (!Ready()) { return; }
			const FBlueprintDslNodeResult Handler = Ops->CreateMemberNode(
				EventGraph, TEXT("Custom|HandlerEvt"), EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
			TestTrue(FString::Printf(TEXT("handler event created (%s)"), *Handler.Error), Handler.bSuccess);
			const FBlueprintDslNodeResult Made = Ops->CreateNode(
				EventGraph, TEXT("|CreateDelegate"), FIntPoint(0, 300));
			if (!TestTrue(FString::Printf(TEXT("Create Event node created (%s)"), *Made.Error), Made.bSuccess))
			{
				return;
			}
			const FBlueprintDslOpResult Bound = Ops->SetCreateDelegateEvent(Made.Node, TEXT("HandlerEvt"));
			TestTrue(FString::Printf(TEXT("binding succeeds (%s)"), *Bound.Error), Bound.bSuccess);
			const FBlueprintDslStringResult Read = Ops->GetCreateDelegateEventName(Made.Node);
			TestTrue(FString::Printf(TEXT("read ran (%s)"), *Read.Error), Read.bSuccess);
			TestEqual(TEXT("binding round trip"), Read.Value, FString(TEXT("HandlerEvt")));
		});

		/** A literal format names Format Text's argument pins, so pins are added only while the
		 *  format is wired, as the editor allows. */
		It(TEXT("grows and names FormatText argument pins only while its format is wired"), [this]()
		{
			if (!Ready()) { return; }
			const FBlueprintDslNodeResult Made = Ops->CreateNode(EventGraph, TEXT("|FormatText"), FIntPoint::ZeroValue);
			const FBlueprintDslNodeResult Source = Ops->CreateNode(EventGraph, TEXT("KismetTextLibrary.Conv_StringToText"), FIntPoint(-300, 0));
			if (!TestTrue(FString::Printf(TEXT("FormatText created (%s)"), *Made.Error), Made.bSuccess)
				|| !TestTrue(FString::Printf(TEXT("text source created (%s)"), *Source.Error), Source.bSuccess))
			{
				return;
			}
			const int32 Base = Ops->GetNodeInfo(Made.Node).InputPins.Num();
			const FBlueprintDslBoolResult Refused = Ops->GrowNodePin(Made.Node);
			TestTrue(FString::Printf(TEXT("grow ran (%s)"), *Refused.Error), Refused.bSuccess);
			TestFalse(TEXT("an unwired format takes no added pin"), Refused.bValue);
			TestFalse(TEXT("an unwired format takes no named pin"), Ops->AddNamedArgumentPin(Made.Node, TEXT("Name")).bValue);
			TestEqual(TEXT("no argument pin was added"), Ops->GetNodeInfo(Made.Node).InputPins.Num(), Base);

			const FBlueprintDslNodeInfo MadeInfo = Ops->GetNodeInfo(Made.Node);
			const FBlueprintDslNodeInfo SourceInfo = Ops->GetNodeInfo(Source.Node);
			const FBlueprintDslPinInfo* FormatPin = MadeInfo.InputPins.FindByPredicate(
				[](const FBlueprintDslPinInfo& Pin) { return Pin.Name == TEXT("Format"); });
			const TArray<const FBlueprintDslPinInfo*> SourceOuts = DataOuts(SourceInfo);
			if (!TestNotNull(TEXT("Format pin"), FormatPin) || !TestEqual(TEXT("one text output"), SourceOuts.Num(), 1)
				|| !TestTrue(TEXT("format wired"), Ops->ConnectPins(SourceOuts[0]->PinId, FormatPin->PinId).bSuccess))
			{
				return;
			}
			const FBlueprintDslBoolResult Grow = Ops->GrowNodePin(Made.Node);
			TestTrue(TEXT("a wired format grows"), Grow.bSuccess && Grow.bValue);
			const FBlueprintDslBoolResult Named = Ops->AddNamedArgumentPin(Made.Node, TEXT("Name"));
			TestTrue(FString::Printf(TEXT("a wired format takes a named pin (%s)"), *Named.Error), Named.bSuccess && Named.bValue);
			TestNotNull(TEXT("the named argument pin exists"), Cast<UK2Node_FormatText>(Made.Node)->FindArgumentPin(TEXT("Name")));
			TestEqual(TEXT("two argument pins"), Ops->GetNodeInfo(Made.Node).InputPins.Num(), Base + 2);
		});
	});

	Describe(TEXT("CreationRoutes"), [this]()
	{
		It(TEXT("creates member variable accessors with round-trip identity and flips getter purity"), [this]()
		{
			if (!Ready()) { return; }
			FEdGraphPinType BoolType;
			BoolType.PinCategory = UEdGraphSchema_K2::PC_Boolean;
			if (!TestTrue(TEXT("member variable added"),
				FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("OpsVar"), BoolType)))
			{
				return;
			}
			const FBlueprintDslNodeResult Get = Ops->CreateNode(
				EventGraph, TEXT("self.OpsVar"), FIntPoint::ZeroValue);
			TestTrue(FString::Printf(TEXT("getter created (%s)"), *Get.Error), Get.bSuccess);
			if (Get.Node)
			{
				TestEqual(TEXT("getter id round-trips"),
					Ops->GetNodeInfo(Get.Node).TypeId, FString(TEXT("self.OpsVar")));
			}
			// A write asks for the set node explicitly; the reference spelling is shared.
			const FBlueprintDslNodeResult Set = Ops->CreateMemberNode(
				EventGraph, TEXT("self.OpsVar"), EBpMemberOpKind::Set, FIntPoint(0, 300));
			TestTrue(FString::Printf(TEXT("setter created (%s)"), *Set.Error), Set.bSuccess);
			if (Set.Node)
			{
				TestEqual(TEXT("setter reads back with its category"),
					Ops->GetNodeInfo(Set.Node).TypeId, UE::BlueprintReferences::MakeReference(UE::BlueprintReferences::EReferenceVerb::Set, TEXT("self.OpsVar")));
			}
			if (!Get.Node)
			{
				return;
			}
			const FBlueprintDslBoolResult Flip = Ops->SetNodePurity(Get.Node, /*bPure*/ false);
			TestTrue(FString::Printf(TEXT("purity flip ran (%s)"), *Flip.Error), Flip.bSuccess);
			TestTrue(TEXT("a real getter reports supported"), Flip.bValue);
			bool bHasExecIn = false;
			for (const FBlueprintDslPinInfo& Pin : Ops->GetNodeInfo(Get.Node).InputPins)
			{
				bHasExecIn |= Pin.TypeId == ExecType;
			}
			TestTrue(TEXT("the impure getter gains an exec input"), bHasExecIn);
		});

		It(TEXT("names the variable, not a split sub-pin, in an accessor id"), [this]()
		{
			/**
			 * Splitting a struct pin hides the parent and leaves sub-pins named
			 * "<Parent>_<Member>". Reading the id off the pins would spell "SplitVec_X", a
			 * variable that does not exist, and the write could not recreate the node.
			 */
			if (!Ready()) { return; }
			FEdGraphPinType VectorType;
			VectorType.PinCategory = UEdGraphSchema_K2::PC_Struct;
			VectorType.PinSubCategoryObject = TBaseStructure<FVector>::Get();
			if (!TestTrue(TEXT("vector member variable added"),
				FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("SplitVec"), VectorType)))
			{
				return;
			}
			const FBlueprintDslNodeResult Get = Ops->CreateNode(
				EventGraph, TEXT("self.SplitVec"), FIntPoint::ZeroValue);
			if (!TestTrue(FString::Printf(TEXT("getter created (%s)"), *Get.Error), Get.bSuccess))
			{
				return;
			}
			TestEqual(TEXT("unsplit id round-trips"),
				Ops->GetNodeInfo(Get.Node).TypeId, FString(TEXT("self.SplitVec")));

			UEdGraphPin* ValuePin = Get.Node->FindPin(TEXT("SplitVec"), EGPD_Output);
			if (!TestNotNull(TEXT("the getter has a SplitVec output"), ValuePin))
			{
				return;
			}
			GetDefault<UEdGraphSchema_K2>()->SplitPin(ValuePin, /*bNotify*/ false);
			if (!TestTrue(TEXT("the pin split into sub-pins"), ValuePin->SubPins.Num() > 0))
			{
				return;
			}
			TestTrue(TEXT("splitting hides the parent pin"), ValuePin->bHidden);
			TestEqual(TEXT("the id still names the variable after splitting"),
				Ops->GetNodeInfo(Get.Node).TypeId, FString(TEXT("self.SplitVec")));
		});

		It(TEXT("exposes a hidden accessor target pin on request"), [this]()
		{
			/** A self-context accessor hides its target pin. A write must expose it when the
			 * document supplies an explicit target object. */
			if (!Ready()) { return; }
			FEdGraphPinType BoolType;
			BoolType.PinCategory = UEdGraphSchema_K2::PC_Boolean;
			if (!TestTrue(TEXT("member variable added"),
				FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("TargetVar"), BoolType)))
			{
				return;
			}
			const FBlueprintDslNodeResult Get = Ops->CreateNode(
				EventGraph, TEXT("self.TargetVar"), FIntPoint::ZeroValue);
			if (!TestTrue(FString::Printf(TEXT("getter created (%s)"), *Get.Error), Get.bSuccess))
			{
				return;
			}
			const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
			const UEdGraphPin* SelfBefore = Schema->FindSelfPin(*Get.Node, EGPD_Input);
			TestTrue(TEXT("a self-context getter hides its target pin"),
				SelfBefore == nullptr || SelfBefore->bHidden);
			TestTrue(TEXT("so it reports no data inputs"), Ops->GetNodeInfo(Get.Node).InputPins.IsEmpty());

			const FBlueprintDslBoolResult Exposed = Ops->ExposeAccessorTargetPin(Get.Node);
			TestTrue(FString::Printf(TEXT("expose ran (%s)"), *Exposed.Error), Exposed.bSuccess);
			if (!TestTrue(TEXT("the target pin is reported visible"), Exposed.bValue))
			{
				return;
			}
			const FBlueprintDslNodeInfo After = Ops->GetNodeInfo(Get.Node);
			const FBlueprintDslPinInfo* Target = PinNamed(After.InputPins, TEXT("self"));
			TestTrue(TEXT("the target pin is now a visible data input"), Target != nullptr);
			// The variable it references must not drift, or the node would read something else.
			TestEqual(TEXT("the accessor still names the same variable"),
				After.TypeId, UE::BlueprintReferences::GetTypeReference(*Blueprint->GeneratedClass.Get()) + TEXT(".TargetVar"));
		});

		It(TEXT("keeps a setter's exec link when exposing its target pin"), [this]()
		{
			/** Exposing the target reconstructs the setter. Its existing execution link must survive
			 * or the statement silently leaves the flow. */
			if (!Ready()) { return; }
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			if (!TestTrue(TEXT("member variable added"),
				FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("ExecTargetVar"), IntType)))
			{
				return;
			}
			const FBlueprintDslNodeResult Set = Ops->CreateMemberNode(
				EventGraph, TEXT("self.ExecTargetVar"), EBpMemberOpKind::Set, FIntPoint::ZeroValue);
			if (!TestTrue(FString::Printf(TEXT("setter created (%s)"), *Set.Error), Set.bSuccess))
			{
				return;
			}
			UEdGraphNode* Upstream = PrintString(0, 300);
			const FBlueprintDslNodeInfo UpstreamInfo = Ops->GetNodeInfo(Upstream);
			FBlueprintDslNodeInfo SetInfo = Ops->GetNodeInfo(Set.Node);
			const FBlueprintDslPinInfo* Then = PinOfType(UpstreamInfo.OutputPins, ExecType);
			const FBlueprintDslPinInfo* Execute = PinOfType(SetInfo.InputPins, ExecType);
			if (!Then || !Execute)
			{
				return;
			}
			if (!TestTrue(TEXT("exec wires into the setter"),
				Ops->ConnectPins(Then->PinId, Execute->PinId).bSuccess))
			{
				return;
			}
			const FBlueprintDslBoolResult Exposed = Ops->ExposeAccessorTargetPin(Set.Node);
			TestTrue(FString::Printf(TEXT("expose ran (%s)"), *Exposed.Error), Exposed.bSuccess);
			TestTrue(TEXT("the target pin is reported visible"), Exposed.bValue);

			SetInfo = Ops->GetNodeInfo(Set.Node);
			const FBlueprintDslPinInfo* ExecAfter = nullptr;
			const FBlueprintDslPinInfo* TargetAfter = nullptr;
			for (const FBlueprintDslPinInfo& Pin : SetInfo.InputPins)
			{
				if (Pin.TypeId == ExecType) { ExecAfter = &Pin; }
				else if (Pin.Name == TEXT("self")) { TargetAfter = &Pin; }
			}
			TestTrue(TEXT("the exec input survives the reconstruct still connected"),
				ExecAfter != nullptr && ExecAfter->ConnectedPins.Num() == 1);
			TestNotNull(TEXT("the target pin is now visible"), TargetAfter);
			TestEqual(TEXT("the setter still names the same variable"),
				SetInfo.TypeId, UE::BlueprintReferences::MakeReference(UE::BlueprintReferences::EReferenceVerb::Set, UE::BlueprintReferences::GetTypeReference(*Blueprint->GeneratedClass.Get()) + TEXT(".ExecTargetVar")));
			// The value pin must not be displaced by the new target pin.
			TestNotNull(TEXT("the value pin is still present"),
				PinNamed(SetInfo.InputPins, TEXT("ExecTargetVar")));
		});

		It(TEXT("leaves a local variable accessor untouched"), [this]()
		{
			/** A local has no target pin even though its property reports an owning class. Exposure
			 * must not alter its member reference. */
			if (!Ready()) { return; }
			UEdGraph* Fn = FBlueprintEditorUtils::CreateNewGraph(
				Blueprint, TEXT("LocalExposeFn"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Fn, /*bIsUserCreated*/ true, nullptr);
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			if (!TestTrue(TEXT("local variable added"),
				FBlueprintEditorUtils::AddLocalVariable(Blueprint, Fn, TEXT("LocalCount"), IntType)))
			{
				return;
			}
			const FBlueprintDslNodeResult Get = Ops->CreateNode(
				Fn, TEXT("local.LocalCount"), FIntPoint::ZeroValue);
			if (!TestTrue(FString::Printf(TEXT("local getter created (%s)"), *Get.Error), Get.bSuccess))
			{
				return;
			}
			const FBlueprintDslBoolResult Exposed = Ops->ExposeAccessorTargetPin(Get.Node);
			TestTrue(FString::Printf(TEXT("expose ran (%s)"), *Exposed.Error), Exposed.bSuccess);
			TestFalse(TEXT("a local reports no target pin"), Exposed.bValue);
			TestEqual(TEXT("the local accessor id is unchanged"),
				Ops->GetNodeInfo(Get.Node).TypeId, FString(TEXT("local.LocalCount")));
		});

		It(TEXT("reports no target pin to expose on a non-accessor"), [this]()
		{
			if (!Ready()) { return; }
			const FBlueprintDslBoolResult Exposed = Ops->ExposeAccessorTargetPin(PrintString());
			TestTrue(FString::Printf(TEXT("expose ran (%s)"), *Exposed.Error), Exposed.bSuccess);
			TestFalse(TEXT("a function call has no hideable target pin"), Exposed.bValue);
		});

		It(TEXT("creates local variable accessors through the local reference spelling"), [this]()
		{
			if (!Ready()) { return; }
			UEdGraph* Fn = FBlueprintEditorUtils::CreateNewGraph(
				Blueprint, TEXT("LocalsFn"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Fn, /*bIsUserCreated*/ true, nullptr);
			FEdGraphPinType BoolType;
			BoolType.PinCategory = UEdGraphSchema_K2::PC_Boolean;
			if (!TestTrue(TEXT("local variable added"),
				FBlueprintEditorUtils::AddLocalVariable(Blueprint, Fn, TEXT("MyLocal"), BoolType)))
			{
				return;
			}
			const FBlueprintDslNodeResult Get = Ops->CreateNode(
				Fn, TEXT("local.MyLocal"), FIntPoint::ZeroValue);
			TestTrue(FString::Printf(TEXT("local getter created (%s)"), *Get.Error), Get.bSuccess);
			if (Get.Node)
			{
				TestEqual(TEXT("local getter id round-trips"),
					Ops->GetNodeInfo(Get.Node).TypeId, FString(TEXT("local.MyLocal")));
			}
			const FBlueprintDslNodeResult Set = Ops->CreateMemberNode(
				Fn, TEXT("local.MyLocal"), EBpMemberOpKind::Set, FIntPoint(0, 300));
			TestTrue(FString::Printf(TEXT("local setter created (%s)"), *Set.Error), Set.bSuccess);
			if (Set.Node)
			{
				TestEqual(TEXT("the setter shares the getter's spelling"),
					Ops->GetNodeInfo(Set.Node).TypeId, UE::BlueprintReferences::MakeReference(UE::BlueprintReferences::EReferenceVerb::Set, TEXT("local.MyLocal")));
			}
			// A function input parameter reads through the same spelling and reads back unchanged.
			UK2Node_FunctionEntry* Entry = nullptr;
			for (UEdGraphNode* Node : Fn->Nodes)
			{
				if ((Entry = Cast<UK2Node_FunctionEntry>(Node)) != nullptr) { break; }
			}
			if (!TestNotNull(TEXT("function entry found"), Entry)) { return; }
			check(Entry);
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			TestNotNull(TEXT("parameter added"),
				Entry->CreateUserDefinedPin(TEXT("Damage"), IntType, EGPD_Output));
			// The parameter resolver reads the skeleton function, so the skeleton must regenerate.
			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
			const FBlueprintDslNodeResult ParamGet = Ops->CreateNode(
				Fn, TEXT("local.Damage"), FIntPoint(0, 600));
			TestTrue(FString::Printf(TEXT("parameter getter created (%s)"), *ParamGet.Error),
				ParamGet.bSuccess);
			if (ParamGet.Node)
			{
				TestEqual(TEXT("parameter getter id round-trips"),
					Ops->GetNodeInfo(ParamGet.Node).TypeId, FString(TEXT("local.Damage")));
			}
			const FBlueprintDslNodeResult ParamSet = Ops->CreateMemberNode(
				Fn, TEXT("local.Damage"), EBpMemberOpKind::Set, FIntPoint(0, 900));
			TestFalse(TEXT("set on a parameter refused"), ParamSet.bSuccess);
			// A name that is neither a local nor a parameter reports the locals on hand.
			const FBlueprintDslNodeResult Missing = Ops->CreateNode(
				Fn, TEXT("local.NoSuchLocal"), FIntPoint::ZeroValue);
			TestFalse(TEXT("unknown local refused"), Missing.bSuccess);
			TestTrue(FString::Printf(TEXT("refusal lists the locals (got: %s)"), *Missing.Error),
				Missing.Error.Contains(TEXT("MyLocal")));
			// A delegate verb over a local is a grammar error, not a lookup miss.
			const FBlueprintDslNodeResult Cleared = Ops->CreateMemberNode(
				Fn, TEXT("local.MyLocal"), EBpMemberOpKind::ClearDelegate, FIntPoint::ZeroValue);
			TestFalse(TEXT("clear verb on a local refused"), Cleared.bSuccess);
			TestTrue(FString::Printf(TEXT("refusal names the allowed forms (got: %s)"), *Cleared.Error),
				Cleared.Error.Contains(TEXT("plain read or \"set\"")));
		});

		It(TEXT("creates a dispatcher handler event and refuses the bad routes"), [this]()
		{
			if (!Ready()) { return; }
			// The editor's add-dispatcher recipe: delegate member variable + signature graph.
			const FName DispatcherName(TEXT("OnOpsDispatcher"));
			FEdGraphPinType DelegateType;
			DelegateType.PinCategory = UEdGraphSchema_K2::PC_MCDelegate;
			if (!TestTrue(TEXT("dispatcher variable added"),
				FBlueprintEditorUtils::AddMemberVariable(Blueprint, DispatcherName, DelegateType)))
			{
				return;
			}
			UEdGraph* SigGraph = FBlueprintEditorUtils::CreateNewGraph(
				Blueprint, DispatcherName, UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			SigGraph->bEditable = false;
			const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
			Schema->CreateDefaultNodesForGraph(*SigGraph);
			Schema->CreateFunctionGraphTerminators(*SigGraph, static_cast<UClass*>(nullptr));
			Schema->AddExtraFunctionFlags(SigGraph, FUNC_BlueprintCallable | FUNC_BlueprintEvent | FUNC_Public);
			Schema->MarkFunctionEntryAsEditable(SigGraph, true);
			Blueprint->DelegateSignatureGraphs.Add(SigGraph);
			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);

			// A handler names itself and borrows the dispatcher's signature for its pins.
			const FBlueprintDslNodeResult Handler = Ops->CreateMemberNode(
				EventGraph, TEXT("Signature|self.OnOpsDispatcher|OpsHandler"), EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
			TestTrue(FString::Printf(TEXT("handler created (%s)"), *Handler.Error), Handler.bSuccess);
			if (Handler.Node)
			{
				TestEqual(TEXT("the handler is a custom event"),
					Ops->GetNodeInfo(Handler.Node).NodeClass, UK2Node_CustomEvent::StaticClass()->GetName());
			}

			// The dispatcher alone names no handler; the refusal names the spelling that does.
			const FBlueprintDslNodeResult Bare = Ops->CreateMemberNode(
				EventGraph, TEXT("self.OnOpsDispatcher"), EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
			TestFalse(TEXT("a bare dispatcher refused"), Bare.bSuccess);
			TestTrue(FString::Printf(TEXT("refusal names the handler spelling (got: %s)"), *Bare.Error),
				Bare.Error.Contains(TEXT(":!signature `self.OnOpsDispatcher`")));

			const FBlueprintDslNodeResult Unknown = Ops->CreateMemberNode(
				EventGraph, TEXT("Signature|self.NoSuchDispatcher|OpsHandler2"), EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
			TestFalse(TEXT("unknown dispatcher refused"), Unknown.bSuccess);
			TestTrue(FString::Printf(TEXT("refusal names the member (got: %s)"), *Unknown.Error),
				Unknown.Error.Contains(TEXT("NoSuchDispatcher")));

			UEdGraph* Fn = FBlueprintEditorUtils::CreateNewGraph(
				Blueprint, TEXT("DispatcherFnProbe"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Fn, /*bIsUserCreated*/ true, nullptr);
			const FBlueprintDslNodeResult InFn = Ops->CreateMemberNode(
				Fn, TEXT("Signature|self.OnOpsDispatcher|OpsHandler3"), EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
			TestFalse(TEXT("function graph refused"), InFn.bSuccess);
			TestTrue(FString::Printf(TEXT("refusal names the graph kind (got: %s)"), *InFn.Error),
				InFn.Error.Contains(TEXT("event graph")));
		});

		It(TEXT("refuses an entry naming a self member too long for a name, without asserting"), [this]()
		{
			if (!Ready()) { return; }
			const FString Overlong = FString(UE::BlueprintReferences::SelfOwner) + UE::BlueprintReferences::MemberSeparator + FString::ChrN(NAME_SIZE + 8, TEXT('a'));
			const FBlueprintDslNodeResult Entry = Ops->CreateMemberNode(EventGraph, Overlong, EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
			TestFalse(TEXT("refused"), Entry.bSuccess);
			TestFalse(TEXT("with a message"), Entry.Error.IsEmpty());
		});

		It(TEXT("creates a parent call from its member spelling and refuses an unknown one"), [this]()
		{
			if (!Ready() || !ReparentToBeginPlayOverride())
			{
				return;
			}
			const FBlueprintDslNodeResult Call = Ops->CreateNode(EventGraph, ParentCallType, FIntPoint::ZeroValue);
			TestTrue(FString::Printf(TEXT("parent member accepted (%s)"), *Call.Error), Call.bSuccess);
			if (Call.Node)
			{
				TestEqual(TEXT("the node reads back as the same parent member"),
					Ops->GetNodeInfo(Call.Node).TypeId, FString(ParentCallType));
			}

			// No parent class implements a made-up name.
			const FBlueprintDslNodeResult Unknown = Ops->CreateNode(
				EventGraph, TEXT("parent.Orphan"), FIntPoint::ZeroValue);
			TestFalse(TEXT("unknown parent member refused"), Unknown.bSuccess);
			TestTrue(FString::Printf(TEXT("refusal names the missing function (got: %s)"), *Unknown.Error),
				Unknown.Error.Contains(TEXT("\"Orphan\" names no function")));
		});

		// A write that fails rolls back through undo, which must take a parent call back out of its graph.
		It(TEXT("undoes a parent call out of its graph"), [this]()
		{
			if (!Ready() || !TestNotNull(TEXT("an editor"), GEditor) || !ReparentToBeginPlayOverride())
			{
				return;
			}
			const int32 NodesBefore = EventGraph->Nodes.Num();
			GEditor->BeginTransaction(FText::FromString(TEXT("DslParentCallUndo")));
			const FBlueprintDslNodeResult Call = Ops->CreateNode(EventGraph, ParentCallType, FIntPoint::ZeroValue);
			GEditor->EndTransaction();
			TestTrue(FString::Printf(TEXT("parent call created (%s)"), *Call.Error), Call.bSuccess);
			GEditor->UndoTransaction();
			TestEqual(TEXT("undo leaves the graph's nodes as they were"), EventGraph->Nodes.Num(), NodesBefore);
		});

		It(TEXT("recreates a component getter from the id a read emits"), [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Spawned = AddComponentGetter(TEXT("TestMeshComp"));
			if (!TestNotNull(TEXT("component getter spawned"), Spawned))
			{
				return;
			}
			// The id a read would emit for this node is the one a write has to resolve.
			const FString TypeId = Ops->GetNodeInfo(Spawned).TypeId;
			TestEqual(TEXT("read spells it as a member reference"),
				TypeId, FString(TEXT("self.TestMeshComp")));

			const FBlueprintDslNodeResult Recreated = Ops->CreateNode(
				EventGraph, TypeId, FIntPoint(0, 300));
			TestTrue(FString::Printf(TEXT("the same id creates (%s)"), *Recreated.Error), Recreated.bSuccess);
			if (Recreated.Node)
			{
				TestEqual(TEXT("and reads back as the same id"),
					Ops->GetNodeInfo(Recreated.Node).TypeId, TypeId);
			}
		});

		It(TEXT("instantiates standard macros through the case-insensitive reference"), [this]()
		{
			if (!Ready()) { return; }
			// The listing spells macros as library references; creation resolves them case-insensitively.
			const TArray<FString> Found = FindReferences(EventGraph, TEXT("ForEachLoop"));
			const FString Reference = TEXT("/Engine/EditorBlueprintResources/StandardMacros.ForEachLoop");
			TestTrue(TEXT("the ForEachLoop reference is listed"), Found.Contains(Reference));
			const FBlueprintDslNodeResult Made = Ops->CreateNode(
				EventGraph, Reference.ToLower(), FIntPoint::ZeroValue);
			if (!TestTrue(FString::Printf(TEXT("lower-cased create succeeds (%s)"), *Made.Error), Made.bSuccess))
			{
				return;
			}
			TestEqual(TEXT("the node is a macro instance"),
				Ops->GetNodeInfo(Made.Node).NodeClass, FString(TEXT("K2Node_MacroInstance")));
			TestEqual(TEXT("the id reads back canonical"), Ops->GetNodeInfo(Made.Node).TypeId, Reference);
		});

		It(TEXT("refuses struct verbs and casts on types they cannot own"), [this]()
		{
			if (!Ready()) { return; }
			// RandomStream declares native make and break functions; those references own it.
			const FBlueprintDslNodeResult NativeMake = Ops->CreateMemberNode(
				EventGraph, TEXT("RandomStream"), EBpMemberOpKind::MakeStruct, FIntPoint::ZeroValue);
			TestFalse(TEXT("a struct with a native make refuses (make ...)"), NativeMake.bSuccess);
			TestTrue(FString::Printf(TEXT("error names the native make (got: %s)"), *NativeMake.Error),
				NativeMake.Error.Contains(TEXT("native make"), ESearchCase::CaseSensitive));
			const FBlueprintDslNodeResult BadStruct = Ops->CreateMemberNode(
				EventGraph, TEXT("NoSuchStructAnywhere"), EBpMemberOpKind::BreakStruct, FIntPoint::ZeroValue);
			TestFalse(TEXT("an unknown struct refuses"), BadStruct.bSuccess);
			TestTrue(FString::Printf(TEXT("error names the struct (got: %s)"), *BadStruct.Error),
				BadStruct.Error.Contains(TEXT("NoSuchStructAnywhere"), ESearchCase::CaseSensitive));
			const FBlueprintDslNodeResult BadCast = Ops->CreateMemberNode(
				EventGraph, TEXT("NoSuchClassAnywhere"), EBpMemberOpKind::Cast, FIntPoint::ZeroValue);
			TestFalse(TEXT("an unknown cast class refuses"), BadCast.bSuccess);
			TestTrue(FString::Printf(TEXT("error names the class (got: %s)"), *BadCast.Error),
				BadCast.Error.Contains(TEXT("NoSuchClassAnywhere"), ESearchCase::CaseSensitive));
			const FBlueprintDslNodeResult BadEnum = Ops->CreateMemberNode(
				EventGraph, TEXT("NoSuchEnumAnywhere"), EBpMemberOpKind::SwitchOnType, FIntPoint::ZeroValue);
			TestFalse(TEXT("an unknown switch type refuses"), BadEnum.bSuccess);
			TestTrue(FString::Printf(TEXT("error names the type (got: %s)"), *BadEnum.Error),
				BadEnum.Error.Contains(TEXT("NoSuchEnumAnywhere"), ESearchCase::CaseSensitive));
			TestTrue(FString::Printf(TEXT("error lists the switchable types (got: %s)"), *BadEnum.Error),
				BadEnum.Error.Contains(TEXT("GameplayTag"), ESearchCase::CaseSensitive));
			// A /Script path is the module-qualified native spelling; unambiguous names read back short.
			const FBlueprintDslNodeResult ScriptCast = Ops->CreateMemberNode(
				EventGraph, TEXT("/Script/Engine.Pawn"), EBpMemberOpKind::Cast, FIntPoint::ZeroValue);
			TestTrue(FString::Printf(TEXT("a /Script class spelling creates (%s)"), *ScriptCast.Error),
				ScriptCast.bSuccess);
			if (ScriptCast.Node)
			{
				TestEqual(TEXT("the unambiguous class reads back by its short name"),
					Ops->GetNodeInfo(ScriptCast.Node).TypeId, UE::BlueprintReferences::MakeReference(UE::BlueprintReferences::EReferenceVerb::Cast, TEXT("Pawn")));
			}
			const FBlueprintDslNodeResult BadDefaults = Ops->CreateMemberNode(
				EventGraph, TEXT("NoSuchClassAnywhere"), EBpMemberOpKind::ClassDefaults, FIntPoint::ZeroValue);
			TestFalse(TEXT("(defaults ...) refuses an unknown class"), BadDefaults.bSuccess);
			const FBlueprintDslNodeResult EnumClassCast = Ops->CreateMemberNode(
				EventGraph, TEXT("EEndPlayReason"), EBpMemberOpKind::ClassCast, FIntPoint::ZeroValue);
			TestFalse(TEXT("(castclass ...) refuses an enum"), EnumClassCast.bSuccess);
			// A callable function is not an overridable event, and the reverse holds below.
			const FBlueprintDslNodeResult NotEvent = Ops->CreateMemberNode(
				EventGraph, TEXT("self.SetActorTickInterval"), EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
			TestFalse(TEXT("a plain function refuses (event ...)"), NotEvent.bSuccess);
			TestTrue(FString::Printf(TEXT("error says it is not overridable (got: %s)"), *NotEvent.Error),
				NotEvent.Error.Contains(TEXT("not overridable"), ESearchCase::CaseSensitive));
			const FBlueprintDslNodeResult NotCallable = Ops->CreateNode(
				EventGraph, TEXT("self.ReceiveBeginPlay"), FIntPoint::ZeroValue);
			TestFalse(TEXT("an overridable event refuses a plain call"), NotCallable.bSuccess);
			TestTrue(FString::Printf(TEXT("error points at the entry form (got: %s)"), *NotCallable.Error),
				NotCallable.Error.Contains(TEXT("it can be implemented as an entry: (event `self.ReceiveBeginPlay` ...)."), ESearchCase::CaseSensitive));
		});

		It(TEXT("type-verb nodes read dead identities loudly and resolve asset classes"), [this]()
		{
			if (!Ready()) { return; }
			/** The unsafe byte cast is a compiler intermediate; a persisted one reads a bare-|
			 *  id so the raise refuses it as unresolved instead of emitting a dead palette id. */
			UK2Node_CastByteToEnum* Unsafe = NewObject<UK2Node_CastByteToEnum>(EventGraph);
			Unsafe->Enum = FindObject<UEnum>(nullptr, TEXT("/Script/Engine.EEndPlayReason"));
			Unsafe->bSafe = false;
			Unsafe->CreateNewGuid();
			EventGraph->AddNode(Unsafe, false, false);
			Unsafe->AllocateDefaultPins();
			TestTrue(TEXT("the unsafe cast reads a bare-| id"),
				Ops->GetNodeInfo(Unsafe).TypeId.StartsWith(TEXT("|"), ESearchCase::CaseSensitive));
			/** A Blueprint class resolves (defaults ...) through its asset path and reads it
			 *  back. The scratch Blueprint lives in the transient package, so the case makes a
			 *  real /Temp asset the way the interface-override test does. */
			const FString AssetPath = UniqueTempPackageName(TEXT("/Temp/DslDefaults/BP_DslDefaults"));
			UPackage* DefaultsPackage = CreatePackage(*AssetPath);
			UBlueprint* DefaultsAsset = FKismetEditorUtilities::CreateBlueprint(
				AActor::StaticClass(), DefaultsPackage, FName(FPackageName::GetShortName(AssetPath)), BPTYPE_Normal,
				UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
			if (TestNotNull(TEXT("defaults Blueprint asset"), DefaultsAsset))
			{
				const FBlueprintDslNodeResult AssetDefaults = Ops->CreateMemberNode(
					EventGraph, AssetPath, EBpMemberOpKind::ClassDefaults, FIntPoint::ZeroValue);
				TestTrue(FString::Printf(TEXT("(defaults `%s`) creates (%s)"), *AssetPath, *AssetDefaults.Error),
					AssetDefaults.bSuccess);
				if (AssetDefaults.Node)
				{
					TestEqual(TEXT("the Blueprint class reads back as its asset path"),
						Ops->GetNodeInfo(AssetDefaults.Node).TypeId, UE::BlueprintReferences::MakeReference(UE::BlueprintReferences::EReferenceVerb::Defaults, AssetPath));
				}
			}
			TestEqual(TEXT("an unambiguous native class spells its short name"),
				UE::BlueprintReferences::GetTypeReference(*AActor::StaticClass()), FString(TEXT("Actor")));
		});

		It(TEXT("an exact variable name beats a function's display spelling"), [this]()
		{
			if (!Ready()) { return; }
			/** AActor::K2_AttachToActor displays as "Attach Actor To Actor". A variable named
			 *  AttachActorToActor must stay a variable read, and the function's canonical
			 *  spelling must fall back to its exact name so neither captures the other. */
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			if (!TestTrue(TEXT("variable added"),
				FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("AttachActorToActor"), IntType)))
			{
				return;
			}
			const FBlueprintDslNodeResult Read = Ops->CreateNode(
				EventGraph, TEXT("self.AttachActorToActor"), FIntPoint::ZeroValue);
			TestTrue(FString::Printf(TEXT("variable read creates (%s)"), *Read.Error), Read.bSuccess);
			if (Read.Node)
			{
				TestEqual(TEXT("the reference resolves the variable, not the display-named function"),
					Ops->GetNodeInfo(Read.Node).NodeClass, FString(TEXT("K2Node_VariableGet")));
			}
			const FBlueprintDslNodeResult Call = Ops->CreateNode(
				EventGraph, TEXT("self.K2_AttachToActor"), FIntPoint(0, 300));
			TestTrue(FString::Printf(TEXT("exact function call creates (%s)"), *Call.Error), Call.bSuccess);
			if (Call.Node)
			{
				TestEqual(TEXT("the call's spelling falls back to the exact name"),
					Ops->GetNodeInfo(Call.Node).TypeId, FString(TEXT("self.K2_AttachToActor")));
			}
		});

		It(TEXT("subsystem getters create from the class reference and read it back"), [this]()
		{
			if (!Ready()) { return; }
			const FBlueprintDslNodeResult World = Ops->CreateMemberNode(
				EventGraph, TEXT("LevelInstanceSubsystem"), EBpMemberOpKind::Subsystem, FIntPoint::ZeroValue);
			TestTrue(FString::Printf(TEXT("(subsystem `LevelInstanceSubsystem`) creates (%s)"), *World.Error),
				World.bSuccess);
			if (World.Node)
			{
				const FBlueprintDslNodeInfo Info = Ops->GetNodeInfo(World.Node);
				TestEqual(TEXT("the getter reads back its class reference"),
					Info.TypeId, UE::BlueprintReferences::MakeReference(UE::BlueprintReferences::EReferenceVerb::Subsystem, TEXT("LevelInstanceSubsystem")));
				TestEqual(TEXT("a world subsystem takes the plain getter"),
					Info.NodeClass, FString(TEXT("K2Node_GetSubsystem")));
			}
			const FBlueprintDslNodeResult NotASubsystem = Ops->CreateMemberNode(
				EventGraph, TEXT("Actor"), EBpMemberOpKind::Subsystem, FIntPoint::ZeroValue);
			TestFalse(TEXT("(subsystem ...) refuses a class that is no subsystem"), NotASubsystem.bSuccess);
			const FBlueprintDslNodeResult WrongBase = Ops->CreateMemberNode(
				EventGraph, TEXT("LevelInstanceSubsystem"), EBpMemberOpKind::SubsystemFromPC, FIntPoint::ZeroValue);
			TestFalse(TEXT("(pcsubsystem ...) refuses a subsystem that is not per local player"), WrongBase.bSuccess);
		});

		It(TEXT("creates and refuses bound events by their member chain"), [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Getter = AddComponentGetter(TEXT("DslBoundComp"));
			if (!TestNotNull(TEXT("component getter"), Getter))
			{
				return;
			}
			TestTrue(TEXT("setup getter removed"), Ops->DeleteNode(Getter).bSuccess);
			const FBlueprintDslNodeResult Bound = Ops->CreateMemberNode(
				EventGraph, TEXT("self.DslBoundComp.OnComponentHit"), EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
			TestTrue(FString::Printf(TEXT("bound event creates (%s)"), *Bound.Error), Bound.bSuccess);
			if (Bound.Node)
			{
				TestEqual(TEXT("the node spells its member chain"),
					Ops->GetNodeInfo(Bound.Node).TypeId, UE::BlueprintReferences::MakeReference(UE::BlueprintReferences::EReferenceVerb::Entry, TEXT("self.DslBoundComp.OnComponentHit")));
				// One bound event per (component, delegate): creation refuses a second one, and a write adopts the first.
				const FBlueprintDslNodeResult Again = Ops->CreateMemberNode(
					EventGraph, TEXT("self.DslBoundComp.OnComponentHit"), EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
				TestFalse(TEXT("a repeat is refused"), Again.bSuccess);
				TestTrue(FString::Printf(TEXT("naming the existing node (got: %s)"), *Again.Error), Again.Error.Contains(TEXT("already implemented"), ESearchCase::CaseSensitive));
			}
			const FBlueprintDslNodeResult NoProp = Ops->CreateMemberNode(
				EventGraph, TEXT("self.NoSuchComp.OnComponentHit"), EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
			TestFalse(TEXT("an unknown component property refuses"), NoProp.bSuccess);
			TestTrue(FString::Printf(TEXT("error names the property (got: %s)"), *NoProp.Error),
				NoProp.Error.Contains(TEXT("NoSuchComp"), ESearchCase::CaseSensitive));
			const FBlueprintDslNodeResult NoDelegate = Ops->CreateMemberNode(
				EventGraph, TEXT("self.DslBoundComp.NoSuchDelegate"), EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
			TestFalse(TEXT("an unknown delegate refuses"), NoDelegate.bSuccess);
			TestTrue(FString::Printf(TEXT("error says no dispatcher exists (got: %s)"), *NoDelegate.Error),
				NoDelegate.Error.Contains(TEXT("no event dispatcher"), ESearchCase::CaseSensitive));
			// The editor's bound event spawner binds any object property, as a Widget Blueprint binds its widgets; other properties refuse.
			FEdGraphPinType ActorType;
			ActorType.PinCategory = UEdGraphSchema_K2::PC_Object;
			ActorType.PinSubCategoryObject = AActor::StaticClass();
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			if (TestTrue(TEXT("actor variable added"), FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("DslActorRef"), ActorType))
				&& TestTrue(TEXT("int variable added"), FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("DslIntVar"), IntType)))
			{
				FKismetEditorUtilities::CompileBlueprint(Blueprint);
				const FBlueprintDslNodeResult ActorBound = Ops->CreateMemberNode(
					EventGraph, TEXT("self.DslActorRef.OnDestroyed"), EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
				TestTrue(FString::Printf(TEXT("a non-component object property binds (%s)"), *ActorBound.Error), ActorBound.bSuccess);
				const FBlueprintDslNodeResult NotObject = Ops->CreateMemberNode(
					EventGraph, TEXT("self.DslIntVar.OnDestroyed"), EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
				TestFalse(TEXT("a property that holds no object refuses"), NotObject.bSuccess);
				TestFalse(TEXT("with an error"), NotObject.Error.IsEmpty());
			}
		});

		It(TEXT("creates input event nodes and owns their configuration"), [this]()
		{
			if (!Ready()) { return; }
			const FBlueprintDslNodeResult Key = Ops->CreateMemberNode(
				EventGraph, TEXT("Key|F5"), EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
			TestTrue(FString::Printf(TEXT("key event creates (%s)"), *Key.Error), Key.bSuccess);
			if (!Key.Node)
			{
				return;
			}
			TestEqual(TEXT("the node spells its family id"),
				Ops->GetNodeInfo(Key.Node).TypeId, UE::BlueprintReferences::GetNodeReference(*Key.Node));
			TestTrue(TEXT("and it is an entry that names the key"), IsEntryTypeId(Ops->GetNodeInfo(Key.Node).TypeId)
				&& Ops->GetNodeInfo(Key.Node).TypeId.EndsWith(EKeys::F5.ToString()));
			// Configuration writes the named keys and returns the rest to their defaults.
			TArray<TPair<FString, FString>> Pairs;
			Pairs.Emplace(TEXT("consume"), TEXT("false"));
			TestTrue(TEXT("config applies"), Ops->SetNodeConfig(Key.Node, Pairs).bSuccess);
			FBlueprintDslNodeInfo Info = Ops->GetNodeInfo(Key.Node);
			TArray<FString> Spelled;
			for (const TPair<FString, FString>& Pair : Info.Config)
			{
				Spelled.Add(Pair.Key + TEXT("=") + Pair.Value);
			}
			TestEqual(TEXT("only non-default values read back"),
				FString::Join(Spelled, TEXT(", ")), TEXT("consume=false"));
			TestTrue(TEXT("an empty write resets the flags"), Ops->SetNodeConfig(Key.Node, {}).bSuccess);
			TestTrue(TEXT("defaults spell nothing"), Ops->GetNodeInfo(Key.Node).Config.IsEmpty());
			const FBlueprintDslOpResult BadKey = Ops->SetNodeConfig(Key.Node, { { TEXT("flurb"), TEXT("true") } });
			TestFalse(TEXT("an unknown config key refuses"), BadKey.bSuccess);
			TestTrue(FString::Printf(TEXT("error lists the keys (got: %s)"), *BadKey.Error),
				BadKey.Error.Contains(TEXT("consume"), ESearchCase::CaseSensitive));
			const FBlueprintDslNodeResult BadName = Ops->CreateMemberNode(
				EventGraph, TEXT("Key|NoSuchKeyZZ"), EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
			TestFalse(TEXT("an unknown key name refuses"), BadName.bSuccess);
			TestTrue(FString::Printf(TEXT("error names the key (got: %s)"), *BadName.Error),
				BadName.Error.Contains(TEXT("NoSuchKeyZZ"), ESearchCase::CaseSensitive));
			// A node without configuration accepts only an empty list.
			UEdGraphNode* Print = PrintString(0, 300);
			if (TestNotNull(TEXT("plain node"), Print))
			{
				TestTrue(TEXT("empty config on a plain node succeeds"), Ops->SetNodeConfig(Print, {}).bSuccess);
				const FBlueprintDslOpResult NotConfigurable =
					Ops->SetNodeConfig(Print, { { TEXT("consume"), TEXT("false") } });
				TestFalse(TEXT("named config on a plain node refuses"), NotConfigurable.bSuccess);
			}
		});

		It(TEXT("creates an interface event override from its asset path spelling"), [this]()
		{
			if (!Ready()) { return; }
			/** Interface owners spell as /-rooted asset paths, which must not be mistaken for
			 *  enhanced input actions (the other /-rooted event family). */
			const FString InterfacePath = UniqueTempPackageName(TEXT("/Temp/DslInterface/BPI_DslTest"));
			UPackage* Package = CreatePackage(*InterfacePath);
			UBlueprint* Interface = FKismetEditorUtilities::CreateBlueprint(
				UInterface::StaticClass(), Package, FName(FPackageName::GetShortName(InterfacePath)), BPTYPE_Interface,
				UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
			if (!TestNotNull(TEXT("interface Blueprint"), Interface))
			{
				return;
			}
			UEdGraph* FnGraph = FBlueprintEditorUtils::CreateNewGraph(
				Interface, TEXT("DslIfaceThing"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddFunctionGraph<UFunction>(Interface, FnGraph, /*bIsUserCreated*/ true, nullptr);
			FKismetEditorUtilities::CompileBlueprint(Interface);
			if (!TestTrue(TEXT("interface implemented"), FBlueprintEditorUtils::ImplementNewInterface(
				Blueprint, Interface->GeneratedClass->GetClassPathName())))
			{
				return;
			}
			const FString MemberPath = InterfacePath + TEXT(".DslIfaceThing");
			const FBlueprintDslNodeResult Event = Ops->CreateMemberNode(EventGraph,
				MemberPath, EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
			TestTrue(FString::Printf(TEXT("interface event override creates (%s)"), *Event.Error), Event.bSuccess);
			if (Event.Node)
			{
				TestEqual(TEXT("the node spells the interface member"),
					Ops->GetNodeInfo(Event.Node).TypeId, UE::BlueprintReferences::MakeReference(UE::BlueprintReferences::EReferenceVerb::Entry, MemberPath));
			}
		});

		It(TEXT("creates an enhanced input event from its action asset path"), [this]()
		{
			if (!Ready()) { return; }
			UClass* ActionClass = FindFirstObject<UClass>(TEXT("InputAction"), EFindFirstObjectOptions::NativeFirst);
			if (!TestNotNull(TEXT("the EnhancedInput plugin's action class"), ActionClass))
			{
				return;
			}
			const FString ActionPath = UniqueTempPackageName(TEXT("/Temp/DslEnhancedInput/IA_DslTest"));
			const FString ActionId = TEXT("EnhancedInput|") + ActionPath;
			UPackage* Package = CreatePackage(*ActionPath);
			UObject* Asset = NewObject<UObject>(Package, ActionClass, FName(FPackageName::GetShortName(ActionPath)), RF_Public | RF_Standalone);
			if (!TestNotNull(TEXT("input action asset"), Asset))
			{
				return;
			}
			const FBlueprintDslNodeResult Event = Ops->CreateMemberNode(
				EventGraph, ActionId, EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
			TestTrue(FString::Printf(TEXT("enhanced input event creates (%s)"), *Event.Error), Event.bSuccess);
			if (!Event.Node)
			{
				return;
			}
			const FBlueprintDslNodeInfo Info = Ops->GetNodeInfo(Event.Node);
			TestEqual(TEXT("the node class comes from the EnhancedInput plugin"),
				Info.NodeClass, FString(TEXT("K2Node_EnhancedInputAction")));
			TestEqual(TEXT("the node spells its asset path"),
				Info.TypeId, UE::BlueprintReferences::GetNodeReference(*Info.Node));
			TestTrue(TEXT("and it is an entry that names the asset path"), IsEntryTypeId(Info.TypeId) && Info.TypeId.EndsWith(ActionPath));
			// One node per action per Blueprint: creation refuses a second one, and a write adopts the first.
			const FBlueprintDslNodeResult Again = Ops->CreateMemberNode(
				EventGraph, ActionId, EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
			TestFalse(TEXT("a repeat is refused"), Again.bSuccess);
			TestTrue(FString::Printf(TEXT("naming the existing node (got: %s)"), *Again.Error), Again.Error.Contains(TEXT("already implemented"), ESearchCase::CaseSensitive));
		});
	});

	Describe(TEXT("PinFacts"), [this]()
	{
		It(TEXT("states a pin's type as facts, unaffected by display-name qualifiers"), [this]()
		{
			// Type facts remain stable when the display name carries qualifiers such as "(by ref)".
			if (!Ready()) { return; }
			struct FCase
			{
				const TCHAR* VarName;
				UScriptStruct* (*Struct)();
				bool bArray;
				EBpContainerKind Container;
			};
			const FCase Cases[] = {
				{ TEXT("FactsVec"),    &TBaseStructure<FVector>::Get,    false, EBpContainerKind::None },
				{ TEXT("FactsRot"),    &TBaseStructure<FRotator>::Get,   false, EBpContainerKind::None },
				{ TEXT("FactsXform"),  &TBaseStructure<FTransform>::Get, false, EBpContainerKind::None },
				// An array of vectors is a container of vector elements.
				{ TEXT("FactsVecArr"), &TBaseStructure<FVector>::Get,    true,  EBpContainerKind::Array },
			};
			for (const FCase& Case : Cases)
			{
				FEdGraphPinType Type;
				Type.PinCategory = UEdGraphSchema_K2::PC_Struct;
				Type.PinSubCategoryObject = Case.Struct();
				Type.ContainerType = Case.bArray ? EPinContainerType::Array : EPinContainerType::None;
				if (!TestTrue(FString::Printf(TEXT("%s added"), Case.VarName),
					FBlueprintEditorUtils::AddMemberVariable(Blueprint, Case.VarName, Type)))
				{
					continue;
				}
				const FBlueprintDslNodeResult Getter = Ops->CreateNode(
					EventGraph, FString::Printf(TEXT("self.%s"), Case.VarName),
					FIntPoint::ZeroValue);
				if (!TestTrue(FString::Printf(TEXT("%s getter created (%s)"), Case.VarName, *Getter.Error),
					Getter.bSuccess))
				{
					continue;
				}
				const FBlueprintDslPinInfo* Out = PinNamed(Ops->GetNodeInfo(Getter.Node).OutputPins, Case.VarName);
				if (!TestNotNull(FString::Printf(TEXT("%s output pin"), Case.VarName), Out))
				{
					continue;
				}
				TestEqual(FString::Printf(TEXT("%s category"), Case.VarName),
					static_cast<int32>(Out->Facts.Category), static_cast<int32>(EBpPinCategory::Struct));
				TestTrue(FString::Printf(TEXT("%s struct (display was \"%s\")"), Case.VarName, *Out->TypeId),
					Out->Facts.Struct == Case.Struct());
				TestEqual(FString::Printf(TEXT("%s container"), Case.VarName),
					static_cast<int32>(Out->Facts.Container), static_cast<int32>(Case.Container));
			}
		});

		It(TEXT("gives a by-ref struct pin the same facts as the plain one"), [this]()
		{
			// A by-ref qualifier must not hide the underlying struct.
			if (!Ready()) { return; }
			const FBlueprintDslNodeResult Call = Ops->CreateNode(
				EventGraph, TEXT("KismetMathLibrary.GreaterGreater_VectorRotator"), FIntPoint::ZeroValue);
			if (!Call.bSuccess)
			{
				// Not every build exposes this library call; the facts are covered above regardless.
				return;
			}
			for (const FBlueprintDslPinInfo& Pin : Ops->GetNodeInfo(Call.Node).InputPins)
			{
				if (Pin.Facts.Category != EBpPinCategory::Struct)
				{
					continue;
				}
				TestTrue(FString::Printf(
					TEXT("struct pin \"%s\" (%s) reports its struct regardless of qualifiers"),
					*Pin.Name, *Pin.TypeId), Pin.Facts.Struct != nullptr);
			}
		});

		It(TEXT("tells reference pins from value pins by category"), [this]()
		{
			if (!Ready()) { return; }
			const FBlueprintDslNodeResult Valid = Ops->CreateNode(
				EventGraph, TEXT("KismetSystemLibrary.IsValid"), FIntPoint::ZeroValue);
			const FBlueprintDslNodeResult Print = Ops->CreateNode(
				EventGraph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint::ZeroValue);
			if (!TestTrue(FString::Printf(TEXT("IsValid created (%s)"), *Valid.Error), Valid.bSuccess)
				|| !TestTrue(FString::Printf(TEXT("PrintString created (%s)"), *Print.Error), Print.bSuccess))
			{
				return;
			}
			const FBlueprintDslNodeInfo ValidInfo = Ops->GetNodeInfo(Valid.Node);
			const FBlueprintDslNodeInfo PrintInfo = Ops->GetNodeInfo(Print.Node);
			const FBlueprintDslPinInfo* Object = PinNamed(ValidInfo.InputPins, TEXT("Object"));
			const FBlueprintDslPinInfo* Text = PinNamed(PrintInfo.InputPins, TEXT("InString"));
			TestTrue(TEXT("an object pin is a reference pin"), Object && IsReferencePin(Object->Facts));
			TestTrue(TEXT("a string pin is not"), Text && !IsReferencePin(Text->Facts));
		});
	});

	Describe(TEXT("PinDiagnostics"), [this]()
	{
		It(TEXT("reports out-of-range pins, incompatible connects, and non-links with pin listings"), [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* A = PrintString(0, 0);
			UEdGraphNode* B = PrintString(400, 0);
			FBlueprintDslNodeInfo AInfo = Ops->GetNodeInfo(A);
			const FBlueprintDslNodeInfo BInfo = Ops->GetNodeInfo(B);
			const FBlueprintDslPinInfo* AOut = PinOfType(AInfo.OutputPins, ExecType);
			const FBlueprintDslPinInfo* BExecIn = PinOfType(BInfo.InputPins, ExecType);
			const FBlueprintDslPinInfo* BStringIn = PinOfType(BInfo.InputPins, TEXT("String"));
			if (!AOut || !BExecIn || !BStringIn)
			{
				return;
			}

			const FBlueprintDslPinRef Bad{ A, 99, EGPD_Output };
			const FBlueprintDslOpResult OutOfRange = Ops->ConnectPins(Bad, BExecIn->PinId);
			TestFalse(TEXT("out-of-range pin fails"), OutOfRange.bSuccess);
			TestTrue(FString::Printf(TEXT("error names the index (got: %s)"), *OutOfRange.Error),
				OutOfRange.Error.Contains(TEXT("No output pin at index 99")));
			TestTrue(TEXT("error lists the node's pins"), OutOfRange.Error.Contains(TEXT("Pins on this node:")));

			const FBlueprintDslOpResult Mismatch = Ops->ConnectPins(AOut->PinId, BStringIn->PinId);
			TestFalse(TEXT("exec-to-data fails"), Mismatch.bSuccess);
			TestTrue(FString::Printf(TEXT("error explains the mismatch (got: %s)"), *Mismatch.Error),
				Mismatch.Error.Contains(TEXT("carries execution flow")));
			TestTrue(TEXT("error opens with the connect"), Mismatch.Error.Contains(TEXT("Could not connect")));
			TestTrue(TEXT("error lists both nodes' pins"), Mismatch.Error.Contains(TEXT("Pins on")));

			const FBlueprintDslOpResult NotLinked = Ops->DisconnectPins(AOut->PinId, BExecIn->PinId);
			TestFalse(TEXT("disconnecting a non-link fails"), NotLinked.bSuccess);
			TestTrue(FString::Printf(TEXT("error names the non-link (got: %s)"), *NotLinked.Error),
				NotLinked.Error.Contains(TEXT("are not connected.")));
		});
	});

	Describe(TEXT("CommentTier"), [this]()
	{
		It(TEXT("runs the whole comment-box lifecycle"), [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* A = PrintString(0, 0);
			UEdGraphNode* B = PrintString(400, 200);
			const FBlueprintDslNodeResult Made = Ops->AddCommentBox(EventGraph, TEXT("Label A\nsecond line"), { A, B });
			TestTrue(FString::Printf(TEXT("AddCommentBox succeeds (%s)"), *Made.Error), Made.bSuccess);
			if (!TestNotNull(TEXT("box node"), Made.Node))
			{
				return;
			}
			UEdGraphNode* Box = Made.Node;

			TestTrue(TEXT("box listed"), Ops->ListCommentBoxes(EventGraph).Contains(Box));

			FBlueprintDslCommentInfo Info = Ops->GetCommentInfo(Box);
			TestTrue(FString::Printf(TEXT("GetCommentInfo succeeds (%s)"), *Info.Error), Info.bSuccess);
			TestEqual(TEXT("text round trip"), Info.Text, FString(TEXT("Label A\nsecond line")));
			TestEqual(TEXT("default font size"), Info.FontSize, 18);
			TestTrue(TEXT("box has area"), Info.Size.X > 0 && Info.Size.Y > 0);
			const TArray<FString> Members = Paths(Info.RegisteredMembers);
			TestTrue(TEXT("both nodes registered"),
				Members.Contains(A->GetPathName()) && Members.Contains(B->GetPathName()));

			TestTrue(TEXT("SetCommentColor"), Ops->SetCommentColor(Box, FLinearColor::Red).bSuccess);
			const FIntPoint RectPos = Info.Position;
			const FIntPoint RectSize = Info.Size;
			TestTrue(TEXT("SetCommentFontSize"), Ops->SetCommentFontSize(Box, 48).bSuccess);
			Info = Ops->GetCommentInfo(Box);
			TestEqual(TEXT("color round trip"), Info.Color, FLinearColor::Red);
			TestEqual(TEXT("font round trip"), Info.FontSize, 48);
			// A larger title extends the rect top ((48-18)*2) so members stay clear of it.
			TestEqual(TEXT("font growth raises the rect top"), Info.Position.Y, RectPos.Y - 60);
			TestEqual(TEXT("font growth adds matching height"), Info.Size.Y, RectSize.Y + 60);

			TestTrue(TEXT("RemoveCommentBox"), Ops->RemoveCommentBox(Box).bSuccess);
			TestFalse(TEXT("box gone"), Ops->ListCommentBoxes(EventGraph).Contains(Box));

			const FBlueprintDslCommentInfo NotABox = Ops->GetCommentInfo(A);
			TestFalse(TEXT("non-comment read fails"), NotABox.bSuccess);
			TestTrue(TEXT("non-comment read carries error text"), !NotABox.Error.IsEmpty());
		});
	});

	/** Lowering wires one operand at a time, and Select, the Make container nodes, and the
	 *  promotable operators all take their pin types from the first wire and force the rest to
	 *  match. These cover the two operations that let operands of different types land together. */
	Describe(TEXT("WildcardPreTyping"), [this]()
	{
		It(TEXT("types a Select from the class its sibling options share"), [this]()
		{
			if (!Ready()) { return; }
			/** Static and skeletal mesh components are siblings: they meet at Mesh Component, which
			 *  is neither of them, so no wiring order alone can type this Select. */
			const FSourcePin StaticSource = AddSourcePin(TEXT("PreTypeSelectStatic"),
				ObjectPinType(UStaticMeshComponent::StaticClass()));
			const FSourcePin SkeletalSource = AddSourcePin(TEXT("PreTypeSelectSkeletal"),
				ObjectPinType(USkeletalMeshComponent::StaticClass()));
			if (StaticSource.Pin() == nullptr || SkeletalSource.Pin() == nullptr) { return; }
			const FBlueprintDslNodeResult Select = Ops->CreateMemberNode(
				EventGraph, TEXT("int"), EBpMemberOpKind::SelectOnType, FIntPoint(400, 0));
			if (!TestTrue(FString::Printf(TEXT("select created (%s)"), *Select.Error), Select.bSuccess))
			{
				return;
			}
			const FBlueprintDslPinRef OptionSources[] = { RefFor(StaticSource.Pin()), RefFor(SkeletalSource.Pin()) };
			if (!TestTrue(TEXT("the select pre-types from its option sources"),
				Ops->ResolveWildcardTerminal(Select.Node, OptionSources, {}).bValue))
			{
				return;
			}
			// Pre-typing reconstructs the node, so all of its pins are found again.
			UEdGraphPin* Option0 = Select.Node->FindPin(TEXT("Option 0"), EGPD_Input);
			UEdGraphPin* Option1 = Select.Node->FindPin(TEXT("Option 1"), EGPD_Input);
			UEdGraphPin* ReturnPin = Select.Node->FindPin(UEdGraphSchema_K2::PN_ReturnValue, EGPD_Output);
			if (!TestTrue(TEXT("the pre-typed select keeps its option and return pins"),
				Option0 != nullptr && Option1 != nullptr && ReturnPin != nullptr))
			{
				return;
			}
			check(Option0 && Option1 && ReturnPin);
			TestTrue(TEXT("both options resolve to the shared base class"),
				Option0->PinType.PinSubCategoryObject.Get() == UMeshComponent::StaticClass()
					&& Option1->PinType.PinSubCategoryObject.Get() == UMeshComponent::StaticClass());
			TestTrue(TEXT("the return pin matches the options"),
				ReturnPin->PinType.PinSubCategoryObject.Get() == UMeshComponent::StaticClass());
			TestTrue(TEXT("the static mesh option wires"),
				Ops->ConnectPins(RefFor(StaticSource.Pin()), RefFor(Option0)).bSuccess);
			Option1 = Select.Node->FindPin(TEXT("Option 1"), EGPD_Input);
			if (!TestNotNull(TEXT("Option 1 survives the first wire"), Option1))
			{
				return;
			}
			TestTrue(TEXT("the skeletal mesh option wires beside it"),
				Ops->ConnectPins(RefFor(SkeletalSource.Pin()), RefFor(Option1)).bSuccess);
			ReturnPin = Select.Node->FindPin(UEdGraphSchema_K2::PN_ReturnValue, EGPD_Output);
			TestTrue(TEXT("the shared base class survives both wires"),
				ReturnPin != nullptr
					&& ReturnPin->PinType.PinSubCategoryObject.Get() == UMeshComponent::StaticClass());

			// Without pre-typing the first option locks every other option to its exact class.
			const FBlueprintDslNodeResult Locked = Ops->CreateMemberNode(
				EventGraph, TEXT("int"), EBpMemberOpKind::SelectOnType, FIntPoint(400, 200));
			if (!TestTrue(FString::Printf(TEXT("second select created (%s)"), *Locked.Error), Locked.bSuccess))
			{
				return;
			}
			UEdGraphPin* LockedOption = Locked.Node->FindPin(TEXT("Option 0"), EGPD_Input);
			if (!TestNotNull(TEXT("the second select has an Option 0"), LockedOption))
			{
				return;
			}
			TestTrue(TEXT("its first option wires"),
				Ops->ConnectPins(RefFor(StaticSource.Pin()), RefFor(LockedOption)).bSuccess);
			UEdGraphPin* LockedSibling = Locked.Node->FindPin(TEXT("Option 1"), EGPD_Input);
			if (!TestNotNull(TEXT("its Option 1 survives that wire"), LockedSibling))
			{
				return;
			}
			TestFalse(TEXT("its sibling option is refused once the first decided the type"),
				Ops->ConnectPins(RefFor(SkeletalSource.Pin()), RefFor(LockedSibling)).bSuccess);
		});

		It(TEXT("types a Make Array from the class its sibling elements share"), [this]()
		{
			if (!Ready()) { return; }
			const FSourcePin StaticSource = AddSourcePin(TEXT("PreTypeArrayStatic"),
				ObjectPinType(UStaticMeshComponent::StaticClass()));
			const FSourcePin SkeletalSource = AddSourcePin(TEXT("PreTypeArraySkeletal"),
				ObjectPinType(USkeletalMeshComponent::StaticClass()));
			if (StaticSource.Pin() == nullptr || SkeletalSource.Pin() == nullptr) { return; }
			const FBlueprintDslNodeResult Make = Ops->CreateNode(
				EventGraph, MakeArrayType(), FIntPoint(400, 0));
			if (!TestTrue(FString::Printf(TEXT("make array created (%s)"), *Make.Error), Make.bSuccess))
			{
				return;
			}
			// A fresh Make Array carries one element pin; lowering grows the rest before wiring.
			if (!TestTrue(TEXT("a second element pin grows"), Ops->GrowNodePin(Make.Node).bValue))
			{
				return;
			}
			const FBlueprintDslPinRef ElementSources[] = { RefFor(StaticSource.Pin()), RefFor(SkeletalSource.Pin()) };
			if (!TestTrue(TEXT("the make array pre-types from its element sources"),
				Ops->ResolveWildcardTerminal(Make.Node, ElementSources, {}).bValue))
			{
				return;
			}
			UEdGraphPin* ArrayPin = Make.Node->FindPin(TEXT("Array"), EGPD_Output);
			UEdGraphPin* Element0 = Make.Node->FindPin(TEXT("[0]"), EGPD_Input);
			UEdGraphPin* Element1 = Make.Node->FindPin(TEXT("[1]"), EGPD_Input);
			if (!TestTrue(TEXT("the make array has its output and both element pins"),
				ArrayPin != nullptr && Element0 != nullptr && Element1 != nullptr))
			{
				return;
			}
			check(ArrayPin && Element0 && Element1);
			TestTrue(TEXT("the output stays an array of the shared base class"),
				ArrayPin->PinType.ContainerType == EPinContainerType::Array
					&& ArrayPin->PinType.PinSubCategoryObject.Get() == UMeshComponent::StaticClass());
			TestTrue(TEXT("both element pins follow the output"),
				Element0->PinType.PinSubCategoryObject.Get() == UMeshComponent::StaticClass()
					&& Element1->PinType.PinSubCategoryObject.Get() == UMeshComponent::StaticClass());
			TestTrue(TEXT("the static mesh element wires"),
				Ops->ConnectPins(RefFor(StaticSource.Pin()), RefFor(Element0)).bSuccess);
			Element1 = Make.Node->FindPin(TEXT("[1]"), EGPD_Input);
			if (!TestNotNull(TEXT("the second element pin survives the first wire"), Element1))
			{
				return;
			}
			TestTrue(TEXT("the skeletal mesh element wires beside it"),
				Ops->ConnectPins(RefFor(SkeletalSource.Pin()), RefFor(Element1)).bSuccess);
			ArrayPin = Make.Node->FindPin(TEXT("Array"), EGPD_Output);
			TestTrue(TEXT("the element type survives both wires"),
				ArrayPin != nullptr
					&& ArrayPin->PinType.PinSubCategoryObject.Get() == UMeshComponent::StaticClass());
		});

		It(TEXT("leads a promotable operator with an operand its operation has an overload for"), [this]()
		{
			if (!Ready()) { return; }
			/** Transform has no Multiply overload, so it is refused on a wildcard operand pin
			 *  outright. The scalar has one, so leading with the scalar gives the other pin a
			 *  concrete type that a promotion or an autocast can reach. */
			const FSourcePin TransformSource = AddSourcePin(TEXT("PreTypeOpTransform"),
				StructPinType(TBaseStructure<FTransform>::Get()));
			const FSourcePin ScalarSource = AddSourcePin(TEXT("PreTypeOpScalar"), DoublePinType());
			const FSourcePin VectorSource = AddSourcePin(TEXT("PreTypeOpVector"),
				StructPinType(TBaseStructure<FVector>::Get()));
			if (TransformSource.Pin() == nullptr || ScalarSource.Pin() == nullptr
				|| VectorSource.Pin() == nullptr)
			{
				return;
			}
			const FBlueprintDslNodeResult Multiply = Ops->CreateNode(
				EventGraph, TEXT("Utilities|Operators|Multiply"), FIntPoint(400, 0));
			if (!TestTrue(FString::Printf(TEXT("multiply created (%s)"), *Multiply.Error), Multiply.bSuccess))
			{
				return;
			}
			const FBlueprintDslPinRef TransformRef = RefFor(TransformSource.Pin());
			const FBlueprintDslPinRef ScalarRef = RefFor(ScalarSource.Pin());
			const FBlueprintDslPinRef VectorRef = RefFor(VectorSource.Pin());
			const FBlueprintDslPinRef TransformFirst[] = { TransformRef, ScalarRef };
			const FBlueprintDslPinRef ScalarFirst[] = { ScalarRef, TransformRef };
			const FBlueprintDslPinRef VectorFirst[] = { VectorRef, ScalarRef };
			TestEqual(TEXT("the scalar operand leads when the first has no overload"),
				Ops->PromotableSeedOperand(Multiply.Node, TransformFirst), 1);
			TestEqual(TEXT("document order stands when the first operand has an overload"),
				Ops->PromotableSeedOperand(Multiply.Node, ScalarFirst), INDEX_NONE);
			TestEqual(TEXT("a struct with overloads does not move"),
				Ops->PromotableSeedOperand(Multiply.Node, VectorFirst), INDEX_NONE);

			UEdGraphPin* PinA = Multiply.Node->FindPin(TEXT("A"), EGPD_Input);
			if (!TestNotNull(TEXT("the multiply has an A operand"), PinA))
			{
				return;
			}
			TestFalse(TEXT("the operand with no overload is refused on a wildcard pin"),
				Ops->ConnectPins(TransformRef, RefFor(PinA)).bSuccess);
			// The seeded order: the scalar is the second operand in the document and the first wired.
			UEdGraphPin* PinB = Multiply.Node->FindPin(TEXT("B"), EGPD_Input);
			if (!TestNotNull(TEXT("the multiply has a B operand"), PinB))
			{
				return;
			}
			TestTrue(TEXT("the scalar wires into B"), Ops->ConnectPins(ScalarRef, RefFor(PinB)).bSuccess);
			PinA = Multiply.Node->FindPin(TEXT("A"), EGPD_Input);
			TestTrue(TEXT("A leaves Wildcard once B decided the overload"),
				PinA != nullptr && PinA->PinType.PinCategory != UEdGraphSchema_K2::PC_Wildcard);
		});

		It(TEXT("lands both operands of a mixed vector-by-scalar multiply in document order"), [this]()
		{
			if (!Ready()) { return; }
			const FSourcePin VectorSource = AddSourcePin(TEXT("MixedOpVector"),
				StructPinType(TBaseStructure<FVector>::Get()));
			const FSourcePin ScalarSource = AddSourcePin(TEXT("MixedOpScalar"), DoublePinType());
			if (VectorSource.Pin() == nullptr || ScalarSource.Pin() == nullptr) { return; }
			const FBlueprintDslNodeResult Multiply = Ops->CreateNode(
				EventGraph, TEXT("Utilities|Operators|Multiply"), FIntPoint(400, 0));
			if (!TestTrue(FString::Printf(TEXT("multiply created (%s)"), *Multiply.Error), Multiply.bSuccess))
			{
				return;
			}
			UEdGraphPin* PinA = Multiply.Node->FindPin(TEXT("A"), EGPD_Input);
			if (!TestNotNull(TEXT("the multiply has an A operand"), PinA))
			{
				return;
			}
			TestTrue(TEXT("the vector wires into A"),
				Ops->ConnectPins(RefFor(VectorSource.Pin()), RefFor(PinA)).bSuccess);
			/** Wiring A promoted B to Vector. The scalar still lands, because the schema offers the
			 *  autocast from a real to a vector, which is why this order needs no seeding. */
			UEdGraphPin* PinB = Multiply.Node->FindPin(TEXT("B"), EGPD_Input);
			if (!TestNotNull(TEXT("the multiply has a B operand"), PinB))
			{
				return;
			}
			TestTrue(TEXT("the scalar wires into B beside it"),
				Ops->ConnectPins(RefFor(ScalarSource.Pin()), RefFor(PinB)).bSuccess);
			PinA = Multiply.Node->FindPin(TEXT("A"), EGPD_Input);
			PinB = Multiply.Node->FindPin(TEXT("B"), EGPD_Input);
			TestTrue(TEXT("both operands keep their connection"),
				PinA != nullptr && PinA->LinkedTo.Num() == 1
					&& PinB != nullptr && PinB->LinkedTo.Num() == 1);
		});
	});

	Describe(TEXT("EvidenceFixes"), [this]()
	{
		It(TEXT("builds a delegate bind as the editor does, its target typed by the declaring class"), [this]()
		{
			if (!Ready()) { return; }
			const FBlueprintDslNodeResult Bound = Ops->CreateMemberNode(
				EventGraph, TEXT("self.OnActorHit"), EBpMemberOpKind::AddDelegate, FIntPoint::ZeroValue);
			if (!TestTrue(FString::Printf(TEXT("bind created (%s)"), *Bound.Error), Bound.bSuccess))
			{
				return;
			}
			// A written target and the implicit self both wire into this pin, so it takes any actor.
			UEdGraphPin* Target = Bound.Node->FindPin(TEXT("self"), EGPD_Input);
			TestTrue(TEXT("the target pin carries the declaring class, not this Blueprint"),
				Target != nullptr
					&& Cast<UClass>(Target->PinType.PinSubCategoryObject.Get()) != nullptr
					&& Cast<UClass>(Target->PinType.PinSubCategoryObject.Get())->GetName() == TEXT("Actor"));
		});

		It(TEXT("normalizes a stale reference-pin zero to the empty default"), [this]()
		{
			if (!Ready()) { return; }
			const FBlueprintDslNodeResult Call = Ops->CreateNode(
				EventGraph, TEXT("KismetSystemLibrary.GetDisplayName"), FIntPoint::ZeroValue);
			if (!TestTrue(FString::Printf(TEXT("call created (%s)"), *Call.Error), Call.bSuccess))
			{
				return;
			}
			UEdGraphPin* ObjectPin = Call.Node->FindPin(TEXT("Object"), EGPD_Input);
			if (!TestNotNull(TEXT("the object pin exists"), ObjectPin))
			{
				return;
			}
			const FBlueprintDslOpResult Set = Ops->SetPinValue(RefFor(ObjectPin), TEXT("0"));
			TestTrue(FString::Printf(TEXT("a stale \"0\" applies as the empty default (%s)"), *Set.Error),
				Set.bSuccess);
			TestTrue(TEXT("the pin holds no value afterwards"), ObjectPin->DefaultValue.IsEmpty());
		});

		It(TEXT("reads back every terminal type it spells"), [this]()
		{
			using K2 = UEdGraphSchema_K2;
			auto Type = [](FName Category, FName SubCategory = NAME_None, UObject* Object = nullptr)
			{
				FEdGraphPinType Result;
				Result.PinCategory = Category;
				Result.PinSubCategory = SubCategory;
				Result.PinSubCategoryObject = Object;
				return Result;
			};
			UEnum* Reason = StaticEnum<EEndPlayReason::Type>();
			const FEdGraphPinType Types[] = {
				Type(K2::PC_SoftObject, NAME_None, AActor::StaticClass()), Type(K2::PC_SoftClass, NAME_None, AActor::StaticClass()),
				Type(K2::PC_Object, NAME_None, AActor::StaticClass()), Type(K2::PC_Class, NAME_None, AActor::StaticClass()),
				Type(K2::PC_Object, NAME_None, UObject::StaticClass()), Type(K2::PC_Interface, NAME_None, UInterface::StaticClass()),
				Type(K2::PC_Struct, NAME_None, TBaseStructure<FVector>::Get()), Type(K2::PC_Byte, NAME_None, Reason),
				Type(K2::PC_Byte, K2::PSC_Bitmask, Reason), Type(K2::PC_Int, K2::PSC_Bitmask, Reason),
				Type(K2::PC_Byte, K2::PSC_Bitmask), Type(K2::PC_Int, K2::PSC_Bitmask),
				Type(K2::PC_Boolean), Type(K2::PC_Byte), Type(K2::PC_Int), Type(K2::PC_Int64),
				Type(K2::PC_Real, K2::PC_Float), Type(K2::PC_Real, K2::PC_Double),
				Type(K2::PC_Name), Type(K2::PC_String), Type(K2::PC_Text),
			};
			for (const FEdGraphPinType& Wanted : Types)
			{
				const FString Text = UE::BlueprintReferences::PinTypeToText(Wanted);
				FEdGraphPinType Read;
				FString ReadError;
				TestTrue(FString::Printf(TEXT("\"%s\" reads back as the type it spells"), *Text),
					UE::BlueprintReferences::PinTypeFromText(Text, Read, ReadError) && Read == Wanted);
			}
		});

		It(TEXT("retypes a container half from a type spelling and refuses the rest"), [this]()
		{
			if (!Ready()) { return; }
			const FBlueprintDslNodeResult Make = Ops->CreateNode(
				EventGraph, TEXT("|MakeArray"), FIntPoint::ZeroValue);
			if (!TestTrue(FString::Printf(TEXT("make array created (%s)"), *Make.Error), Make.bSuccess))
			{
				return;
			}
			const FBlueprintDslBoolResult Named = Ops->RetypeWildcardTerminal(
				Make.Node, TEXT("Name"), /*bValueHalf*/ false);
			TestTrue(TEXT("a primitive spelling applies"), Named.bSuccess && Named.bValue);
			UEdGraphPin* Element = Make.Node->FindPin(TEXT("[0]"), EGPD_Input);
			TestTrue(TEXT("the element pin carries the type"),
				Element != nullptr && Element->PinType.PinCategory == UEdGraphSchema_K2::PC_Name);
			const FBlueprintDslBoolResult Again = Ops->RetypeWildcardTerminal(
				Make.Node, TEXT("String"), /*bValueHalf*/ false);
			TestTrue(TEXT("an already-typed half declines"), Again.bSuccess && !Again.bValue);
			const FBlueprintDslNodeResult Other = Ops->CreateNode(
				EventGraph, TEXT("|MakeArray"), FIntPoint(0, 300));
			if (Other.bSuccess)
			{
				const FBlueprintDslBoolResult Unknown = Ops->RetypeWildcardTerminal(
					Other.Node, TEXT("NoSuchType Object Reference"), /*bValueHalf*/ false);
				TestTrue(TEXT("a spelling naming no type declines"), Unknown.bSuccess && !Unknown.bValue);
				const FBlueprintDslBoolResult Object = Ops->RetypeWildcardTerminal(
					Other.Node, TEXT("Actor Object Reference"), /*bValueHalf*/ false);
				UEdGraphPin* OtherElement = Other.Node->FindPin(TEXT("[0]"), EGPD_Input);
				TestTrue(TEXT("an object spelling applies"), Object.bSuccess && Object.bValue && OtherElement
					&& OtherElement->PinType.PinSubCategoryObject.Get() == AActor::StaticClass());
			}
			FEdGraphPinType Flags;
			Flags.PinCategory = UEdGraphSchema_K2::PC_Int;
			Flags.PinSubCategory = UEdGraphSchema_K2::PSC_Bitmask;
			Flags.PinSubCategoryObject = StaticEnum<EEndPlayReason::Type>();
			TestEqualSensitive(TEXT("a bitmask spells its enum"), UE::BlueprintReferences::PinTypeToText(Flags), FString(TEXT("EEndPlayReason Bitmask Integer")));
			const FBlueprintDslNodeResult Masks = Ops->CreateNode(EventGraph, TEXT("|MakeArray"), FIntPoint(0, 600));
			if (Masks.bSuccess)
			{
				const FBlueprintDslBoolResult Masked = Ops->RetypeWildcardTerminal(Masks.Node, UE::BlueprintReferences::PinTypeToText(Flags), /*bValueHalf*/ false);
				UEdGraphPin* MaskElement = Masks.Node->FindPin(TEXT("[0]"), EGPD_Input);
				TestTrue(TEXT("a bitmask spelling applies with its enum"), Masked.bValue && MaskElement
					&& MaskElement->PinType.PinSubCategory == UEdGraphSchema_K2::PSC_Bitmask
					&& MaskElement->PinType.PinSubCategoryObject.Get() == StaticEnum<EEndPlayReason::Type>());
			}
		});

		It(TEXT("comment nesting follows registration and never the order boxes are listed in"), [this]()
		{
			/** Raise and layout list comment boxes in different orders; a read must nest them the
			 * same way the write did, so the shared parent computation cannot depend on order. */
			if (!Ready()) { return; }
			auto MakeBox = [this](int32 X, int32 Y, int32 Size)
			{
				UEdGraphNode_Comment* Box = NewObject<UEdGraphNode_Comment>(EventGraph);
				Box->NodePosX = X;
				Box->NodePosY = Y;
				Box->NodeWidth = Size;
				Box->NodeHeight = Size;
				Box->CreateNewGuid();
				EventGraph->AddNode(Box, false, false);
				return Box;
			};
			auto RectsOf = [](const TArray<UEdGraphNode*>& Boxes)
			{
				TArray<FIntRect> Rects;
				for (const UEdGraphNode* Box : Boxes)
				{
					Rects.Add(FIntRect(FIntPoint(Box->NodePosX, Box->NodePosY),
						FIntPoint(Box->NodePosX + Box->NodeWidth, Box->NodePosY + Box->NodeHeight)));
				}
				return Rects;
			};
			// Two equal-area unregistered boxes both enclose a small third; the pick must not flap.
			TArray<UEdGraphNode*> Boxes = { MakeBox(0, 0, 400), MakeBox(0, 0, 400), MakeBox(100, 100, 100) };
			TArray<TSet<const UEdGraphNode*>> Unregistered;
			Unregistered.SetNum(Boxes.Num());
			const TArray<int32> Forward = CommentBoxParents(Boxes, Unregistered, RectsOf(Boxes));
			const UEdGraphNode* InnerParent = Forward[2] != INDEX_NONE ? Boxes[Forward[2]] : nullptr;
			Algo::Reverse(Boxes);
			const TArray<int32> Reversed = CommentBoxParents(Boxes, Unregistered, RectsOf(Boxes));
			TestTrue(TEXT("the inner box keeps the same parent when the boxes are listed in reverse"),
				InnerParent != nullptr && Reversed[0] != INDEX_NONE && Boxes[Reversed[0]] == InnerParent);
			// Registered boxes nest by strict superset whatever their rectangles say.
			TArray<UEdGraphNode*> Chain = { MakeBox(0, 0, 10), MakeBox(0, 0, 10) };
			TArray<TSet<const UEdGraphNode*>> Sets = { { Boxes[0], Boxes[1] }, { Boxes[0] } };
			const TArray<int32> Nested = CommentBoxParents(Chain, Sets, RectsOf(Chain));
			TestTrue(TEXT("the strict subset nests inside the superset"), Nested[0] == INDEX_NONE && Nested[1] == 0);
			Sets[1] = Sets[0];
			const TArray<int32> Siblings = CommentBoxParents(Chain, Sets, RectsOf(Chain));
			TestTrue(TEXT("identical registrations stay siblings"),
				Siblings[0] == INDEX_NONE && Siblings[1] == INDEX_NONE);
		});
	});
}
} // namespace BlueprintDslKismetOpsTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
