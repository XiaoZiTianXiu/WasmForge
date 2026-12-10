// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslDomain.h"
#include "BlueprintDslDomainInternal.h"
#include "BlueprintDslRaise.h"
#include "BlueprintDslShared.h"
#include "BlueprintDslSupport.h"
#include "BlueprintDslTestBlueprint.h"
#include "BlueprintDslTestFixture.h"
#include "BlueprintDslToolset.h"

#include "Animation/AnimBlueprint.h"
#include "Animation/AnimBlueprintGeneratedClass.h"
#include "Animation/AnimInstance.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "BlueprintActionDatabase.h"
#include "BlueprintReferences/BlueprintReferenceGrammar.h"
#include "BlueprintFunctionNodeSpawner.h"
#include "BlueprintNodeBinder.h"
#include "BlueprintNodeSpawner.h"
#include "BlueprintVariableNodeSpawner.h"
#include "BlueprintEditorLibrary.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameModeBase.h"
#include "GameplayTagContainer.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslFormatter.h"
#include "GraphDsl/DslParser.h"
#include "GraphDsl/GraphDslService.h"
#include "GraphDsl/GraphDslTestKit.h"
#include "InputCoreTypes.h"
#include "Internationalization/StringTableRegistry.h"
#include "K2Node_ActorBoundEvent.h"
#include "K2Node_CallFunction.h"
#include "K2Node_Composite.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_Event.h"
#include "K2Node_InputKey.h"
#include "K2Node_Knot.h"
#include "K2Node_Literal.h"
#include "K2Node_VariableGet.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetStringLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet/KismetTextLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "UObject/Package.h"
#include "UObject/TopLevelAssetPath.h"

namespace BlueprintDslDomainTest
{
	constexpr EAutomationTestFlags SpecFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter | EAutomationTestFlags::CriticalPriority;
}

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslDomainTestScope
{

using namespace UE::GraphDsl;
using namespace UE::GraphDsl::BlueprintDsl;

// Domain integration, compile-error comparison, and incremental-operation fallback.
BEGIN_DEFINE_SPEC(FBlueprintDslDomainSpec, "GraphDsl.Blueprint.Domain", BlueprintDslDomainTest::SpecFlags)
	// Two getter binds, a shared '+' bind, and two statements keep every bind referenced twice.
	static constexpr const TCHAR* WiredDoc = TEXT(
		"(event `Wired`\n"
		"\t(bind pa (`self.K2_GetActorLocation`))\n"
		"\t(bind pb (`self.K2_GetActorLocation`))\n"
		"\t(bind sum (+ pa pb))\n"
		"\t(`self.K2_SetActorLocation` (+ sum pa))\n"
		"\t(`self.K2_SetActorLocation` (+ sum pb)))\n");
	static constexpr const TCHAR* HomeDoc = TEXT(
		"(event `Home`\n"
		"\t(`KismetSystemLibrary.PrintString` \"hi\"))\n");
	// Each getter feeds two separate statements, so the raise must keep its bind.
	static constexpr const TCHAR* TwoEventDoc = TEXT(
		"(event `A`\n"
		"\t(bind pa (`self.K2_GetActorLocation`))\n"
		"\t(`self.K2_SetActorLocation` pa)\n"
		"\t(`self.K2_SetActorLocation` pa))\n"
		"(event `B`\n"
		"\t(bind pb (`self.K2_GetActorLocation`))\n"
		"\t(`self.K2_SetActorLocation` pb)\n"
		"\t(`self.K2_SetActorLocation` pb))\n");

	// An override entry calling the parent implementation the base Blueprint supplies.
	static constexpr const TCHAR* ParentCallDoc = TEXT(
		"(event `self.ReceiveBeginPlay`\n"
		"\t(`parent.ReceiveBeginPlay`))\n");
	static constexpr const TCHAR* BeginPlayEntry = TEXT("self.ReceiveBeginPlay");
	static constexpr const TCHAR* ParentCallType = TEXT("parent.ReceiveBeginPlay");
	static constexpr const TCHAR* BeginPlayEvent = TEXT("ReceiveBeginPlay");

	// An asset-like scratch Blueprint using the shared fixture's package and lifetime handling.
	struct FBlueprintAssetFixture : UE::GraphDsl::TestKit::TGraphDslAssetFixture<UBlueprint>
	{
		explicit FBlueprintAssetFixture(const TCHAR* PackageName, const TCHAR* AssetName)
			: TGraphDslAssetFixture<UBlueprint>(PackageName, AssetName,
				[](UPackage* OuterPackage, const TCHAR* Name)
				{
					return FKismetEditorUtilities::CreateBlueprint(
						AActor::StaticClass(), OuterPackage, FName(Name), BPTYPE_Normal,
						UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
				})
		{
			// Palette actions for the Blueprint's own members require a non-transient package.
			Package->ClearFlags(RF_Transient);
		}
	};

	UBlueprint* Blueprint = nullptr;
	UEdGraph* EventGraph = nullptr;
	// Only the tests needing palette actions off their own Blueprint build one.
	TUniquePtr<FBlueprintAssetFixture> AssetScratch;
	// The override chain's base class; only the parent-call test builds one.
	UBlueprint* ParentBlueprint = nullptr;
	TArray<FDslForm> Raised;

	static FBlueprintDslDomain& Domain()
	{
		return FBlueprintDslDomain::Get();
	}

	static FBlueprintDslOps& Ops()
	{
		return NativeOps();
	}

	bool SetUpScratch(UClass* ParentClass = AActor::StaticClass())
	{
		if (Blueprint != nullptr)
		{
			// Let the scratch BeforeEach made go when a test wants another parent class.
			Blueprint->ClearFlags(RF_Standalone);
		}
		const FName Name = MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("GraphDslDomainTestBP"));
		Blueprint = FKismetEditorUtilities::CreateBlueprint(
			ParentClass, GetTransientPackage(), Name, BPTYPE_Normal,
			UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
		if (!TestNotNull(TEXT("scratch Blueprint created"), Blueprint))
		{
			return false;
		}
		check(Blueprint);
		Blueprint->SetFlags(RF_Transient);
		const TArray<FBlueprintDslGraphInfo> Infos = Ops().GetGraphInfos(Blueprint);
		if (!TestTrue(TEXT("GetGraphInfos returned target graphs"), Infos.Num() > 0))
		{
			return false;
		}
		EventGraph = Infos[0].Graph;
		return EventGraph != nullptr;
	}

	// Replaces the transient scratch with one eligible for the engine action database.
	bool SetUpAssetScratch()
	{
		if (Blueprint != nullptr)
		{
			// Let the transient one BeforeEach made go, now that nothing points at it.
			Blueprint->ClearFlags(RF_Standalone);
		}
		Blueprint = nullptr;
		EventGraph = nullptr;
		const FString PackageName = FString::Printf(
			// Hex digits only; the base64 formats can emit characters a package name should avoid.
			TEXT("/Temp/GraphDslDomainTest_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		AssetScratch = MakeUnique<FBlueprintAssetFixture>(*PackageName, TEXT("ProbeBP"));
		Blueprint = AssetScratch->Asset;
		if (!TestNotNull(TEXT("scratch asset Blueprint created"), Blueprint))
		{
			return false;
		}
		check(Blueprint);
		// CreateBlueprint supplies RF_Public, and the fixture's package is no longer transient.
		if (!TestTrue(TEXT("the scratch Blueprint counts as an asset"), Blueprint->IsAsset()))
		{
			return false;
		}
		const TArray<FBlueprintDslGraphInfo> Infos = Ops().GetGraphInfos(Blueprint);
		if (!TestTrue(TEXT("GetGraphInfos returned target graphs"), Infos.Num() > 0))
		{
			return false;
		}
		EventGraph = Infos[0].Graph;
		return EventGraph != nullptr;
	}

	/** Adds a dispatcher member and signature graph. The signature is required for delegate
	 * assignment nodes to create their backing event. */
	bool AddDispatcher(const FName& DispatcherName)
	{
		FEdGraphPinType DelegateType;
		DelegateType.PinCategory = UEdGraphSchema_K2::PC_MCDelegate;
		if (!TestTrue(TEXT("dispatcher variable added"),
			FBlueprintEditorUtils::AddMemberVariable(Blueprint, DispatcherName, DelegateType)))
		{
			return false;
		}
		UEdGraph* SigGraph = FBlueprintEditorUtils::CreateNewGraph(
			Blueprint, DispatcherName, UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		if (!TestNotNull(TEXT("signature graph created"), SigGraph))
		{
			return false;
		}
		SigGraph->bEditable = false;
		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
		Schema->CreateDefaultNodesForGraph(*SigGraph);
		Schema->CreateFunctionGraphTerminators(*SigGraph, static_cast<UClass*>(nullptr));
		Schema->AddExtraFunctionFlags(SigGraph, FUNC_BlueprintCallable | FUNC_BlueprintEvent | FUNC_Public);
		Schema->MarkFunctionEntryAsEditable(SigGraph, true);
		Blueprint->DelegateSignatureGraphs.Add(SigGraph);
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
		// The dispatcher's own actions, the assignment among them, exist only after a rebuild.
		FBlueprintActionDatabase::Get().RefreshAssetActions(Blueprint);
		return true;
	}

	bool Ready() const
	{
		return Blueprint != nullptr && EventGraph != nullptr;
	}

	int32 CustomEventCount() const
	{
		int32 Count = 0;
		for (const UEdGraphNode* Node : EventGraph->Nodes)
		{
			Count += (Node != nullptr && Node->IsA<UK2Node_CustomEvent>()) ? 1 : 0;
		}
		return Count;
	}

	bool LowerDoc(const FString& Doc)
	{
		TValueOrError<TArray<FDslForm>, FDslParseError> Parsed = FDslParser::Parse(Doc);
		if (Parsed.HasError())
		{
			AddError(FString::Printf(TEXT("parse failed: %s"), *Parsed.GetError().Message));
			return false;
		}
		TArray<FString> Warnings;
		FGraphDslError Error;
		const bool bLowered = Domain().Lower(Blueprint, FString(), Parsed.GetValue(), Warnings, Error);
		return TestTrue(FString::Printf(TEXT("lower succeeded (%s)"), *Error.FormatForModel()), bLowered);
	}

	bool RaiseAll()
	{
		Raised.Reset();
		FGraphDslError Error;
		const bool bRaised = Domain().Raise(Blueprint, FString(), Raised, Error);
		return TestTrue(FString::Printf(TEXT("raise succeeded (%s)"), *Error.FormatForModel()), bRaised);
	}

	const FDslForm* FindEntry(const FString& Name) const
	{
		for (const FDslForm& Form : Raised)
		{
			if (Form.Kind == EDslFormKind::List && Form.Items.Num() >= 2
				&& Form.Items[1].Kind == EDslFormKind::Symbol
				&& Form.Items[1].StringValue.Equals(Name, ESearchCase::CaseSensitive))
			{
				return &Form;
			}
		}
		return nullptr;
	}

	static bool IsExactBind(const FDslForm& Form)
	{
		return Form.Kind == EDslFormKind::List
			&& Form.Head().Equals(TEXT("bind"), ESearchCase::CaseSensitive)
			&& Form.Items.Num() == 3
			&& Form.Items[1].Kind == EDslFormKind::Symbol
			&& Form.Items[2].Kind == EDslFormKind::List;
	}

	static const FDslForm* FindBindByHead(const FDslForm& Entry, const FString& Head)
	{
		for (const FDslForm& Item : Entry.Items)
		{
			if (IsExactBind(Item) && Item.Items[2].Head().Equals(Head, ESearchCase::CaseSensitive))
			{
				return &Item;
			}
		}
		return nullptr;
	}

	static const FDslForm* FindBindByName(const FDslForm& Entry, const FString& Name)
	{
		for (const FDslForm& Item : Entry.Items)
		{
			if (IsExactBind(Item) && Item.Items[1].StringValue.Equals(Name, ESearchCase::CaseSensitive))
			{
				return &Item;
			}
		}
		return nullptr;
	}

	UEdGraphNode* NodeById(const FString& NodeId) const
	{
		for (const FBlueprintDslGraphInfo& Info : Ops().GetGraphInfos(Blueprint))
		{
			for (UEdGraphNode* Node : Ops().GetNodes(Info.Graph))
			{
				if (Node && Node->GetPathName().Equals(NodeId, ESearchCase::CaseSensitive))
				{
					return Node;
				}
			}
		}
		return nullptr;
	}

	UEdGraphNode* NodeByTypeId(UEdGraph* Graph, const FString& TypeId) const
	{
		for (UEdGraphNode* Node : Ops().GetNodes(Graph))
		{
			if (Ops().GetNodeInfo(Node).TypeId.Equals(TypeId, ESearchCase::CaseSensitive))
			{
				return Node;
			}
		}
		return nullptr;
	}

	TArray<FString> AllNodePaths() const
	{
		TArray<FString> Paths;
		for (const FBlueprintDslGraphInfo& Info : Ops().GetGraphInfos(Blueprint))
		{
			for (const UEdGraphNode* Node : Ops().GetNodes(Info.Graph))
			{
				if (Node)
				{
					Paths.Add(Node->GetPathName());
				}
			}
		}
		Paths.Sort();
		return Paths;
	}

	FDslForm ParseForm(const FString& Snippet)
	{
		TValueOrError<TArray<FDslForm>, FDslParseError> Parsed = FDslParser::Parse(Snippet);
		if (Parsed.HasError() || Parsed.GetValue().Num() != 1)
		{
			AddError(FString::Printf(TEXT("snippet did not parse to one form: %s"), *Snippet));
			return FDslForm::MakeList();
		}
		return Parsed.GetValue()[0];
	}

	static FGraphDslOpContext EntryCtx(const TCHAR* Entry, const TCHAR* Scope = TEXT(""))
	{
		FGraphDslOpContext Ctx;
		Ctx.Scope = Scope;
		Ctx.Entry = Entry;
		return Ctx;
	}

	bool ExpectOp(const TCHAR* What, EGraphDslOpResult Result, EGraphDslOpResult Expected)
	{
		auto Name = [](EGraphDslOpResult Value)
		{
			switch (Value)
			{
			case EGraphDslOpResult::Succeeded: return TEXT("Succeeded");
			case EGraphDslOpResult::NotImplemented: return TEXT("NotImplemented");
			default: return TEXT("Failed");
			}
		};
		return TestTrue(FString::Printf(TEXT("%s: expected %s, got %s"), What, Name(Expected), Name(Result)),
			Result == Expected);
	}

	EGraphDslOpResult CreateFromSnippet(const FGraphDslOpContext& Ctx, const FString& Snippet, FString* OutNodeId = nullptr)
	{
		FString NodeId;
		FGraphDslError Error;
		const EGraphDslOpResult Result = Domain().CreateNode(Blueprint, Ctx, TEXT("t"), ParseForm(Snippet), NodeId, Error);
		if (OutNodeId != nullptr)
		{
			*OutNodeId = NodeId;
		}
		return Result;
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
			if (Pin.Name.Equals(Name, ESearchCase::CaseSensitive))
			{
				return &Pin;
			}
		}
		return nullptr;
	}

	static bool HasExecPin(const FBlueprintDslNodeInfo& Info)
	{
		for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
		{
			if (IsExecPin(Pin))
			{
				return true;
			}
		}
		for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
		{
			if (IsExecPin(Pin))
			{
				return true;
			}
		}
		return false;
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
		const FName Name = MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("GraphDslDomainTestParentBP"));
		ParentBlueprint = FKismetEditorUtilities::CreateBlueprint(
			AActor::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal,
			UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
		if (!TestNotNull(TEXT("parent Blueprint created"), ParentBlueprint))
		{
			return false;
		}
		ParentBlueprint->SetFlags(RF_Transient);
		const TArray<FBlueprintDslGraphInfo> ParentInfos = Ops().GetGraphInfos(ParentBlueprint);
		if (!TestTrue(TEXT("parent Blueprint has an event page"), ParentInfos.Num() > 0))
		{
			return false;
		}
		FindOrAddOverrideEvent(ParentBlueprint, ParentInfos[0].Graph, BeginPlayEvent);
		if (!TestTrue(TEXT("parent Blueprint compiles"), Ops().CompileBlueprint(ParentBlueprint).bSuccess))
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
		const TArray<FBlueprintDslGraphInfo> Infos = Ops().GetGraphInfos(Blueprint);
		if (!TestTrue(TEXT("child Blueprint has an event page"), Infos.Num() > 0))
		{
			return false;
		}
		EventGraph = Infos[0].Graph;
		return true;
	}

	// A custom event renamed onto a native parent function is a deterministic compile error.
	UEdGraphNode* AddConflictEvent(UEdGraph* Graph, const TCHAR* TypeId, const TCHAR* NativeName)
	{
		const FBlueprintDslNodeResult Event = Ops().CreateMemberNode(Graph, TypeId, EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
		TestTrue(FString::Printf(TEXT("conflict event created (%s)"), *Event.Error), Event.bSuccess);
		UK2Node_CustomEvent* Custom = Cast<UK2Node_CustomEvent>(Event.Node);
		if (Custom != nullptr)
		{
			Custom->Modify();
			Custom->CustomFunctionName = NativeName;
		}
		return Event.Node;
	}

	// An event-wired call node whose function graph is then deleted errors on every compile.
	struct FStaleCall
	{
		FBlueprintDslPinRef EventThen;
		FBlueprintDslPinRef CallExecIn;
		bool bWired = false;
	};

	/** EventNode must already exist: creating one recompiles the skeleton class and would
	 *  invalidate the function this resolves, which is why it resolves by name here. */
	FStaleCall MakeCallSite(UEdGraphNode* EventNode, const TCHAR* FunctionName, bool bWire)
	{
		FStaleCall Result;
		UClass* Skeleton = Blueprint->SkeletonGeneratedClass
			? Blueprint->SkeletonGeneratedClass : Blueprint->GeneratedClass;
		UFunction* Function = Skeleton ? Skeleton->FindFunctionByName(FunctionName) : nullptr;
		if (!TestNotNull(FString::Printf(TEXT("%s resolves on the skeleton class"), FunctionName), Function))
		{
			return Result;
		}
		FGraphNodeCreator<UK2Node_CallFunction> Creator(*EventGraph);
		UK2Node_CallFunction* Call = Creator.CreateNode();
		Call->SetFromFunction(Function);
		Creator.Finalize();
		const FBlueprintDslNodeInfo EventInfo = Ops().GetNodeInfo(EventNode);
		const FBlueprintDslNodeInfo CallInfo = Ops().GetNodeInfo(Call);
		const FBlueprintDslPinInfo* Then = PinOfType(EventInfo.OutputPins, TEXT("Exec"));
		const FBlueprintDslPinInfo* ExecIn = PinOfType(CallInfo.InputPins, TEXT("Exec"));
		if (Then == nullptr || ExecIn == nullptr)
		{
			return Result;
		}
		Result.EventThen = Then->PinId;
		Result.CallExecIn = ExecIn->PinId;
		if (bWire)
		{
			Result.bWired = Ops().ConnectPins(Result.EventThen, Result.CallExecIn).bSuccess;
			TestTrue(TEXT("call wired to its event"), Result.bWired);
		}
		return Result;
	}

	// Places a node through its spawner alone, as an older editor or a native tool could have, with none of the placement gates.
	UEdGraphNode* PlaceUngated(UBlueprintNodeSpawner& Spawner) const
	{
		return Spawner.Invoke(EventGraph, IBlueprintNodeBinder::FBindingSet(), FVector2D::ZeroVector);
	}

	// The node feeding the first data input of the statement the custom event EventName runs first.
	UEdGraphNode* ArgumentNodeOf(const TCHAR* EventName) const
	{
		for (UEdGraphNode* Node : EventGraph->Nodes)
		{
			const UK2Node_CustomEvent* Event = Cast<UK2Node_CustomEvent>(Node);
			const UEdGraphPin* Then = Event && Event->CustomFunctionName == FName(EventName) ? Event->FindPin(UEdGraphSchema_K2::PN_Then, EGPD_Output) : nullptr;
			const UEdGraphNode* Statement = Then && !Then->LinkedTo.IsEmpty() ? Then->LinkedTo[0]->GetOwningNode() : nullptr;
			for (const UEdGraphPin* Pin : Statement ? Statement->Pins : TArray<UEdGraphPin*>())
			{
				if (Pin->Direction == EGPD_Input && Pin->PinType.PinCategory != UEdGraphSchema_K2::PC_Exec && !Pin->LinkedTo.IsEmpty())
				{
					return Pin->LinkedTo[0]->GetOwningNode();
				}
			}
		}
		return nullptr;
	}

	// Feeds Output into the pin named InputName of Consumer, replacing what fed it.
	bool Feed(UEdGraphPin* Output, UEdGraphNode* Consumer, const TCHAR* InputName)
	{
		UEdGraphPin* Input = Consumer ? Consumer->FindPin(FName(InputName), EGPD_Input) : nullptr;
		return TestNotNull(FString::Printf(TEXT("the input %s"), InputName), Input) && TestNotNull(TEXT("the output"), Output)
			&& TestTrue(TEXT("the pins connect"), GetDefault<UEdGraphSchema_K2>()->TryCreateConnection(Output, Input));
	}

	bool LowerRaised()
	{
		TArray<FString> Warnings;
		FGraphDslError Error;
		return TestTrue(FString::Printf(TEXT("the read writes back (%s)"), *Error.FormatForModel()),
			Domain().Lower(Blueprint, FString(), Raised, Warnings, Error));
	}

	// A getter for the actor's instigator, which a game mode Blueprint hides from its palette.
	UEdGraphNode* PlaceInstigatorGetter()
	{
		const FProperty* Instigator = FindFProperty<FProperty>(AActor::StaticClass(), TEXT("Instigator"));
		if (!TestNotNull(TEXT("the actor's instigator"), Instigator))
		{
			return nullptr;
		}
		return PlaceUngated(*UBlueprintVariableNodeSpawner::CreateFromMemberOrParam(UK2Node_VariableGet::StaticClass(), Instigator, nullptr));
	}
END_DEFINE_SPEC(FBlueprintDslDomainSpec)

void FBlueprintDslDomainSpec::Define()
{
	BeforeEach([this]()
	{
		SetUpScratch();
	});
	AfterEach([this]()
	{
		if (Blueprint != nullptr)
		{
			// Drop any mutation scratch a failed test left on the shared domain.
			Domain().EndMutation(Blueprint, FString(), false);
			if (AssetScratch.IsValid())
			{
				/** An asset-backed scratch was registered with the action database, so its entry
				 *  has to go with it. Left in, the entry outlives the Blueprint and the next
				 *  palette query walks spawners for a dead one. */
				FBlueprintActionDatabase::Get().ClearAssetActions(Blueprint);
			}
			// CreateBlueprint applies RF_Standalone; clear it so the scratch objects can be collected.
			Blueprint->ClearFlags(RF_Standalone);
		}
		if (ParentBlueprint != nullptr)
		{
			ParentBlueprint->ClearFlags(RF_Standalone);
		}
		if (AssetScratch.IsValid())
		{
			// Restored so nothing downstream considers this package for saving.
			AssetScratch->Package->SetDirtyFlag(false);
			AssetScratch->Package->SetFlags(RF_Transient);
			AssetScratch.Reset();
		}
		Blueprint = nullptr;
		ParentBlueprint = nullptr;
		EventGraph = nullptr;
		Raised.Reset();
	});

	Describe(TEXT("VerifyAfterMutation"), [this]()
	{
		It(TEXT("keys the compile diff on messages, so a graph retitle is not a new error"), [this]()
		{
			if (!Ready()) { return; }
			// The expected log messages are the compiler's English text.
			BlueprintDslTest::FScopedEnglishMessages English;
			AddExpectedMessagePlain(TEXT("name conflicts with a native"), ELogVerbosity::Error,
				EAutomationExpectedMessageFlags::Contains, /*Occurrences*/ -1);
			// The conflict event copies GetOwner's return-param signature, a compiler warning.
			AddExpectedMessagePlain(TEXT("No value will be returned by reference"), ELogVerbosity::Warning,
				EAutomationExpectedMessageFlags::Contains, /*Occurrences*/ -1);
			UEdGraph* PageA = FBlueprintEditorUtils::CreateNewGraph(
				Blueprint, TEXT("PageA"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddUbergraphPage(Blueprint, PageA);
			AddConflictEvent(PageA, TEXT("Custom|Doomed"), TEXT("GetOwner"));
			const FBlueprintDslCompileResult Before = Ops().CompileBlueprint(Blueprint);
			if (!TestEqual(TEXT("baseline holds the error"), Before.NodeErrors.Num(), 1))
			{
				return;
			}
			TestTrue(TEXT("baseline attributes it to PageA"),
				Before.NodeErrors[0].StartsWith(TEXT("[PageA] "), ESearchCase::CaseSensitive));

			Domain().BeginMutation(Blueprint, FString());
			FBlueprintEditorUtils::RenameGraph(PageA, TEXT("PageB"));
			FGraphDslError Error;
			TestTrue(TEXT("verification passes across the retitle"),
				Domain().VerifyAfterMutation(Blueprint, FString(), Error));
			Domain().EndMutation(Blueprint, FString(), true);

			const FBlueprintDslCompileResult After = Ops().CompileBlueprint(Blueprint);
			TestEqual(TEXT("the error persists"), After.NodeErrors.Num(), 1);
			TestTrue(TEXT("now attributed to PageB"), After.NodeErrors.Num() == 1
				&& After.NodeErrors[0].StartsWith(TEXT("[PageB] "), ESearchCase::CaseSensitive));
		});

		It(TEXT("counts error instances, so duplicating a pre-existing error still refuses"), [this]()
		{
			if (!Ready()) { return; }
			// The checks read the compiler's English message text.
			BlueprintDslTest::FScopedEnglishMessages English;
			AddExpectedMessagePlain(TEXT("Could not find a function named"), ELogVerbosity::Error,
				EAutomationExpectedMessageFlags::Contains, /*Occurrences*/ -1);
			UEdGraph* Helper = FBlueprintEditorUtils::CreateNewGraph(
				Blueprint, TEXT("Helper"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Helper, /*bIsUserCreated*/ true, nullptr);
			const FBlueprintDslNodeResult RunA = Ops().CreateMemberNode(
				EventGraph, TEXT("Custom|RunA"), EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
			const FBlueprintDslNodeResult RunB = Ops().CreateMemberNode(
				EventGraph, TEXT("Custom|RunB"), EBpMemberOpKind::EntryPoint, FIntPoint(0, 300));
			if (!TestTrue(TEXT("runner events created"), RunA.bSuccess && RunB.bSuccess))
			{
				return;
			}
			TestEqual(TEXT("fresh function compiles clean"), Ops().CompileBlueprint(Blueprint).NodeErrors.Num(), 0);
			// Two identical call sites; only the first is reachable when the baseline is captured.
			const FStaleCall Wired = MakeCallSite(RunA.Node, TEXT("Helper"), /*bWire*/ true);
			const FStaleCall Parked = MakeCallSite(RunB.Node, TEXT("Helper"), /*bWire*/ false);
			if (!Wired.bWired || Parked.CallExecIn.Node == nullptr)
			{
				return;
			}
			TestTrue(TEXT("function graph removed"), Ops().DeleteGraph(Helper).bSuccess);

			Domain().BeginMutation(Blueprint, FString());
			TestTrue(TEXT("second call site wired"), Ops().ConnectPins(Parked.EventThen, Parked.CallExecIn).bSuccess);
			FGraphDslError Error;
			TestFalse(TEXT("a second instance of a baseline message refuses"),
				Domain().VerifyAfterMutation(Blueprint, FString(), Error));
			TestTrue(TEXT("refusal is an apply failure"), Error.Kind == EGraphDslErrorKind::ApplyFailed);
			if (TestEqual(TEXT("header plus exactly the one new instance"), Error.Items.Num(), 2))
			{
				TestTrue(TEXT("header text"), Error.Items[0].Message.Equals(
					TEXT("The DSL you wrote introduced compile errors:"), ESearchCase::CaseSensitive));
				TestTrue(FString::Printf(TEXT("item is the stale call line (got: %s)"), *Error.Items[1].Message),
					Error.Items[1].Message.Contains(TEXT("Could not find a function named \"Helper\""), ESearchCase::CaseSensitive));
				TestFalse(TEXT("item line is single-line"), Error.Items[1].Message.Contains(TEXT("\n")));
			}
			Domain().EndMutation(Blueprint, FString(), false);

			// With both instances in the baseline, dropping back to one passes.
			Domain().BeginMutation(Blueprint, FString());
			TestTrue(TEXT("second call site unwired"), Ops().DisconnectPins(Parked.EventThen, Parked.CallExecIn).bSuccess);
			FGraphDslError Relaxed;
			TestTrue(TEXT("fewer instances than the baseline pass"),
				Domain().VerifyAfterMutation(Blueprint, FString(), Relaxed));
			Domain().EndMutation(Blueprint, FString(), true);
		});
	});

	Describe(TEXT("GranularOps"), [this]()
	{
		It(TEXT("escalates every operation on an unresolved node id"), [this]()
		{
			if (!Ready() || !LowerDoc(HomeDoc)) { return; }
			const FGraphDslOpContext Ctx = EntryCtx(TEXT("Home"));
			const FString Missing = TEXT("/Engine/Transient.NoSuchBP:EventGraph.K2Node_None_0");
			const FGraphDslEndpoint MissingSrc{ Missing, FString() };
			const FGraphDslEndpoint MissingDst{ Missing, TEXT("A") };
			FGraphDslError Error;
			ExpectOp(TEXT("DeleteNode"), Domain().DeleteNode(Blueprint, Ctx, Missing, Error), EGraphDslOpResult::NotImplemented);
			ExpectOp(TEXT("Connect"), Domain().Connect(Blueprint, Ctx, MissingSrc, MissingDst, Error), EGraphDslOpResult::NotImplemented);
			ExpectOp(TEXT("Disconnect"), Domain().Disconnect(Blueprint, Ctx, MissingSrc, MissingDst, Error), EGraphDslOpResult::NotImplemented);
			ExpectOp(TEXT("SetValue"), Domain().SetValue(Blueprint, Ctx, Missing, TEXT("A"), FDslForm::MakeInt(1), Error), EGraphDslOpResult::NotImplemented);
			ExpectOp(TEXT("ClearValue"), Domain().ClearValue(Blueprint, Ctx, Missing, TEXT("A"), Error), EGraphDslOpResult::NotImplemented);
			ExpectOp(TEXT("SetPosition"), Domain().SetPosition(Blueprint, Ctx, Missing, 0, 0, Error), EGraphDslOpResult::NotImplemented);
			ExpectOp(TEXT("SetNote"), Domain().SetNote(Blueprint, Ctx, Missing, TEXT("x"), Error), EGraphDslOpResult::NotImplemented);
		});

		It(TEXT("refuses every create row the lowering rules own, leaving the graph untouched"), [this]()
		{
			if (!Ready() || !LowerDoc(HomeDoc)) { return; }
			const FGraphDslOpContext Ctx = EntryCtx(TEXT("Home"));
			const TArray<FString> Before = AllNodePaths();
			const TCHAR* Rows[] = {
				TEXT("(KismetSystemLibrary.PrintString)"),           // exec pins: statement order owns the wiring
				TEXT("(+ 1 2)"),                             // shorthand expression
				TEXT("(.GetActorLocation self)"),            // component-access head
				TEXT("(KismetMathLibrary.MakeVector 1 2 3)"),      // positional arguments
				TEXT("(KismetMathLibrary.MakeVector :!label L)"),  // metadata other than :!pos
				TEXT("(KismetMathLibrary.MakeVector :!pos 5)"),    // malformed :!pos
				TEXT("(KismetMathLibrary.MakeVector :X foo)"),     // symbol values never bake
				TEXT("(KismetMathLibrary.MakeVector :X [1 2])"),   // structured values never bake
				TEXT("[1 2 3]"),                             // not a node call
				TEXT("(:X 1)"),                              // keyword head
				TEXT("(KismetMathLibrary.MakeVector :NoSuchPin 1)"), // unknown pin: half-made node removed
			};
			for (const TCHAR* Row : Rows)
			{
				FString NodeId;
				ExpectOp(Row, CreateFromSnippet(Ctx, Row, &NodeId), EGraphDslOpResult::NotImplemented);
				TestTrue(FString::Printf(TEXT("%s: no id returned"), Row), NodeId.IsEmpty());
			}
			TestEqual(TEXT("graph untouched after every refusal"), AllNodePaths(), Before);
		});

		It(TEXT("creates a pure node from keyword literals and :!pos, then deletes it"), [this]()
		{
			if (!Ready() || !LowerDoc(HomeDoc)) { return; }
			const FGraphDslOpContext Ctx = EntryCtx(TEXT("Home"));
			FString NodeId;
			FGraphDslError Error;
			if (!ExpectOp(TEXT("create"), CreateFromSnippet(Ctx,
				TEXT("(KismetMathLibrary.MakeVector :X 1.5 :!pos [100 200])"), &NodeId), EGraphDslOpResult::Succeeded))
			{
				return;
			}
			UEdGraphNode* Node = NodeById(NodeId);
			if (!TestNotNull(TEXT("created node resolves by id"), Node))
			{
				return;
			}
			const FBlueprintDslNodeInfo Info = Ops().GetNodeInfo(Node);
			TestEqual(TEXT("authored position applied"), Info.Position, FIntPoint(100, 200));
			const FBlueprintDslPinInfo* X = PinNamed(Info.InputPins, TEXT("X"));
			TestTrue(TEXT("literal landed on the pin"), X != nullptr && FCString::Atof(*X->Value) == 1.5f);
			ExpectOp(TEXT("delete"), Domain().DeleteNode(Blueprint, Ctx, NodeId, Error), EGraphDslOpResult::Succeeded);
			TestNull(TEXT("node gone"), NodeById(NodeId));
		});

		It(TEXT("refuses deleting a node with exec pins"), [this]()
		{
			if (!Ready() || !LowerDoc(HomeDoc)) { return; }
			UEdGraphNode* Print = NodeByTypeId(EventGraph, TEXT("KismetSystemLibrary.PrintString"));
			if (!TestNotNull(TEXT("PrintString node found"), Print))
			{
				return;
			}
			const FString NodeId = Print->GetPathName();
			FGraphDslError Error;
			ExpectOp(TEXT("delete"), Domain().DeleteNode(Blueprint, EntryCtx(TEXT("Home")), NodeId, Error),
				EGraphDslOpResult::NotImplemented);
			TestNotNull(TEXT("node survives"), NodeById(NodeId));
		});

		It(TEXT("refuses connect, disconnect, and value edits the statement text owns"), [this]()
		{
			if (!Ready() || !LowerDoc(WiredDoc) || !RaiseAll()) { return; }
			const FDslForm* Entry = FindEntry(TEXT("Wired"));
			const FDslForm* Sum = Entry ? FindBindByHead(*Entry, TEXT("+")) : nullptr;
			if (!TestNotNull(TEXT("the '+' bind raised"), Sum))
			{
				return;
			}
			check(Entry && Sum);
			// The node form may carry :!pos keyword pairs after the two positional references.
			const FDslForm& SumForm = Sum->Items[2];
			if (!TestTrue(TEXT("the '+' bind keeps two symbol references"), SumForm.Items.Num() >= 3
				&& SumForm.Items[1].Kind == EDslFormKind::Symbol && SumForm.Items[2].Kind == EDslFormKind::Symbol))
			{
				return;
			}
			const FDslForm* ABind = FindBindByName(*Entry, SumForm.Items[1].StringValue);
			const FDslForm* BBind = FindBindByName(*Entry, SumForm.Items[2].StringValue);
			if (!TestNotNull(TEXT("pin A's source bind"), ABind) || !TestNotNull(TEXT("pin B's source bind"), BBind))
			{
				return;
			}
			const FGraphDslOpContext Ctx = EntryCtx(TEXT("Wired"));
			const FGraphDslEndpoint FromB{ BBind->InternalNodeId, FString() };
			const FGraphDslEndpoint SumA{ Sum->InternalNodeId, TEXT("A") };
			FGraphDslError Error;
			// The destination is already wired; a reconnect must disconnect first.
			ExpectOp(TEXT("connect onto a wired pin"),
				Domain().Connect(Blueprint, Ctx, FromB, SumA, Error), EGraphDslOpResult::NotImplemented);
			// Named source-pin tokens have no granular resolution.
			ExpectOp(TEXT("connect from a named source pin"),
				Domain().Connect(Blueprint, Ctx, FGraphDslEndpoint{ BBind->InternalNodeId, TEXT("ReturnValue") }, SumA, Error),
				EGraphDslOpResult::NotImplemented);
			// The live link is from the other getter.
			ExpectOp(TEXT("disconnect an edge that is not live"),
				Domain().Disconnect(Blueprint, Ctx, FromB, SumA, Error), EGraphDslOpResult::NotImplemented);
			// Connected pins take no baked values.
			ExpectOp(TEXT("set a value on a wired pin"),
				Domain().SetValue(Blueprint, Ctx, Sum->InternalNodeId, TEXT("A"), FDslForm::MakeInt(5), Error),
				EGraphDslOpResult::NotImplemented);
			ExpectOp(TEXT("clear a wired pin"),
				Domain().ClearValue(Blueprint, Ctx, Sum->InternalNodeId, TEXT("A"), Error),
				EGraphDslOpResult::NotImplemented);
		});

		It(TEXT("escalates a disconnect whose live edge runs through a reroute knot"), [this]()
		{
			if (!Ready() || !LowerDoc(WiredDoc) || !RaiseAll()) { return; }
			const FDslForm* Entry = FindEntry(TEXT("Wired"));
			const FDslForm* Sum = Entry ? FindBindByHead(*Entry, TEXT("+")) : nullptr;
			if (!TestNotNull(TEXT("the '+' bind raised"), Sum))
			{
				return;
			}
			check(Entry && Sum);
			if (!TestTrue(TEXT("the '+' bind keeps two symbol references"), Sum->Items[2].Items.Num() >= 3
					&& Sum->Items[2].Items[1].Kind == EDslFormKind::Symbol))
			{
				return;
			}
			const FDslForm* ABind = FindBindByName(*Entry, Sum->Items[2].Items[1].StringValue);
			if (!TestNotNull(TEXT("pin A's source bind"), ABind))
			{
				return;
			}
			UEdGraphNode* SumNode = NodeById(Sum->InternalNodeId);
			UEdGraphNode* ANode = NodeById(ABind->InternalNodeId);
			if (!TestNotNull(TEXT("sum node"), SumNode) || !TestNotNull(TEXT("getter node"), ANode))
			{
				return;
			}
			UEdGraphPin* SumAPin = SumNode->FindPin(TEXT("A"), EGPD_Input);
			UEdGraphPin* AOut = ANode->FindPin(TEXT("ReturnValue"), EGPD_Output);
			if (!TestNotNull(TEXT("sum A pin"), SumAPin) || !TestNotNull(TEXT("getter output pin"), AOut))
			{
				return;
			}
			// Replace the direct edge with getter -> knot -> sum.A.
			const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
			Schema->BreakSinglePinLink(AOut, SumAPin);
			UK2Node_Knot* Knot = NewObject<UK2Node_Knot>(EventGraph);
			Knot->SetFlags(RF_Transactional);
			Knot->CreateNewGuid();
			Knot->AllocateDefaultPins();
			EventGraph->Modify();
			EventGraph->AddNode(Knot, /*bFromUI*/ false, /*bSelectNewNode*/ false);
			TestTrue(TEXT("getter wired into the knot"), Schema->TryCreateConnection(AOut, Knot->GetInputPin()));
			// The break may retype the promotable operator's pins; do not reuse the old pointer.
			SumAPin = SumNode->FindPin(TEXT("A"), EGPD_Input);
			if (!TestNotNull(TEXT("sum A pin after the break"), SumAPin))
			{
				return;
			}
			TestTrue(TEXT("knot wired into sum"), Schema->TryCreateConnection(Knot->GetOutputPin(), SumAPin));
			const FBlueprintDslNodeInfo SumInfo = Ops().GetNodeInfo(SumNode);
			const FBlueprintDslPinInfo* SumA = PinNamed(SumInfo.InputPins, TEXT("A"));
			TestTrue(TEXT("the live source is now the knot"), SumA != nullptr
				&& SumA->ConnectedPins.Num() == 1 && SumA->ConnectedPins[0].Node == Knot);

			FGraphDslError Error;
			ExpectOp(TEXT("disconnect through the knot"),
				Domain().Disconnect(Blueprint, EntryCtx(TEXT("Wired")),
					FGraphDslEndpoint{ ABind->InternalNodeId, FString() },
					FGraphDslEndpoint{ Sum->InternalNodeId, TEXT("A") }, Error),
				EGraphDslOpResult::NotImplemented);
		});

		It(TEXT("sets and clears unwired pin values, refusing symbols and unknown keys"), [this]()
		{
			if (!Ready() || !LowerDoc(HomeDoc)) { return; }
			const FGraphDslOpContext Ctx = EntryCtx(TEXT("Home"));
			FString NodeId;
			if (!ExpectOp(TEXT("create"), CreateFromSnippet(Ctx,
				TEXT("(KismetMathLibrary.MakeVector :!pos [0 400])"), &NodeId), EGraphDslOpResult::Succeeded))
			{
				return;
			}
			UEdGraphNode* Node = NodeById(NodeId);
			if (!TestNotNull(TEXT("created node resolves"), Node))
			{
				return;
			}
			const FBlueprintDslNodeInfoResult TypePins = Ops().GetNodeTypePins(EventGraph, TEXT("KismetMathLibrary.MakeVector"));
			const FBlueprintDslPinInfo* FreshX = TypePins.bSuccess ? PinNamed(TypePins.NodeInfo.InputPins, TEXT("X")) : nullptr;
			if (!TestNotNull(TEXT("fresh type default for X"), FreshX))
			{
				return;
			}
			check(FreshX);
			FGraphDslError Error;
			ExpectOp(TEXT("set a float literal"),
				Domain().SetValue(Blueprint, Ctx, NodeId, TEXT("X"), FDslForm::MakeFloat(2.5), Error),
				EGraphDslOpResult::Succeeded);
			// PinNamed returns a pointer into the info, so it must outlive the read.
			const FBlueprintDslNodeInfo Applied = Ops().GetNodeInfo(Node);
			const FBlueprintDslPinInfo* X = PinNamed(Applied.InputPins, TEXT("X"));
			TestTrue(TEXT("value applied"), X != nullptr && FCString::Atof(*X->Value) == 2.5f);
			ExpectOp(TEXT("symbols never bake"),
				Domain().SetValue(Blueprint, Ctx, NodeId, TEXT("X"), FDslForm::MakeSymbol(TEXT("foo")), Error),
				EGraphDslOpResult::NotImplemented);
			ExpectOp(TEXT("unknown keys escalate"),
				Domain().SetValue(Blueprint, Ctx, NodeId, TEXT("NoSuchPin"), FDslForm::MakeFloat(1.0), Error),
				EGraphDslOpResult::NotImplemented);
			ExpectOp(TEXT("clear back to the type default"),
				Domain().ClearValue(Blueprint, Ctx, NodeId, TEXT("X"), Error), EGraphDslOpResult::Succeeded);
			const FBlueprintDslNodeInfo Cleared = Ops().GetNodeInfo(Node);
			X = PinNamed(Cleared.InputPins, TEXT("X"));
			TestTrue(TEXT("cleared value matches a fresh node's"), X != nullptr && X->Value == FreshX->Value);
		});

		It(TEXT("refuses baking a literal onto a wildcard pin"), [this]()
		{
			if (!Ready() || !LowerDoc(HomeDoc)) { return; }
			const FBlueprintDslNodeInfoResult MakeArray = Ops().GetNodeTypePins(EventGraph, TEXT("|MakeArray"));
			TestTrue(FString::Printf(TEXT("MakeArray resolves (%s)"), *MakeArray.Error), MakeArray.bSuccess);
			const FBlueprintDslPinInfo* Element = MakeArray.bSuccess
				? PinNamed(MakeArray.NodeInfo.InputPins, TEXT("[0]")) : nullptr;
			if (!TestTrue(TEXT("MakeArray's first element pin is a wildcard"),
				Element != nullptr && Element->TypeId.Equals(TEXT("Wildcard"), ESearchCase::CaseSensitive)))
			{
				return;
			}
			const TArray<FString> Before = AllNodePaths();
			ExpectOp(TEXT("create with a wildcard literal"),
				CreateFromSnippet(EntryCtx(TEXT("Home")), TEXT("(`|MakeArray` :`[0]` 5)")),
				EGraphDslOpResult::NotImplemented);
			TestEqual(TEXT("graph untouched"), AllNodePaths(), Before);
		});

		It(TEXT("escalates after a value write reshapes the node's pins"), [this]()
		{
			if (!Ready() || !LowerDoc(HomeDoc)) { return; }
			// Discover the Format Text type id: pure, with a Format input.
			FString FormatTextId;
			for (const FBlueprintNodeReferenceMatch& Match : UE::BlueprintReferences::FindNodeReferences(*EventGraph, TEXT("FormatText")))
			{
				const FString& Candidate = Match.Reference;
				const FBlueprintDslNodeInfoResult Pins = Ops().GetNodeTypePins(EventGraph, Candidate);
				if (Pins.bSuccess && !HasExecPin(Pins.NodeInfo)
					&& PinNamed(Pins.NodeInfo.InputPins, TEXT("Format")) != nullptr)
				{
					FormatTextId = Candidate;
					break;
				}
			}
			if (!TestTrue(TEXT("a pure Format Text type was discovered"), !FormatTextId.IsEmpty()))
			{
				return;
			}
			const FGraphDslOpContext Ctx = EntryCtx(TEXT("Home"));
			FString NodeId;
			if (!ExpectOp(TEXT("create"), CreateFromSnippet(Ctx,
				FString::Printf(TEXT("(%s :!pos [0 800])"), *FormatTextId), &NodeId), EGraphDslOpResult::Succeeded))
			{
				return;
			}
			FGraphDslError Error;
			ExpectOp(TEXT("a format string that grows argument pins"),
				Domain().SetValue(Blueprint, Ctx, NodeId, TEXT("Format"), FDslForm::MakeString(TEXT("{x}")), Error),
				EGraphDslOpResult::NotImplemented);
			// The value was applied before the operation requested an entry rebuild, which replaces it.
			UEdGraphNode* Node = NodeById(NodeId);
			TestTrue(TEXT("the reshaped pin exists"), Node != nullptr
				&& PinNamed(Ops().GetNodeInfo(Node).InputPins, TEXT("x")) != nullptr);
		});

		It(TEXT("refuses an entry name naming both an event and a function graph"), [this]()
		{
			if (!Ready() || !LowerDoc(TEXT("(event `self.ReceiveBeginPlay`\n\t(`KismetSystemLibrary.PrintString` \"hi\"))\n"))) { return; }
			// Resolvable while only the event carries the name.
			ExpectOp(TEXT("create before the collision"),
				CreateFromSnippet(EntryCtx(TEXT("self.ReceiveBeginPlay")),
					TEXT("(KismetMathLibrary.MakeVector :X 1.0 :!pos [0 600])")),
				EGraphDslOpResult::Succeeded);
			UEdGraph* Twin = FBlueprintEditorUtils::CreateNewGraph(
				Blueprint, TEXT("self.ReceiveBeginPlay"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Twin, /*bIsUserCreated*/ true, nullptr);
			ExpectOp(TEXT("ambiguous unscoped entry"),
				CreateFromSnippet(EntryCtx(TEXT("self.ReceiveBeginPlay")),
					TEXT("(KismetMathLibrary.MakeVector :X 1.0 :!pos [0 900])")),
				EGraphDslOpResult::NotImplemented);
			// The session scope disambiguates.
			ExpectOp(TEXT("scoped entry resolves"),
				CreateFromSnippet(EntryCtx(TEXT("self.ReceiveBeginPlay"), TEXT("EventGraph")),
					TEXT("(KismetMathLibrary.MakeVector :X 1.0 :!pos [0 1200])")),
				EGraphDslOpResult::Succeeded);
		});
	});

	Describe(TEXT("ReconcileCommentBoxes"), [this]()
	{
		It(TEXT("escalates when a comment box spans entries"), [this]()
		{
			if (!Ready() || !LowerDoc(TwoEventDoc) || !RaiseAll()) { return; }
			/** The box-width estimate measures multi-line node titles. The missing newline glyph logs
			 * once per session, and this is the first test that measures a box. */
			AddExpectedMessagePlain(TEXT("Could not find Glyph"), ELogVerbosity::Warning,
				EAutomationExpectedMessageFlags::Contains, /*Occurrences*/ -1);
			const FDslForm* EntryA = FindEntry(TEXT("A"));
			const FDslForm* EntryB = FindEntry(TEXT("B"));
			const FDslForm* PaBind = EntryA ? FindBindByHead(*EntryA, TEXT("self.K2_GetActorLocation")) : nullptr;
			const FDslForm* PbBind = EntryB ? FindBindByHead(*EntryB, TEXT("self.K2_GetActorLocation")) : nullptr;
			if (!TestNotNull(TEXT("entry A getter bind"), PaBind) || !TestNotNull(TEXT("entry B getter bind"), PbBind))
			{
				return;
			}
			check(EntryA && PaBind && PbBind);
			// Reuse a copy: reconcile matching is id-keyed and ignores positions.
			TArray<FDslForm> View;
			View.Add(*EntryA);
			FGraphDslError Error;
			ExpectOp(TEXT("boxless reconcile succeeds"),
				Domain().ReconcileCommentBoxes(Blueprint, EntryCtx(TEXT("A")), View, Error),
				EGraphDslOpResult::Succeeded);
			UEdGraphNode* NodeA = NodeById(PaBind->InternalNodeId);
			UEdGraphNode* NodeB = NodeById(PbBind->InternalNodeId);
			if (!TestNotNull(TEXT("entry A node"), NodeA) || !TestNotNull(TEXT("entry B node"), NodeB))
			{
				return;
			}
			TestTrue(TEXT("shared box added"),
				Ops().AddCommentBox(EventGraph, TEXT("Shared"), { NodeA, NodeB }).bSuccess);
			ExpectOp(TEXT("a box spanning entries escalates"),
				Domain().ReconcileCommentBoxes(Blueprint, EntryCtx(TEXT("A")), View, Error),
				EGraphDslOpResult::NotImplemented);
		});

		It(TEXT("escalates when the graph holds composite nodes"), [this]()
		{
			if (!Ready() || !LowerDoc(HomeDoc) || !RaiseAll()) { return; }
			const FDslForm* Entry = FindEntry(TEXT("Home"));
			if (!TestNotNull(TEXT("entry raised"), Entry))
			{
				return;
			}
			TArray<FDslForm> View;
			View.Add(*Entry);
			UK2Node_Composite* Composite = NewObject<UK2Node_Composite>(EventGraph);
			Composite->SetFlags(RF_Transactional);
			Composite->CreateNewGuid();
			EventGraph->Modify();
			EventGraph->AddNode(Composite, /*bFromUI*/ false, /*bSelectNewNode*/ false);
			FGraphDslError Error;
			ExpectOp(TEXT("composite content escalates"),
				Domain().ReconcileCommentBoxes(Blueprint, EntryCtx(TEXT("Home")), View, Error),
				EGraphDslOpResult::NotImplemented);
		});
	});

	// An entry node the library refuses to name (a level-script event) is never a creatable entry.
	Describe(TEXT("UnresolvedEntries"), [this]()
	{
		It(TEXT("refuses a strict read, marks the edit-mode read, and keeps the node out of an edit-mode write"), [this]()
		{
			if (!Ready()) { return; }
			UK2Node_ActorBoundEvent* Level = NewObject<UK2Node_ActorBoundEvent>(EventGraph);
			Level->CustomFunctionName = TEXT("DslLevelEvent");
			Level->CreateNewGuid();
			Level->PostPlacedNewNode();
			Level->AllocateDefaultPins();
			EventGraph->AddNode(Level, /*bFromUI*/ false, /*bSelectNewNode*/ false);
			const FString Title = Level->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString();
			if (!TestTrue(TEXT("the library names nothing"), UE::BlueprintReferences::GetNodeReference(*Level).IsEmpty())
				|| !TestNotNull(TEXT("the node has an exec output"), Level->FindPin(UEdGraphSchema_K2::PN_Then, EGPD_Output)))
			{
				return;
			}

			FGraphDslError StrictError;
			TArray<FDslForm> StrictForms;
			TestFalse(TEXT("a strict read refuses"), Domain().Raise(Blueprint, FString(), StrictForms, StrictError));
			TestTrue(FString::Printf(TEXT("naming the level actor reference (got: %s)"), *StrictError.FormatForModel()),
				UE::GraphDsl::TestKit::HasErrorCode(StrictError.FormatForModel(), BlueprintDsl::ErrorCodes::LevelActorReference));

			BlueprintDsl::FBlueprintDslRaise::FSetup Setup;
			Setup.Ops = &Ops();
			Setup.Graph = EventGraph;
			BlueprintDsl::FBlueprintDslRaise Raiser(Setup);
			TArray<FDslForm> EditForms;
			FGraphDslError EditError;
			TestTrue(TEXT("the edit-mode read goes through"), Raiser.Raise(FString(), /*bAllowUnresolved*/ true, EditForms, EditError));
			TestTrue(TEXT("and marks the entry as unresolved"), Raiser.UnresolvedTypeIds().Contains(TEXT("|") + Title));
			const FDslForm* Head = EditForms.FindByPredicate([&Title](const FDslForm& Form)
			{
				FString Label;
				return Form.Kind == EDslFormKind::List && Form.Items.Num() > 1 && Forms::TryNameText(Form.Items[1], Label) && Label == Title;
			});
			TestTrue(TEXT("it keeps the event head"), Head && Head->Head().Equals(TEXT("event"), ESearchCase::CaseSensitive));

			// An edit-mode write neither adopts the node by its label nor deletes it.
			if (!LowerDoc(TEXT("(event `DslKeep`\n\t(`KismetSystemLibrary.PrintString` \"x\"))\n")))
			{
				return;
			}
			TestTrue(TEXT("the node survives the write"), EventGraph->Nodes.Contains(Level));
			const FString Adopting = FString::Printf(TEXT("(event `%s`\n\t(`KismetSystemLibrary.PrintString` \"y\"))\n"), *Title);
			TValueOrError<TArray<FDslForm>, FDslParseError> Parsed = FDslParser::Parse(Adopting);
			if (!TestTrue(TEXT("the adopting text parses"), Parsed.HasValue()))
			{
				return;
			}
			TArray<FString> Warnings;
			FGraphDslError AdoptError;
			// The label is free as a custom event name, so the write makes a new entry beside the unresolved node.
			TestTrue(FString::Printf(TEXT("the write goes through (%s)"), *AdoptError.FormatForModel()),
				Domain().Lower(Blueprint, FString(), Parsed.GetValue(), Warnings, AdoptError));
			TestTrue(TEXT("the node is not adopted as an editable entry"), Level->FindPin(UEdGraphSchema_K2::PN_Then, EGPD_Output)->LinkedTo.IsEmpty());
		});
	});

	Describe(TEXT("PreexistingNodes"), [this]()
	{
		static constexpr const TCHAR* DisplayNameDoc = TEXT(
			"(event `DslProbe`\n"
			"\t(`KismetSystemLibrary.PrintString` (`KismetSystemLibrary.GetDisplayName` self)))\n");

		It(TEXT("restores a taken-over node's string-table text when its form is refused"), [this]()
		{
			LOCTABLE_NEW("DslDomainTestTable", "DslDomainTestTable");
			// Not the empty autogenerated default, so taking the node over resets the pin.
			LOCTABLE_SETSTRING("DslDomainTestTable", "Greeting", "Hello");
			ON_SCOPE_EXIT { FStringTableRegistry::Get().UnregisterStringTable(TEXT("DslDomainTestTable")); };
			if (!LowerDoc(TEXT(
				"(event `DslProbe`\n"
				"\t(`KismetSystemLibrary.PrintText` (`KismetTextLibrary.Conv_StringToText` \"x\")))\n")))
			{
				return;
			}
			// An internal function: the editor's own nodes call it, so a write takes the held node over rather than placing one.
			UFunction* FormatFunction = UKismetTextLibrary::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UKismetTextLibrary, Format));
			UEdGraphNode* Format = FormatFunction ? PlaceUngated(*UBlueprintFunctionNodeSpawner::Create(FormatFunction)) : nullptr;
			if (!TestNotNull(TEXT("the call placed"), Format))
			{
				return;
			}
			check(Format);
			UEdGraphPin* Pattern = Format->FindPin(TEXT("InPattern"), EGPD_Input);
			if (!TestNotNull(TEXT("the pattern pin"), Pattern))
			{
				return;
			}
			GetDefault<UEdGraphSchema_K2>()->TrySetDefaultText(*Pattern, FText::FromStringTable(TEXT("DslDomainTestTable"), TEXT("Greeting")));
			const UEdGraphNode* Conversion = ArgumentNodeOf(TEXT("DslProbe"));
			const UEdGraphPin* Converted = Conversion ? Conversion->FindPin(UEdGraphSchema_K2::PN_ReturnValue, EGPD_Output) : nullptr;
			UEdGraphNode* Print = Converted && !Converted->LinkedTo.IsEmpty() ? Converted->LinkedTo[0]->GetOwningNode() : nullptr;
			if (!Feed(Format->FindPin(UEdGraphSchema_K2::PN_ReturnValue, EGPD_Output), Print, TEXT("InText")) || !RaiseAll())
			{
				return;
			}
			// The write resets the held call, then its pattern names a key the table lacks.
			TFunction<bool(FDslForm&)> RenameKey = [&RenameKey](FDslForm& Form)
			{
				if (Form.Kind == EDslFormKind::String && Form.StringValue.Equals(TEXT("Greeting"), ESearchCase::CaseSensitive))
				{
					Form.StringValue = TEXT("DslMissing");
					return true;
				}
				return Form.Items.ContainsByPredicate([&RenameKey](FDslForm& Item) { return RenameKey(Item); });
			};
			if (!TestTrue(TEXT("the read names the entry"), Raised.ContainsByPredicate([&RenameKey](FDslForm& Form) { return RenameKey(Form); })))
			{
				return;
			}
			TArray<FString> Warnings;
			FGraphDslError Error;
			TestFalse(TEXT("the write is refused"), Domain().Lower(Blueprint, FString(), Raised, Warnings, Error));
			TestTrue(TEXT("the call is the one the graph held"), EventGraph->Nodes.Contains(Format));
			Pattern = Format->FindPin(TEXT("InPattern"), EGPD_Input);
			FName TableId;
			FString Key;
			TestTrue(TEXT("its pattern is still the string-table entry"),
				Pattern && FTextInspector::GetTableIdAndKey(Pattern->DefaultTextValue, TableId, Key)
				&& TableId == FName(TEXT("DslDomainTestTable")) && Key == TEXT("Greeting"));
		});

		It(TEXT("keeps a node the graph holds whose fresh placement the editor refuses"), [this]()
		{
			if (!SetUpScratch(AGameModeBase::StaticClass()) || !LowerDoc(DisplayNameDoc))
			{
				return;
			}
			UK2Node_VariableGet* Getter = Cast<UK2Node_VariableGet>(PlaceInstigatorGetter());
			if (!TestNotNull(TEXT("the getter placed"), Getter))
			{
				return;
			}
			check(Getter);
			if (!Feed(Getter->GetValuePin(), ArgumentNodeOf(TEXT("DslProbe")), TEXT("Object")))
			{
				return;
			}
			FString Refusal;
			TestNull(TEXT("the editor would not place the getter fresh"),
				UE::BlueprintReferences::CreateNodeFromReference(*EventGraph, UE::BlueprintReferences::GetNodeReference(*Getter), FVector2D::ZeroVector, Refusal));
			if (!RaiseAll() || !LowerRaised())
			{
				return;
			}
			TestTrue(TEXT("the getter is the one the graph held"), EventGraph->Nodes.Contains(Getter));
			const UEdGraphNode* DisplayName = ArgumentNodeOf(TEXT("DslProbe"));
			const UEdGraphPin* Object = DisplayName ? DisplayName->FindPin(TEXT("Object"), EGPD_Input) : nullptr;
			TestTrue(TEXT("and it feeds the rewritten display name"), Object && Object->LinkedTo.Contains(Getter->GetValuePin()));
			int32 Getters = 0;
			for (const UEdGraphNode* Node : EventGraph->Nodes)
			{
				Getters += Node && Node->IsA<UK2Node_VariableGet>() ? 1 : 0;
			}
			TestEqual(TEXT("no second getter was made"), Getters, 1);
		});

		// A whole-graph write keeps the entries it leaves out, so a node one of them reads is never its to take.
		It(TEXT("never takes a held node that an entry the text leaves out also reads"), [this]()
		{
			if (!SetUpScratch(AGameModeBase::StaticClass()) || !LowerDoc(FString(DisplayNameDoc) + TEXT(
				"(event `DslOther`\n"
				"\t(`KismetSystemLibrary.PrintString` (`KismetSystemLibrary.GetDisplayName` self)))\n")))
			{
				return;
			}
			UK2Node_VariableGet* Shared = Cast<UK2Node_VariableGet>(PlaceInstigatorGetter());
			UEdGraphNode* OtherName = ArgumentNodeOf(TEXT("DslOther"));
			if (!TestNotNull(TEXT("the getter placed"), Shared))
			{
				return;
			}
			check(Shared);
			if (!Feed(Shared->GetValuePin(), ArgumentNodeOf(TEXT("DslProbe")), TEXT("Object")) || !Feed(Shared->GetValuePin(), OtherName, TEXT("Object")))
			{
				return;
			}
			TValueOrError<TArray<FDslForm>, FDslParseError> ProbeOnly = FDslParser::Parse(TEXT(
				"(event `DslProbe`\n"
				"\t(`KismetSystemLibrary.PrintString` (`KismetSystemLibrary.GetDisplayName` (`self.Instigator`))))\n"));
			if (!TestTrue(TEXT("the text parses"), ProbeOnly.HasValue()))
			{
				return;
			}
			TArray<FString> Warnings;
			FGraphDslError Error;
			TestFalse(TEXT("the form is a fresh placement, and refused"), Domain().Lower(Blueprint, FString(), ProbeOnly.GetValue(), Warnings, Error));
			TestTrue(FString::Printf(TEXT("by the access rule (got: %s)"), *Error.FormatForModel()), Error.FormatForModel().Contains(TEXT("is not accessible")));
			const UEdGraphPin* Object = OtherName->FindPin(TEXT("Object"), EGPD_Input);
			TestTrue(TEXT("the entry the text leaves out still reads the getter"), Object && Object->LinkedTo.Contains(Shared->GetValuePin()));
		});

		// Only the editor's placement rules let a held node stand in; a node whose member is gone is no longer the node the text names.
		It(TEXT("never keeps a held node whose member no longer resolves"), [this]()
		{
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			if (!TestTrue(TEXT("a variable added"), FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("DslGone"), IntType))
				|| !LowerDoc(TEXT(
					"(event `DslProbe`\n"
					"\t(`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_IntToString` 1)))\n")))
			{
				return;
			}
			const FProperty* Gone = FindFProperty<FProperty>(Blueprint->SkeletonGeneratedClass, TEXT("DslGone"));
			UK2Node_VariableGet* Stale = Gone
				? Cast<UK2Node_VariableGet>(PlaceUngated(*UBlueprintVariableNodeSpawner::CreateFromMemberOrParam(UK2Node_VariableGet::StaticClass(), Gone, nullptr))) : nullptr;
			if (!TestNotNull(TEXT("the getter placed"), Stale))
			{
				return;
			}
			check(Stale);
			if (!Feed(Stale->GetValuePin(), ArgumentNodeOf(TEXT("DslProbe")), TEXT("InInt")))
			{
				return;
			}
			// The variable goes and its getter stays, as a getter left behind by a change elsewhere would.
			Blueprint->NewVariables.RemoveAll([](const FBPVariableDescription& Variable) { return Variable.VarName == TEXT("DslGone"); });
			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
			if (!TestNull(TEXT("the skeleton no longer has the variable"), FindFProperty<FProperty>(Blueprint->SkeletonGeneratedClass, TEXT("DslGone")))
				|| !TestTrue(TEXT("the getter is still in the graph"), EventGraph->Nodes.Contains(Stale)))
			{
				return;
			}
			TValueOrError<TArray<FDslForm>, FDslParseError> Parsed = FDslParser::Parse(TEXT(
				"(event `DslProbe`\n"
				"\t(`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_IntToString` (`self.DslGone`))))\n"));
			if (!TestTrue(TEXT("the text parses"), Parsed.HasValue()))
			{
				return;
			}
			TArray<FString> Warnings;
			FGraphDslError Error;
			TestFalse(TEXT("the write is refused"), Domain().Lower(Blueprint, FString(), Parsed.GetValue(), Warnings, Error));
			const FString Message = Error.FormatForModel();
			TestTrue(FString::Printf(TEXT("as a reference that names nothing, before anything compiles (got: %s)"), *Message),
				Message.Contains(TEXT("DslGone")) && !Message.Contains(TEXT("compile")));
		});

		It(TEXT("takes a held node for one form only, and never another entry's own node"), [this]()
		{
			if (!SetUpScratch(AGameModeBase::StaticClass()) || !LowerDoc(FString(DisplayNameDoc) + TEXT(
				"(event `DslOther`\n"
				"\t(`KismetSystemLibrary.PrintString` (`KismetSystemLibrary.GetDisplayName` self)))\n")))
			{
				return;
			}
			UK2Node_VariableGet* Probe = Cast<UK2Node_VariableGet>(PlaceInstigatorGetter());
			UK2Node_VariableGet* Other = Cast<UK2Node_VariableGet>(PlaceInstigatorGetter());
			UEdGraphNode* OtherName = ArgumentNodeOf(TEXT("DslOther"));
			if (!TestTrue(TEXT("the getters placed"), Probe && Other))
			{
				return;
			}
			check(Probe && Other);
			if (!Feed(Probe->GetValuePin(), ArgumentNodeOf(TEXT("DslProbe")), TEXT("Object")) || !Feed(Other->GetValuePin(), OtherName, TEXT("Object")))
			{
				return;
			}
			const auto OtherStillFed = [Other, OtherName]()
			{
				const UEdGraphPin* Object = OtherName->FindPin(TEXT("Object"), EGPD_Input);
				return Object && Object->LinkedTo.Contains(Other->GetValuePin());
			};
			const FString Statement = TEXT("\t(`KismetSystemLibrary.PrintString` (`KismetSystemLibrary.GetDisplayName` (`self.Instigator`)))");

			TValueOrError<TArray<FDslForm>, FDslParseError> Twice = FDslParser::Parse(TEXT("(event `DslProbe`\n") + Statement + TEXT("\n") + Statement + TEXT(")\n"));
			if (!TestTrue(TEXT("the text parses"), Twice.HasValue()))
			{
				return;
			}
			TArray<FString> Warnings;
			FGraphDslError Error;
			TestFalse(TEXT("a second form naming the one held getter is a fresh placement, and refused"),
				Domain().Lower(Blueprint, FString(), Twice.GetValue(), Warnings, Error));
			TestTrue(FString::Printf(TEXT("by the access rule (got: %s)"), *Error.FormatForModel()), Error.FormatForModel().Contains(TEXT("is not accessible")));
			TestTrue(TEXT("the refused write leaves the held getter"), EventGraph->Nodes.Contains(Probe));
			TestTrue(TEXT("and the other entry's getter where it was"), OtherStillFed());

			// With the other entry written too, its getter is still its own: the refusal stays with the entry that has too few.
			TValueOrError<TArray<FDslForm>, FDslParseError> BothEntries = FDslParser::Parse(
				TEXT("(event `DslProbe`\n") + Statement + TEXT("\n") + Statement + TEXT(")\n(event `DslOther`\n") + Statement + TEXT(")\n"));
			if (!TestTrue(TEXT("the two-entry text parses"), BothEntries.HasValue()))
			{
				return;
			}
			FGraphDslError BothError;
			TestFalse(TEXT("the write naming both entries is refused"), Domain().Lower(Blueprint, FString(), BothEntries.GetValue(), Warnings, BothError));
			TestTrue(FString::Printf(TEXT("in the entry with two forms (got: %s)"), *BothError.FormatForModel()), BothError.FormatForModel().Contains(TEXT("event DslProbe")));
			TestTrue(TEXT("and the other entry's getter is still where it was"), OtherStillFed());

			Probe->NodeComment = TEXT("written before the text");
			if (!LowerDoc(TEXT("(event `DslProbe`\n") + Statement + TEXT(")\n")))
			{
				return;
			}
			const UEdGraphNode* ProbeName = ArgumentNodeOf(TEXT("DslProbe"));
			const UEdGraphPin* Object = ProbeName ? ProbeName->FindPin(TEXT("Object"), EGPD_Input) : nullptr;
			TestTrue(TEXT("one form keeps the held getter"), EventGraph->Nodes.Contains(Probe) && Object && Object->LinkedTo.Contains(Probe->GetValuePin()));
			TestTrue(TEXT("and takes the text's note, which is none"), Probe->NodeComment.IsEmpty());
			TestTrue(TEXT("the entry the text leaves out keeps its getter"), OtherStillFed());
		});

		// The read names shared values in node path order, which a graph's node order need not follow.
		It(TEXT("takes held nodes over in the order the read names them, so the text stays fixed"), [this]()
		{
			const FString Statement = TEXT("\t(`KismetSystemLibrary.PrintString` (`KismetSystemLibrary.GetDisplayName` self))\n");
			if (!SetUpScratch(AGameModeBase::StaticClass())
				|| !LowerDoc(TEXT("(event `DslProbe`\n") + Statement + Statement + Statement + Statement + TEXT(")\n")))
			{
				return;
			}
			UK2Node_VariableGet* First = Cast<UK2Node_VariableGet>(PlaceInstigatorGetter());
			UK2Node_VariableGet* Second = Cast<UK2Node_VariableGet>(PlaceInstigatorGetter());
			if (!TestTrue(TEXT("the getters placed"), First && Second))
			{
				return;
			}
			check(First && Second);
			// The first getter moves to the end of the graph's node list; its path stays the lower one.
			EventGraph->RemoveNode(First);
			EventGraph->AddNode(First, /*bFromUI*/ false, /*bSelectNewNode*/ false);
			TArray<UEdGraphNode*> DisplayNames;
			for (UEdGraphNode* Node : EventGraph->Nodes)
			{
				const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
				if (Call && Call->GetTargetFunction() && Call->GetTargetFunction()->GetFName() == GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, GetDisplayName))
				{
					DisplayNames.Add(Node);
				}
			}
			if (!TestEqual(TEXT("four display names"), DisplayNames.Num(), 4)
				|| !Feed(First->GetValuePin(), DisplayNames[0], TEXT("Object")) || !Feed(Second->GetValuePin(), DisplayNames[1], TEXT("Object"))
				|| !Feed(Second->GetValuePin(), DisplayNames[2], TEXT("Object")) || !Feed(First->GetValuePin(), DisplayNames[3], TEXT("Object"))
				|| !RaiseAll())
			{
				return;
			}
			const FDslForm* Entry = FindEntry(TEXT("DslProbe"));
			const FString Read = Entry ? FDslFormatter::FormatInline(*Entry) : FString();
			for (int32 Pass = 1; Pass <= 2; ++Pass)
			{
				if (!LowerRaised() || !RaiseAll())
				{
					return;
				}
				Entry = FindEntry(TEXT("DslProbe"));
				TestEqual(FString::Printf(TEXT("write %d reads back unchanged"), Pass), Entry ? FDslFormatter::FormatInline(*Entry) : FString(), Read);
			}
			TestTrue(TEXT("both held getters are kept"), EventGraph->Nodes.Contains(First) && EventGraph->Nodes.Contains(Second));
		});

		/** A held call to an internal vector function, read whole and then split, with one member wired into a later statement so
		 *  the node stays in the entry's footprint. Raised holds the read from before the split. */
		const auto SetUpSplitHeldCall = [this](UEdGraphNode*& OutCall) -> bool
		{
			if (!LowerDoc(TEXT(
				"(event `DslProbe`\n"
				"\t(`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_VectorToString` (0.0 0.0 0.0)))\n"
				"\t(`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_DoubleToString` 1.5)))\n")))
			{
				return false;
			}
			UFunction* VEase = UKismetMathLibrary::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, VEase));
			OutCall = VEase ? PlaceUngated(*UBlueprintFunctionNodeSpawner::Create(VEase)) : nullptr;
			if (!TestNotNull(TEXT("the call placed"), OutCall))
			{
				return false;
			}
			check(OutCall);
			if (!Feed(OutCall->FindPin(UEdGraphSchema_K2::PN_ReturnValue, EGPD_Output), ArgumentNodeOf(TEXT("DslProbe")), TEXT("InVec"))
				|| !RaiseAll())
			{
				return false;
			}
			UEdGraphPin* Whole = OutCall->FindPin(UEdGraphSchema_K2::PN_ReturnValue, EGPD_Output);
			GetDefault<UEdGraphSchema_K2>()->SplitPin(Whole, /*bNotify*/ false);
			UEdGraphNode* DoubleToString = nullptr;
			for (UEdGraphNode* Node : EventGraph->Nodes)
			{
				const UK2Node_CallFunction* Conversion = Cast<UK2Node_CallFunction>(Node);
				if (Conversion && Conversion->GetTargetFunction() && Conversion->GetTargetFunction()->GetFName() == GET_FUNCTION_NAME_CHECKED(UKismetStringLibrary, Conv_DoubleToString))
				{
					DoubleToString = Node;
				}
			}
			if (!TestTrue(TEXT("the result split"), Whole && !Whole->SubPins.IsEmpty()))
			{
				return false;
			}
			check(Whole);
			return Feed(Whole->SubPins[0], DoubleToString, TEXT("InDouble"));
		};

		It(TEXT("recombines the split pins of a held node, as a fresh node has none"), [this, SetUpSplitHeldCall]()
		{
			UEdGraphNode* Call = nullptr;
			if (!SetUpSplitHeldCall(Call) || !LowerRaised())
			{
				return;
			}
			const UEdGraphPin* Result = Call->FindPin(UEdGraphSchema_K2::PN_ReturnValue, EGPD_Output);
			TestTrue(TEXT("the call is the one the graph held"), EventGraph->Nodes.Contains(Call));
			TestTrue(TEXT("with its result whole and wired"), Result && Result->SubPins.IsEmpty() && !Result->LinkedTo.IsEmpty());
		});

		It(TEXT("leaves a held node as it was when a later form is refused"), [this, SetUpSplitHeldCall]()
		{
			UEdGraphNode* Call = nullptr;
			if (!SetUpSplitHeldCall(Call))
			{
				return;
			}
			const UEdGraphPin* Member = Call->FindPin(UEdGraphSchema_K2::PN_ReturnValue, EGPD_Output)->SubPins[0];
			const FName MemberName = Member->PinName;
			const UEdGraphNode* MemberReader = Member->LinkedTo.IsEmpty() ? nullptr : Member->LinkedTo[0]->GetOwningNode();
			// The held call is taken over and reset, then a statement after it names nothing.
			FDslForm* Entry = Raised.FindByPredicate([](const FDslForm& Form)
			{
				return Form.Kind == EDslFormKind::List && Form.Items.Num() >= 2 && Form.Items[1].StringValue.Equals(TEXT("DslProbe"), ESearchCase::CaseSensitive);
			});
			if (!TestNotNull(TEXT("the entry raised"), Entry))
			{
				return;
			}
			Entry->Items.Add(ParseForm(TEXT("(`KismetSystemLibrary.DslNoSuchFunction`)")));
			if (!TestNotNull(TEXT("an editor"), GEditor))
			{
				return;
			}
			TArray<FString> Warnings;
			FGraphDslError Error;
			// A refused write is undone through its transaction, as the service undoes it.
			GEditor->BeginTransaction(FText::FromString(TEXT("DslRefusedWrite")));
			const bool bWritten = Domain().Lower(Blueprint, FString(), Raised, Warnings, Error);
			GEditor->EndTransaction();
			TestFalse(TEXT("the write is refused"), bWritten);
			GEditor->UndoTransaction();
			const UEdGraphPin* Restored = Call->FindPin(MemberName, EGPD_Output);
			TestTrue(TEXT("the held call is split again"), Restored != nullptr && Restored->ParentPin != nullptr);
			TestTrue(TEXT("and its member still feeds what it fed"), Restored && MemberReader && Restored->LinkedTo.ContainsByPredicate(
				[MemberReader](const UEdGraphPin* Linked) { return Linked && Linked->GetOwningNode() == MemberReader; }));
		});

		It(TEXT("keeps a held call the palette filters out, and resets what the text leaves unsaid"), [this]()
		{
			if (!LowerDoc(TEXT(
				"(event `DslProbe`\n"
				"\t(`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_DoubleToString` 1.5)))\n")))
			{
				return;
			}
			// An internal function: the editor's own nodes call it, and its palette leaves it out.
			UFunction* Ease = UKismetMathLibrary::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, Ease));
			UEdGraphNode* Call = Ease ? PlaceUngated(*UBlueprintFunctionNodeSpawner::Create(Ease)) : nullptr;
			if (!TestNotNull(TEXT("the call placed"), Call))
			{
				return;
			}
			check(Call);
			if (!Feed(Call->FindPin(UEdGraphSchema_K2::PN_ReturnValue, EGPD_Output), ArgumentNodeOf(TEXT("DslProbe")), TEXT("InDouble")))
			{
				return;
			}
			FString Refusal;
			TestNull(TEXT("the editor would not place the call fresh"),
				UE::BlueprintReferences::CreateNodeFromReference(*EventGraph, UE::BlueprintReferences::GetNodeReference(*Call), FVector2D::ZeroVector, Refusal));
			if (!RaiseAll())
			{
				return;
			}
			// Changed after the read, so the text says nothing of either.
			UEdGraphPin* Steps = Call->FindPin(TEXT("Steps"), EGPD_Input);
			if (!TestNotNull(TEXT("the steps input"), Steps))
			{
				return;
			}
			const FString StepsDefault = Steps->GetDefaultAsString();
			GetDefault<UEdGraphSchema_K2>()->TrySetDefaultValue(*Steps, TEXT("7"));
			Call->NodeComment = TEXT("written after the read");
			if (!LowerRaised())
			{
				return;
			}
			TestTrue(TEXT("the call is the one the graph held"), EventGraph->Nodes.Contains(Call));
			Steps = Call->FindPin(TEXT("Steps"), EGPD_Input);
			TestEqual(TEXT("an input the text leaves unsaid returns to its default"), Steps ? Steps->GetDefaultAsString() : FString(), StepsDefault);
			TestTrue(TEXT("and so does the note"), Call->NodeComment.IsEmpty());
		});

		It(TEXT("reads and writes back a multi-compare node with its cases and the tags wired to them"), [this]()
		{
			UClass* CompareClass = FindFirstObject<UClass>(TEXT("GameplayTagsK2Node_MultiCompareGameplayTagContainer"), EFindFirstObjectOptions::NativeFirst);
			FEdGraphPinType ContainerType;
			ContainerType.PinCategory = UEdGraphSchema_K2::PC_Struct;
			ContainerType.PinSubCategoryObject = FGameplayTagContainer::StaticStruct();
			if (!TestNotNull(TEXT("the GameplayTagsEditor compare class"), CompareClass)
				|| !TestTrue(TEXT("a tag container variable added"), FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("DslTags"), ContainerType))
				|| !LowerDoc(TEXT(
					"(event `DslProbe`\n"
					"\t(`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_BoolToString` true)))\n")))
			{
				return;
			}
			UEdGraphNode* Compare = PlaceUngated(*UBlueprintNodeSpawner::Create(CompareClass));
			if (!TestNotNull(TEXT("the compare placed"), Compare) || !TestTrue(TEXT("and grown to two cases"), Ops().GrowNodePin(Compare).bValue))
			{
				return;
			}
			// A case pin is by reference, so its tags arrive on a wire.
			const FProperty* TagsProperty = FindFProperty<FProperty>(Blueprint->SkeletonGeneratedClass, TEXT("DslTags"));
			UK2Node_VariableGet* Getter = TagsProperty
				? Cast<UK2Node_VariableGet>(PlaceUngated(*UBlueprintVariableNodeSpawner::CreateFromMemberOrParam(UK2Node_VariableGet::StaticClass(), TagsProperty, nullptr))) : nullptr;
			if (!TestNotNull(TEXT("the tags getter"), Getter))
			{
				return;
			}
			check(Getter);
			if (!Feed(Getter->GetValuePin(), Compare, TEXT("TagCase_1"))
				|| !Feed(Compare->FindPin(TEXT("Case_1 True"), EGPD_Output), ArgumentNodeOf(TEXT("DslProbe")), TEXT("InBool"))
				|| !RaiseAll())
			{
				return;
			}
			const FDslForm* Entry = FindEntry(TEXT("DslProbe"));
			const FString First = Entry ? FDslFormatter::FormatInline(*Entry) : FString();
			if (!LowerRaised() || !RaiseAll())
			{
				return;
			}
			Entry = FindEntry(TEXT("DslProbe"));
			TestEqual(TEXT("the text reads back unchanged"), Entry ? FDslFormatter::FormatInline(*Entry) : FString(), First);
			UEdGraphNode* Written = nullptr;
			for (UEdGraphNode* Node : EventGraph->Nodes)
			{
				Written = Node && Node->GetClass() == CompareClass ? Node : Written;
			}
			const FIntProperty* NumberOfPins = FindFProperty<FIntProperty>(CompareClass, TEXT("NumberOfPins"));
			if (!TestNotNull(TEXT("the written compare"), Written) || !TestNotNull(TEXT("its case count"), NumberOfPins))
			{
				return;
			}
			check(Written && NumberOfPins);
			TestEqual(TEXT("with both cases"), NumberOfPins->GetPropertyValue_InContainer(Written), 2);
			const UEdGraphPin* WrittenCase = Written->FindPin(TEXT("TagCase_1"), EGPD_Input);
			const UEdGraphNode* WrittenTags = WrittenCase && !WrittenCase->LinkedTo.IsEmpty() ? WrittenCase->LinkedTo[0]->GetOwningNode() : nullptr;
			TestEqual(TEXT("and the tags wired to the second"), WrittenTags ? UE::BlueprintReferences::GetNodeReference(*WrittenTags) : FString(), UE::BlueprintReferences::GetNodeReference(*Getter));
		});
	});

	Describe(TEXT("UninvitedNodes"), [this]()
	{
		It(TEXT("adds no event of its own when a write binds a delegate, twice over"), [this]()
		{
			/** The add verb lowers to a plain AddDelegate. Unlike the editor's Assign convenience
			 * node it never creates a provisional backing event, and a second identical write must
			 * not add another node. */
			// The dispatcher is the Blueprint's own member, so this needs a real asset.
			if (!SetUpAssetScratch() || !AddDispatcher(TEXT("OnProbe"))) { return; }
			const TArray<FBlueprintDslGraphInfo> Pages = Ops().GetGraphInfos(Blueprint);
			if (!TestTrue(TEXT("event page after adding the dispatcher"), Pages.Num() > 0))
			{
				return;
			}
			EventGraph = Pages[0].Graph;

			const FString Doc = TEXT(
				"(event `self.ReceiveBeginPlay`\n"
				"\t(add `self.OnProbe` (delegate `Handler`)))\n"
				"\n"
				"(event `Handler`)\n");

			if (!LowerDoc(Doc))
			{
				return;
			}
			const int32 AfterFirst = CustomEventCount();
			if (!LowerDoc(Doc))
			{
				return;
			}
			const int32 AfterSecond = CustomEventCount();
			TestEqual(TEXT("writing the same document twice adds no custom event"),
				AfterSecond, AfterFirst);

			// The document retains exactly one handler.
			TestEqual(TEXT("exactly the declared handler exists"), AfterFirst, 1);
		});
	});

	Describe(TEXT("SplitStructPins"), [this]()
	{
		/** Lowers Doc, splits the named input of the one node with TypeId Call, sets each leaf's
		 *  default from Leaves, and returns the raised Split entry as inline text. */
		auto SplitAndRaise = [this](const TCHAR* Doc, const TCHAR* Call, const TCHAR* Pin,
			const TArray<TPair<FString, FString>>& Leaves) -> FString
		{
			if (!Ready() || !LowerDoc(Doc))
			{
				return FString();
			}
			UEdGraphPin* Parent = nullptr;
			for (UEdGraphNode* Node : Ops().GetNodes(EventGraph))
			{
				if (Ops().GetNodeInfo(Node).TypeId == Call)
				{
					Parent = Node->FindPin(FName(Pin), EGPD_Input);
				}
			}
			if (!TestNotNull(TEXT("the struct input"), Parent))
			{
				return FString();
			}
			check(Parent);
			const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
			Schema->SplitPin(Parent, /*bNotify*/ true);
			for (const TPair<FString, FString>& Leaf : Leaves)
			{
				UEdGraphPin* LeafPin = Parent->GetOwningNode()->FindPin(
					FName(FString::Printf(TEXT("%s_%s"), Pin, *Leaf.Key)), EGPD_Input);
				if (!TestNotNull(*FString::Printf(TEXT("the split %s leaf"), *Leaf.Key), LeafPin))
				{
					return FString();
				}
				Schema->TrySetDefaultValue(*LeafPin, Leaf.Value);
			}
			if (!RaiseAll())
			{
				return FString();
			}
			const FDslForm* Entry = FindEntry(TEXT("Split"));
			return TestNotNull(TEXT("the entry raised"), Entry) ? FDslFormatter::FormatInline(*Entry) : FString();
		};

		It(TEXT("collapses split vector leaves to a tuple"), [this, SplitAndRaise]()
		{
			const FString Text = SplitAndRaise(
				TEXT("(event `Split`\n\t(`self.K2_SetActorLocation` (1 2 3)))\n"),
				TEXT("self.K2_SetActorLocation"), TEXT("NewLocation"),
				{ { TEXT("X"), TEXT("1") }, { TEXT("Y"), TEXT("5") }, { TEXT("Z"), TEXT("3") } });
			TestTrue(FString::Printf(TEXT("the leaves read as one vector (got: %s)"), *Text),
				Text.Contains(TEXT("(`self.K2_SetActorLocation` (1.0 5.0 3.0))"), ESearchCase::CaseSensitive));
		});

		It(TEXT("collapses split leaves named by a make function to a struct form"), [this, SplitAndRaise]()
		{
			/** Transform's split leaves are Location/Rotation/Scale, MakeTransform's parameters
			 *  rather than its fields; the struct form spells those same names and omits the
			 *  leaves K2 left at their defaults. */
			const FString Text = SplitAndRaise(
				TEXT("(event `Split`\n\t(`self.K2_SetActorTransform`))\n"),
				TEXT("self.K2_SetActorTransform"), TEXT("NewTransform"),
				{ { TEXT("Location"), TEXT("1,2,3") } });
			TestTrue(FString::Printf(TEXT("the leaves read as a struct form (got: %s)"), *Text),
				Text.Contains(TEXT("(struct :`Location` (1.0 2.0 3.0))"), ESearchCase::CaseSensitive));
		});

		It(TEXT("synthesizes the break verb for a split output of a table-less struct"), [this]()
		{
			/** Margin has no native make or break function, so a split pin over it has to read
			 *  back through the struct verbs. The split itself is an editor gesture the text
			 *  cannot express, so the test performs it on the live graph after lowering. */
			if (!Ready() || !LowerDoc(TEXT(
				"(event `Split`\n"
				"\t(`self.SetActorTickInterval` 0.5))\n")))
			{
				return;
			}
			const FBlueprintDslNodeResult Made = Ops().CreateMemberNode(
				EventGraph, TEXT("Margin"), EBpMemberOpKind::MakeStruct, FIntPoint(0, 0));
			if (!TestTrue(FString::Printf(TEXT("make verb creates (%s)"), *Made.Error), Made.bSuccess))
			{
				return;
			}
			TestEqual(TEXT("the node is a struct make"),
				Ops().GetNodeInfo(Made.Node).NodeClass, FString(TEXT("K2Node_MakeStruct")));
			TestEqual(TEXT("the node reads back as the type reference under its verb"),
				Ops().GetNodeInfo(Made.Node).TypeId, UE::BlueprintReferences::MakeReference(UE::BlueprintReferences::EReferenceVerb::Make, TEXT("Margin")));

			UEdGraphPin* StructOut = Made.Node->FindPin(FName(TEXT("Margin")), EGPD_Output);
			if (!TestNotNull(TEXT("the make node's struct output"), StructOut))
			{
				return;
			}
			GetDefault<UEdGraphSchema_K2>()->SplitPin(StructOut, /*bNotify*/ true);
			UEdGraphPin* TopLeaf = nullptr;
			for (UEdGraphPin* Pin : Made.Node->Pins)
			{
				if (Pin && Pin->ParentPin == StructOut
					&& Pin->PinName.ToString().EndsWith(TEXT("Top"), ESearchCase::CaseSensitive))
				{
					TopLeaf = Pin;
				}
			}
			if (!TestNotNull(TEXT("the split Top leaf"), TopLeaf))
			{
				return;
			}
			UEdGraphPin* Consumer = nullptr;
			for (UEdGraphNode* Node : Ops().GetNodes(EventGraph))
			{
				if (Ops().GetNodeInfo(Node).TypeId == TEXT("self.SetActorTickInterval"))
				{
					Consumer = Node->FindPin(FName(TEXT("TickInterval")), EGPD_Input);
				}
			}
			if (!TestNotNull(TEXT("the tick-interval input"), Consumer)
				|| !TestTrue(TEXT("leaf wires into the consumer"),
					GetDefault<UEdGraphSchema_K2>()->TryCreateConnection(TopLeaf, Consumer))
				|| !RaiseAll())
			{
				return;
			}
			const FDslForm* Entry = FindEntry(TEXT("Split"));
			if (!TestNotNull(TEXT("the entry raised"), Entry))
			{
				return;
			}
			// The split read binds through (break `Margin` (make `Margin` ...)).
			const FDslForm* BreakBind = nullptr;
			for (const FDslForm& Item : Entry->Items)
			{
				if (Item.Kind == EDslFormKind::List && Item.Head().Equals(TEXT("bind"), ESearchCase::CaseSensitive)
					&& Item.Items.Num() == 3 && Item.Items[2].Kind == EDslFormKind::List
					&& Item.Items[2].Head().Equals(TEXT("break"), ESearchCase::CaseSensitive))
				{
					BreakBind = &Item;
				}
			}
			if (!TestNotNull(TEXT("a bind over the break verb"), BreakBind))
			{
				return;
			}
			check(BreakBind);
			const FDslForm& BreakForm = BreakBind->Items[2];
			TestTrue(TEXT("the break names the struct type"),
				BreakForm.Items.Num() >= 3 && BreakForm.Items[1].StringValue.Equals(TEXT("Margin"), ESearchCase::CaseSensitive));
			TestTrue(TEXT("the break reads the inlined make"),
				BreakForm.Items.Last().Kind == EDslFormKind::List
					&& BreakForm.Items.Last().Head().Equals(TEXT("make"), ESearchCase::CaseSensitive));
		});
	});

	Describe(TEXT("OperatorConversions"), [this]()
	{
		It(TEXT("spells an operand the operator converts implicitly as its conversion call"), [this]()
		{
			/** Editor-made content wires an IntPoint straight into a Vector2D operand pin and lets
			 *  the compiler cast it. Rebuilding that link from the bare source would type the
			 *  operator from the IntPoint, so the read spells the cast the compiler applies. */
			if (!Ready())
			{
				return;
			}
			FEdGraphPinType PointType;
			PointType.PinCategory = UEdGraphSchema_K2::PC_Struct;
			PointType.PinSubCategoryObject = TBaseStructure<FIntPoint>::Get();
			FBlueprintEditorUtils::AddMemberVariable(Blueprint, FName(TEXT("DslPoint")), PointType);
			FBlueprintActionDatabase::Get().RefreshAssetActions(Blueprint);
			if (!LowerDoc(TEXT(
				"(event `Split`\n"
				"\t(`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_Vector2dToString` (/ (`KismetMathLibrary.Conv_IntPointToVector2D` (`self.DslPoint`)) (`KismetMathLibrary.Conv_IntToDouble` 3)))))\n")))
			{
				return;
			}
			UEdGraphNode* Conversion = nullptr;
			for (UEdGraphNode* Node : Ops().GetNodes(EventGraph))
			{
				if (Ops().GetNodeInfo(Node).TypeId == TEXT("KismetMathLibrary.Conv_IntPointToVector2D"))
				{
					Conversion = Node;
				}
			}
			UEdGraphPin* In = Conversion ? Conversion->FindPin(FName(TEXT("InIntPoint")), EGPD_Input) : nullptr;
			UEdGraphPin* Out = Conversion ? Conversion->FindPin(UEdGraphSchema_K2::PN_ReturnValue, EGPD_Output) : nullptr;
			if (!TestNotNull(TEXT("the conversion node's pins"), In && Out ? Conversion : nullptr))
			{
				return;
			}
			check(Conversion && In && Out);
			if (!TestTrue(TEXT("the conversion is wired on both sides"), In->LinkedTo.Num() == 1 && Out->LinkedTo.Num() == 1))
			{
				return;
			}
			/** Replace the conversion with the state editor content carries: a direct link, with the
			 *  operand pin conformed to the wire's type while the node keeps its Vector2D overload. */
			UEdGraphPin* Source = In->LinkedTo[0];
			UEdGraphPin* Operand = Out->LinkedTo[0];
			Conversion->BreakAllNodeLinks();
			EventGraph->RemoveNode(Conversion);
			Source->MakeLinkTo(Operand);
			Operand->PinType = Source->PinType;
			if (!RaiseAll())
			{
				return;
			}
			const FDslForm* Entry = FindEntry(TEXT("Split"));
			const FString Text = Entry ? FDslFormatter::FormatInline(*Entry) : FString();
			TestTrue(FString::Printf(TEXT("the direct link reads inside its conversion (got: %s)"), *Text),
				Text.Contains(TEXT("(/ (`KismetMathLibrary.Conv_IntPointToVector2D` (`self.DslPoint`))"), ESearchCase::CaseSensitive));
		});

		It(TEXT("spells an operand the operator promotes by rank as its bare source"), [this]()
		{
			/** An int wired straight into a double operand ranks below it, and the engine breaks
			 *  overload ties toward the higher type, so rebuilding the bare link settles the same
			 *  double overload. The read spells no cast, and the write creates no conversion node. */
			if (!Ready())
			{
				return;
			}
			if (!LowerDoc(TEXT(
				"(event `Promote`\n"
				"\t(`self.SetActorTickInterval` (+ (`KismetMathLibrary.Conv_IntToDouble` (`KismetMathLibrary.Round` 2.5)) 1.0)))\n")))
			{
				return;
			}
			UEdGraphNode* Conversion = nullptr;
			for (UEdGraphNode* Node : Ops().GetNodes(EventGraph))
			{
				if (Ops().GetNodeInfo(Node).TypeId == TEXT("KismetMathLibrary.Conv_IntToDouble"))
				{
					Conversion = Node;
				}
			}
			UEdGraphPin* In = Conversion ? Conversion->FindPin(FName(TEXT("InInt")), EGPD_Input) : nullptr;
			UEdGraphPin* Out = Conversion ? Conversion->FindPin(UEdGraphSchema_K2::PN_ReturnValue, EGPD_Output) : nullptr;
			if (!TestNotNull(TEXT("the conversion node's pins"), In && Out ? Conversion : nullptr))
			{
				return;
			}
			check(Conversion && In && Out);
			if (!TestTrue(TEXT("the conversion is wired on both sides"), In->LinkedTo.Num() == 1 && Out->LinkedTo.Num() == 1))
			{
				return;
			}
			// The state editor content carries: a direct link, the operand pin conformed to the wire's int type.
			UEdGraphPin* Source = In->LinkedTo[0];
			UEdGraphPin* Operand = Out->LinkedTo[0];
			Conversion->BreakAllNodeLinks();
			EventGraph->RemoveNode(Conversion);
			Source->MakeLinkTo(Operand);
			Operand->PinType = Source->PinType;
			if (!RaiseAll())
			{
				return;
			}
			const FDslForm* Entry = FindEntry(TEXT("Promote"));
			const FString Text = Entry ? FDslFormatter::FormatInline(*Entry) : FString();
			TestTrue(FString::Printf(TEXT("the direct link reads as its bare source (got: %s)"), *Text),
				Text.Contains(TEXT("(+ (`KismetMathLibrary.Round` 2.5) 1.0)"), ESearchCase::CaseSensitive));
		});
	});

	Describe(TEXT("EventOverrides"), [this]()
	{
		It(TEXT("refuses an event override that already lives on another graph"), [this]()
		{
			if (!Ready()) { return; }
			/** One override node exists per event per Blueprint, and the spawner returns it from
			 *  any graph. Adopting it would move the node and wire statements across pages, so
			 *  the write must refuse instead. EndPlay has no default ghost node. */
			UEdGraph* SecondPage = FBlueprintEditorUtils::CreateNewGraph(
				Blueprint, TEXT("SecondPage"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddUbergraphPage(Blueprint, SecondPage);
			const FBlueprintDslNodeResult Override = Ops().CreateMemberNode(
				SecondPage, TEXT("self.ReceiveEndPlay"), EBpMemberOpKind::EntryPoint, FIntPoint::ZeroValue);
			if (!TestTrue(FString::Printf(TEXT("override created on the second page (%s)"), *Override.Error),
				Override.bSuccess))
			{
				return;
			}
			TValueOrError<TArray<FDslForm>, FDslParseError> Parsed = FDslParser::Parse(TEXT(
				"(event `self.ReceiveEndPlay`\n\t(`KismetSystemLibrary.PrintString` \"hi\"))\n"));
			if (!TestTrue(TEXT("doc parses"), Parsed.HasValue()))
			{
				return;
			}
			/** A whole-Blueprint write routes the entry to the page that owns it; the hazard is a
			 *  graph-scoped write to a page that does not. */
			TArray<FString> Warnings;
			FGraphDslError Error;
			TestFalse(TEXT("the scoped write refuses instead of adopting the foreign node"),
				Domain().Lower(Blueprint, TEXT("EventGraph"), Parsed.GetValue(), Warnings, Error));
			TestTrue(FString::Printf(TEXT("error names the conflict (got: %s)"), *Error.FormatForModel()),
				Error.FormatForModel().Contains(TEXT("already implemented"), ESearchCase::CaseSensitive));
		});

		It(TEXT("refuses bad input entry bodies with section errors"), [this]()
		{
			if (!Ready()) { return; }
			auto LowerText = [this](const TCHAR* Text, FGraphDslError& OutError) -> bool
			{
				TValueOrError<TArray<FDslForm>, FDslParseError> Parsed = FDslParser::Parse(Text);
				if (!TestTrue(TEXT("doc parses"), Parsed.HasValue()))
				{
					return true;
				}
				TArray<FString> Warnings;
				return Domain().Lower(Blueprint, TEXT("EventGraph"), Parsed.GetValue(), Warnings, OutError);
			};
			FGraphDslError PinError;
			TestFalse(TEXT("an unknown section pin refuses"), LowerText(TEXT(
				"(event `Key|F5`\n  (:`Squeezed`\n    (`KismetSystemLibrary.PrintString` \"x\")))\n"), PinError));
			TestTrue(FString::Printf(TEXT("error names the pin (got: %s)"), *PinError.FormatForModel()),
				PinError.FormatForModel().Contains(TEXT("Squeezed"), ESearchCase::CaseSensitive));
			FGraphDslError SectionError;
			TestFalse(TEXT("plain statements refuse without a section"), LowerText(TEXT(
				"(event `Key|F5`\n  (`KismetSystemLibrary.PrintString` \"x\"))\n"), SectionError));
			TestTrue(FString::Printf(TEXT("error points at sections (got: %s)"), *SectionError.FormatForModel()),
				SectionError.FormatForModel().Contains(TEXT("sections"), ESearchCase::CaseSensitive));
			FGraphDslError DeadError;
			TestFalse(TEXT("statements no section flow reaches refuse"), LowerText(TEXT(
				"(event `Key|F5`\n  (:`Pressed`)\n  (`KismetSystemLibrary.PrintString` \"x\"))\n"), DeadError));
			TestTrue(FString::Printf(TEXT("error says unreachable (got: %s)"), *DeadError.FormatForModel()),
				DeadError.FormatForModel().Contains(TEXT("unreachable"), ESearchCase::CaseSensitive));
		});

		It(TEXT("reads repeated key events, and refuses entries that share a label the editor keeps unique"), [this]()
		{
			if (!Ready()) { return; }
			/** The engine allows two input-key nodes for one key and binds both, so the read prints one entry per node.
			 *  They are placed directly, as the editor's menu can. */
			for (const int32 PosY : { 0, 400 })
			{
				UK2Node_InputKey* Key = NewObject<UK2Node_InputKey>(EventGraph);
				Key->InputKey = EKeys::F5;
				Key->NodePosY = PosY;
				Key->CreateNewGuid();
				Key->PostPlacedNewNode();
				Key->AllocateDefaultPins();
				EventGraph->AddNode(Key, /*bFromUI*/ false, /*bSelectNewNode*/ false);
			}
			TArray<FDslForm> Forms;
			FGraphDslError ReadError;
			TestTrue(FString::Printf(TEXT("the read accepts the repeated key (got: %s)"), *ReadError.FormatForModel()),
				Domain().Raise(Blueprint, FString(), Forms, ReadError));
			int32 KeyEntries = 0;
			for (const FDslForm& Form : Forms)
			{
				KeyEntries += Form.Items.Num() > 1 && Form.Items[1].StringValue.Equals(TEXT("Key|F5"), ESearchCase::CaseSensitive) ? 1 : 0;
			}
			TestEqual(TEXT("one entry per key node"), KeyEntries, 2);
			TValueOrError<TArray<FDslForm>, FDslParseError> Parsed = FDslParser::Parse(TEXT(
				"(event `DupA`\n  (`KismetSystemLibrary.PrintString` \"a\"))\n"
				"(event `DupA`\n  (`KismetSystemLibrary.PrintString` \"b\"))\n"));
			if (!TestTrue(TEXT("doc parses"), Parsed.HasValue()))
			{
				return;
			}
			TArray<FString> Warnings;
			FGraphDslError WriteError;
			// The document-level duplicate check upstream of the lower owns this refusal.
			TestFalse(TEXT("a duplicate entry name refuses"),
				Domain().Lower(Blueprint, TEXT("EventGraph"), Parsed.GetValue(), Warnings, WriteError));
			TestTrue(FString::Printf(TEXT("error names the duplicate (got: %s)"), *WriteError.FormatForModel()),
				WriteError.FormatForModel().Contains(TEXT("duplicate (event"), ESearchCase::CaseSensitive));
		});

	});

	Describe(TEXT("ParentCall"), [this]()
	{
		It(TEXT("writes a parent call inside an event override and reads it back"), [this]()
		{
			if (!Ready() || !ReparentToBeginPlayOverride())
			{
				return;
			}
			/** Clear the auto-spawned default events: the lower would reuse the BeginPlay one along
			 *  with its ghost note, and the write must create the entry itself. */
			for (UEdGraphNode* Node : Ops().GetNodes(EventGraph))
			{
				TestTrue(TEXT("default event node removed"), Ops().DeleteNode(Node).bSuccess);
			}
			if (!LowerDoc(ParentCallDoc) || !RaiseAll())
			{
				return;
			}
			const FDslForm* Entry = FindEntry(BeginPlayEntry);
			if (!TestNotNull(TEXT("the override entry raised"), Entry))
			{
				return;
			}
			const FDslForm* Statement = nullptr;
			for (const FDslForm& Item : Entry->Items)
			{
				if (Item.Kind == EDslFormKind::List && Item.Head().Equals(ParentCallType, ESearchCase::CaseSensitive))
				{
					Statement = &Item;
					break;
				}
			}
			TestNotNull(TEXT("the entry holds the parent call statement"), Statement);
			TestNotNull(TEXT("the graph holds the parent call node"),
				NodeByTypeId(EventGraph, ParentCallType));
		});
	});
}

// Which Blueprint classes and graphs the domain serves.
BEGIN_DEFINE_SPEC(FBlueprintDslSubclassSpec, "GraphDsl.Blueprint.Domain", BlueprintDslDomainTest::SpecFlags)
	BlueprintDslTest::FTempBlueprints Temp;

	UBlueprint* MakeOfClass(const TCHAR* Name, UClass* ParentClass, UClass* BlueprintClass,
		UClass* GeneratedClass = UBlueprintGeneratedClass::StaticClass())
	{
		Temp.Assets.Add(MakeUnique<TestKit::TGraphDslAssetFixture<UBlueprint>>(
			*FString::Printf(TEXT("/Temp/GraphDslSubclass_%s"), Name), Name,
			[this, ParentClass, BlueprintClass, GeneratedClass](UPackage* Package, const TCHAR* AssetName)
			{
				return Temp.Fixtures.Make(Package, AssetName, ParentClass, BlueprintClass, GeneratedClass);
			}));
		return Temp.Assets.Last()->Asset;
	}

	TValueOrError<FGraphDslResult, FGraphDslError> Read(UBlueprint& Blueprint, const FString& Scope = FString())
	{
		return FGraphDslService::Get().Read(FBlueprintDslDomain::Get(), Blueprint.GetPathName(), Scope, /*bIncludePositions*/ false);
	}

	void ExpectRefusal(UBlueprint& Blueprint, FName ErrorCode, const TCHAR* MessagePart, const FString& Scope = FString())
	{
		const TValueOrError<FGraphDslResult, FGraphDslError> Result = Read(Blueprint, Scope);
		if (!TestTrue(TEXT("the read is refused"), Result.HasError()))
		{
			return;
		}
		const FString Message = Result.GetError().FormatForModel();
		TestTrue(FString::Printf(TEXT("the refusal is %s (got: %s)"), *ErrorCode.ToString(), *Message),
			TestKit::HasErrorCode(Message, ErrorCode));
		TestTrue(FString::Printf(TEXT("the message says \"%s\" (got: %s)"), MessagePart, *Message),
			Message.Contains(MessagePart, ESearchCase::CaseSensitive));
	}

	// Writes Doc, then checks that Read, Write of that text, Read gives the same text.
	void ExpectRoundTrip(UBlueprint& Blueprint, const FString& Doc, const TCHAR* ExpectedCall)
	{
		const TValueOrError<FGraphDslResult, FGraphDslError> Seeded = BlueprintDslTest::WriteDoc(Blueprint, Doc);
		if (!TestFalse(FString::Printf(TEXT("the document writes (got: %s)"),
			Seeded.HasError() ? *Seeded.GetError().FormatForModel() : TEXT("")), Seeded.HasError()))
		{
			return;
		}
		const TValueOrError<FGraphDslResult, FGraphDslError> First = Read(Blueprint);
		if (!TestFalse(FString::Printf(TEXT("the first read succeeds (got: %s)"),
			First.HasError() ? *First.GetError().FormatForModel() : TEXT("")), First.HasError()))
		{
			return;
		}
		const FString FirstText = First.GetValue().Dsl;
		TestTrue(FString::Printf(TEXT("the read holds the call (got: %s)"), *FirstText),
			FirstText.Contains(ExpectedCall, ESearchCase::CaseSensitive));
		const TValueOrError<FGraphDslResult, FGraphDslError> Rewritten = BlueprintDslTest::WriteDoc(Blueprint, FirstText);
		if (!TestFalse(FString::Printf(TEXT("the read text writes back (got: %s)"),
			Rewritten.HasError() ? *Rewritten.GetError().FormatForModel() : TEXT("")), Rewritten.HasError()))
		{
			return;
		}
		const TValueOrError<FGraphDslResult, FGraphDslError> Second = Read(Blueprint);
		if (!TestFalse(TEXT("the second read succeeds"), Second.HasError()))
		{
			return;
		}
		TestEqual(TEXT("the text survives the round trip"), Second.GetValue().Dsl, FirstText);
	}

	static UClass* FindClass(const TCHAR* PackageName, const TCHAR* ClassName)
	{
		return FindObject<UClass>(FTopLevelAssetPath(PackageName, ClassName));
	}

	TUniquePtr<BlueprintDslTest::FLevelScriptFixture> LevelScript;

	// Seeds the level Blueprint with a printing BeginPlay, then returns its event graph.
	UEdGraph* SeedLevelScript()
	{
		BlueprintDslTest::ClearEventGraphs(*LevelScript->Blueprint);
		const TValueOrError<FGraphDslResult, FGraphDslError> Seeded = BlueprintDslTest::WriteDoc(*LevelScript->Blueprint, LevelScriptDoc);
		if (!TestFalse(FString::Printf(TEXT("the seed document writes (got: %s)"),
			Seeded.HasError() ? *Seeded.GetError().FormatForModel() : TEXT("")), Seeded.HasError()))
		{
			return nullptr;
		}
		UEdGraph* EventGraph = FBlueprintEditorUtils::FindEventGraph(LevelScript->Blueprint);
		TestNotNull(TEXT("the level Blueprint has an event graph"), EventGraph);
		return EventGraph;
	}

	static constexpr const TCHAR* LevelScriptDoc = TEXT(
		"(event self.ReceiveBeginPlay\n"
		"\t(KismetSystemLibrary.PrintString \"hello\"))\n");
END_DEFINE_SPEC(FBlueprintDslSubclassSpec)

void FBlueprintDslSubclassSpec::Define()
{
	AfterEach([this]()
	{
		LevelScript.Reset();
		Temp.Release();
	});

	Describe(TEXT("Subclass"), [this]()
	{
		It(TEXT("EditorUtility"), [this]()
		{
			UClass* BlueprintClass = FindClass(TEXT("/Script/Blutility"), TEXT("EditorUtilityBlueprint"));
			UClass* ParentClass = FindClass(TEXT("/Script/Blutility"), TEXT("EditorUtilityObject"));
			if (!BlueprintClass || !ParentClass || !FindClass(TEXT("/Script/EditorScriptingUtilities"), TEXT("EditorAssetLibrary")))
			{
				AddInfo(TEXT("Blutility or EditorScriptingUtilities is not loaded; skipped."));
				return;
			}
			UBlueprint* Blueprint = MakeOfClass(TEXT("EditorUtility"), ParentClass, BlueprintClass);
			BlueprintDslTest::ClearEventGraphs(*Blueprint);
			TestTrue(TEXT("the toolset serves the class"), UE::BlueprintDsl::IsServedBlueprintClass(Blueprint->GetClass()));
			ExpectRoundTrip(*Blueprint, TEXT(
				"(event Probe\n"
				"\t(EditorAssetLibrary.DoesAssetExist \"/Engine/BasicShapes/Cube\"))\n"),
				TEXT("EditorAssetLibrary.DoesAssetExist"));
		});

		It(TEXT("GameplayAbility"), [this]()
		{
			UClass* BlueprintClass = FindClass(TEXT("/Script/GameplayAbilities"), TEXT("GameplayAbilityBlueprint"));
			UClass* ParentClass = FindClass(TEXT("/Script/GameplayAbilities"), TEXT("GameplayAbility"));
			if (!BlueprintClass || !ParentClass)
			{
				AddInfo(TEXT("GameplayAbilities is not loaded; skipped."));
				return;
			}
			UClass* GraphClass = FindClass(TEXT("/Script/GameplayAbilitiesEditor"), TEXT("GameplayAbilityGraph"));
			UClass* SchemaClass = FindClass(TEXT("/Script/GameplayAbilitiesEditor"), TEXT("GameplayAbilityGraphSchema"));
			if (!GraphClass || !SchemaClass)
			{
				AddInfo(TEXT("GameplayAbilitiesEditor is not loaded; skipped."));
				return;
			}
			UBlueprint* Blueprint = MakeOfClass(TEXT("GameplayAbility"), ParentClass, BlueprintClass);
			// As the Gameplay Ability factory builds a root ability: its own page replaces the EventGraph.
			UEdGraph* AbilityGraph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, TEXT("Gameplay Ability Graph"), GraphClass, SchemaClass);
			FBlueprintEditorUtils::RemoveGraphs(Blueprint, TArray<UEdGraph*>(Blueprint->UbergraphPages));
			FBlueprintEditorUtils::AddUbergraphPage(Blueprint, AbilityGraph);
			TestTrue(TEXT("the toolset serves the class"), UE::BlueprintDsl::IsServedBlueprintClass(Blueprint->GetClass()));
			ExpectRoundTrip(*Blueprint, TEXT(
				"(event self.K2_ActivateAbility\n"
				"\t(self.K2_EndAbility))\n"),
				TEXT("(event `self.K2_ActivateAbility`"));
			TestEqual(TEXT("the ability graph is the only page"), Blueprint->UbergraphPages.Num(), 1);
			TestTrue(TEXT("the ability graph holds the written nodes"), AbilityGraph->Nodes.Num() >= 2);
		});

		It(TEXT("AnimServed"), [this]()
		{
			UAnimBlueprint* Blueprint = CastChecked<UAnimBlueprint>(MakeOfClass(TEXT("AnimServed"),
				UAnimInstance::StaticClass(), UAnimBlueprint::StaticClass(), UAnimBlueprintGeneratedClass::StaticClass()));
			Blueprint->bIsTemplate = true;
			TestTrue(TEXT("the toolset serves the class"), UE::BlueprintDsl::IsServedBlueprintClass(Blueprint->GetClass()));
		});

		It(TEXT("Unlisted"), [this]()
		{
			UBlueprint* Blueprint = MakeOfClass(TEXT("Unlisted"), AActor::StaticClass(), UBlueprintDslUnlistedTestBlueprint::StaticClass());
			ExpectRefusal(*Blueprint, BlueprintDsl::ErrorCodes::UnsupportedAssetClass, TEXT("assets are not supported by the blueprint domain"));
			ExpectRefusal(*Blueprint, BlueprintDsl::ErrorCodes::UnsupportedAssetClass, TEXT("supported: Blueprint, "));
			ExpectRefusal(*Blueprint, BlueprintDsl::ErrorCodes::UnsupportedAssetClass, TEXT("Level Blueprint"));
			TestFalse(TEXT("the toolset does not serve the class"), UE::BlueprintDsl::IsServedBlueprintClass(Blueprint->GetClass()));
		});

		It(TEXT("PluginClasses"), [this]()
		{
			const TCHAR* const Classes[][2] =
			{
				{ TEXT("/Script/InterchangeEngine"), TEXT("InterchangeBlueprintPipelineBase") },
				{ TEXT("/Script/ActorModifierCoreBlueprint"), TEXT("ActorModifierCoreBlueprint") },
				{ TEXT("/Script/SceneStateBlueprint"), TEXT("SceneStateTaskBlueprint") },
			};
			for (const TCHAR* const* Entry : Classes)
			{
				UClass* BlueprintClass = FindClass(Entry[0], Entry[1]);
				if (!BlueprintClass)
				{
					AddInfo(FString::Printf(TEXT("%s is not loaded; skipped."), Entry[1]));
					continue;
				}
				TestTrue(FString::Printf(TEXT("%s is served"), Entry[1]), UE::BlueprintDsl::IsServedBlueprintClass(BlueprintClass));
			}
		});
	});

	Describe(TEXT("LevelScript"), [this]()
	{
		BeforeEach([this]()
		{
			LevelScript = MakeUnique<BlueprintDslTest::FLevelScriptFixture>();
		});

		It(TEXT("RoundTrip"), [this]()
		{
			const UE::BlueprintDsl::Private::FScopedOpenLevelOverride OpenLevel(LevelScript->World->PersistentLevel);
			TestTrue(TEXT("the toolset serves the class"), UE::BlueprintDsl::IsServedBlueprintClass(LevelScript->Blueprint->GetClass()));
			BlueprintDslTest::ClearEventGraphs(*LevelScript->Blueprint);
			ExpectRoundTrip(*LevelScript->Blueprint, LevelScriptDoc, TEXT("KismetSystemLibrary.PrintString"));
		});

		It(TEXT("LiteralRefused"), [this]()
		{
			const UE::BlueprintDsl::Private::FScopedOpenLevelOverride OpenLevel(LevelScript->World->PersistentLevel);
			UEdGraph* EventGraph = SeedLevelScript();
			if (!EventGraph)
			{
				return;
			}
			FGraphNodeCreator<UK2Node_Literal> Creator(*EventGraph);
			UK2Node_Literal* Literal = Creator.CreateNode(/*bSelectNewNode*/ false);
			Literal->SetObjectRef(LevelScript->Actor);
			Creator.Finalize();
			ExpectRefusal(*LevelScript->Blueprint, BlueprintDsl::ErrorCodes::LevelActorReference, *EventGraph->GetName());
		});

		It(TEXT("ActorBoundEventRefused"), [this]()
		{
			const UE::BlueprintDsl::Private::FScopedOpenLevelOverride OpenLevel(LevelScript->World->PersistentLevel);
			UEdGraph* EventGraph = SeedLevelScript();
			if (!EventGraph)
			{
				return;
			}
			const FMulticastDelegateProperty* Delegate = FindFProperty<FMulticastDelegateProperty>(
				AActor::StaticClass(), GET_MEMBER_NAME_CHECKED(AActor, OnActorBeginOverlap));
			if (!TestNotNull(TEXT("AActor has OnActorBeginOverlap"), Delegate))
			{
				return;
			}
			check(Delegate);
			FGraphNodeCreator<UK2Node_ActorBoundEvent> Creator(*EventGraph);
			UK2Node_ActorBoundEvent* BoundEvent = Creator.CreateNode(/*bSelectNewNode*/ false);
			BoundEvent->InitializeActorBoundEventParams(LevelScript->Actor, Delegate);
			Creator.Finalize();
			ExpectRefusal(*LevelScript->Blueprint, BlueprintDsl::ErrorCodes::LevelActorReference, *EventGraph->GetName());
		});

		It(TEXT("WriteOverLiteralRefused"), [this]()
		{
			const UE::BlueprintDsl::Private::FScopedOpenLevelOverride OpenLevel(LevelScript->World->PersistentLevel);
			BlueprintDslTest::ClearEventGraphs(*LevelScript->Blueprint);
			const TValueOrError<FGraphDslResult, FGraphDslError> Seeded = BlueprintDslTest::WriteDoc(*LevelScript->Blueprint, TEXT(
				"(event self.ReceiveBeginPlay\n"
				"\t(KismetSystemLibrary.PrintString (KismetSystemLibrary.GetDisplayName self)))\n"));
			if (!TestFalse(FString::Printf(TEXT("the seed document writes (got: %s)"),
				Seeded.HasError() ? *Seeded.GetError().FormatForModel() : TEXT("")), Seeded.HasError()))
			{
				return;
			}
			UEdGraph* EventGraph = FBlueprintEditorUtils::FindEventGraph(LevelScript->Blueprint);
			UK2Node_CallFunction* NameCall = nullptr;
			for (UEdGraphNode* Node : EventGraph ? EventGraph->Nodes : TArray<TObjectPtr<UEdGraphNode>>())
			{
				UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
				if (Call && Call->GetTargetFunction() && Call->GetTargetFunction()->GetFName() == GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, GetDisplayName))
				{
					NameCall = Call;
				}
			}
			UEdGraphPin* ObjectPin = NameCall ? NameCall->FindPin(TEXT("Object"), EGPD_Input) : nullptr;
			if (!TestNotNull(TEXT("the seed has GetDisplayName's Object pin"), ObjectPin))
			{
				return;
			}
			check(EventGraph && ObjectPin);
			FGraphNodeCreator<UK2Node_Literal> Creator(*EventGraph);
			UK2Node_Literal* Literal = Creator.CreateNode(/*bSelectNewNode*/ false);
			Literal->SetObjectRef(LevelScript->Actor);
			Creator.Finalize();
			ObjectPin->BreakAllPinLinks();
			if (!TestTrue(TEXT("the literal feeds GetDisplayName"),
				GetDefault<UEdGraphSchema_K2>()->TryCreateConnection(Literal->GetValuePin(), ObjectPin)))
			{
				return;
			}

			const TValueOrError<FGraphDslResult, FGraphDslError> Rewritten = BlueprintDslTest::WriteDoc(*LevelScript->Blueprint, LevelScriptDoc);
			const FString Message = Rewritten.HasError() ? Rewritten.GetError().FormatForModel() : FString();
			TestTrue(FString::Printf(TEXT("the write is refused with level-actor-reference (got: %s)"), *Message),
				Rewritten.HasError() && TestKit::HasErrorCode(Message, BlueprintDsl::ErrorCodes::LevelActorReference));
			TestTrue(TEXT("the literal is still in the graph"), EventGraph->Nodes.Contains(Literal));
			TestTrue(TEXT("the literal still feeds GetDisplayName"), Literal->GetValuePin()->LinkedTo.Contains(ObjectPin));
		});

		It(TEXT("CollapsedLiteralRefused"), [this]()
		{
			const UE::BlueprintDsl::Private::FScopedOpenLevelOverride OpenLevel(LevelScript->World->PersistentLevel);
			UEdGraph* EventGraph = SeedLevelScript();
			if (!EventGraph)
			{
				return;
			}
			FGraphNodeCreator<UK2Node_Composite> CompositeCreator(*EventGraph);
			UK2Node_Composite* Composite = CompositeCreator.CreateNode(/*bSelectNewNode*/ false);
			CompositeCreator.Finalize();
			if (!TestNotNull(TEXT("the composite has a collapsed graph"), Composite->BoundGraph.Get()))
			{
				return;
			}
			FGraphNodeCreator<UK2Node_Literal> Creator(*Composite->BoundGraph);
			UK2Node_Literal* Literal = Creator.CreateNode(/*bSelectNewNode*/ false);
			Literal->SetObjectRef(LevelScript->Actor);
			Creator.Finalize();
			ExpectRefusal(*LevelScript->Blueprint, BlueprintDsl::ErrorCodes::LevelActorReference, *EventGraph->GetName());
		});

		It(TEXT("CollapsedEntryLiteralRefused"), [this]()
		{
			const UE::BlueprintDsl::Private::FScopedOpenLevelOverride OpenLevel(LevelScript->World->PersistentLevel);
			UEdGraph* EventGraph = SeedLevelScript();
			if (!EventGraph)
			{
				return;
			}
			FGraphNodeCreator<UK2Node_Composite> CompositeCreator(*EventGraph);
			UK2Node_Composite* Composite = CompositeCreator.CreateNode(/*bSelectNewNode*/ false);
			CompositeCreator.Finalize();
			UEdGraph* Inner = Composite->BoundGraph;
			if (!TestNotNull(TEXT("the composite has a collapsed graph"), Inner))
			{
				return;
			}
			check(Inner);
			// The scoped entry lives inside the collapsed graph, so its reachable nodes exclude the composite.
			FGraphNodeCreator<UK2Node_CustomEvent> EventCreator(*Inner);
			UK2Node_CustomEvent* Event = EventCreator.CreateNode(/*bSelectNewNode*/ false);
			Event->CustomFunctionName = TEXT("InnerEntry");
			EventCreator.Finalize();
			FGraphNodeCreator<UK2Node_CallFunction> PrintCreator(*Inner);
			UK2Node_CallFunction* Print = PrintCreator.CreateNode(/*bSelectNewNode*/ false);
			Print->SetFromFunction(UKismetSystemLibrary::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, PrintString)));
			PrintCreator.Finalize();
			FGraphNodeCreator<UK2Node_CallFunction> NameCreator(*Inner);
			UK2Node_CallFunction* NameCall = NameCreator.CreateNode(/*bSelectNewNode*/ false);
			NameCall->SetFromFunction(UKismetSystemLibrary::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, GetDisplayName)));
			NameCreator.Finalize();
			FGraphNodeCreator<UK2Node_Literal> LiteralCreator(*Inner);
			UK2Node_Literal* Literal = LiteralCreator.CreateNode(/*bSelectNewNode*/ false);
			Literal->SetObjectRef(LevelScript->Actor);
			LiteralCreator.Finalize();
			const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
			if (!TestTrue(TEXT("the inner entry's chain reaches the literal"),
				Schema->TryCreateConnection(Event->FindPin(UEdGraphSchema_K2::PN_Then), Print->GetExecPin())
				&& Schema->TryCreateConnection(NameCall->GetReturnValuePin(), Print->FindPin(TEXT("InString")))
				&& Schema->TryCreateConnection(Literal->GetValuePin(), NameCall->FindPin(TEXT("Object")))))
			{
				return;
			}
			ExpectRefusal(*LevelScript->Blueprint, BlueprintDsl::ErrorCodes::LevelActorReference, *Inner->GetName(),
				BlueprintDslTest::EntryScope(TEXT("InnerEntry")));
		});

		It(TEXT("FunctionDeleteOverLiteralRefused"), [this]()
		{
			const UE::BlueprintDsl::Private::FScopedOpenLevelOverride OpenLevel(LevelScript->World->PersistentLevel);
			if (!SeedLevelScript())
			{
				return;
			}
			UEdGraph* Doomed = FBlueprintEditorUtils::CreateNewGraph(
				LevelScript->Blueprint, TEXT("DoomedFn"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddFunctionGraph<UClass>(LevelScript->Blueprint, Doomed, /*bIsUserCreated*/ true, nullptr);
			FGraphNodeCreator<UK2Node_Literal> Creator(*Doomed);
			UK2Node_Literal* Literal = Creator.CreateNode(/*bSelectNewNode*/ false);
			Literal->SetObjectRef(LevelScript->Actor);
			Creator.Finalize();

			// The scope names the clean event graph; function tombstones route by name regardless.
			const TValueOrError<FGraphDslResult, FGraphDslError> Deleted = BlueprintDslTest::WriteDoc(
				*LevelScript->Blueprint, TEXT("(fn DoomedFn :!delete)\n"), BlueprintDslTest::GraphScope());
			const FString Message = Deleted.HasError() ? Deleted.GetError().FormatForModel() : FString();
			TestTrue(FString::Printf(TEXT("the delete is refused with level-actor-reference (got: %s)"), *Message),
				Deleted.HasError() && TestKit::HasErrorCode(Message, BlueprintDsl::ErrorCodes::LevelActorReference));
			TestTrue(TEXT("the function graph survives"), LevelScript->Blueprint->FunctionGraphs.Contains(Doomed));
		});

		It(TEXT("NotOpen"), [this]()
		{
			ExpectRefusal(*LevelScript->Blueprint, BlueprintDsl::ErrorCodes::LevelNotOpen, TEXT("belongs to a level that isn't open in the editor"));
		});

		It(TEXT("NotLoaded"), [this]()
		{
			const FString Name = FString::Printf(TEXT("GraphDslNotLoaded_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
			const FString PackageName = FString::Printf(TEXT("/Temp/%s"), *Name);
			const FString Path = FString::Printf(TEXT("%s.%s:PersistentLevel.%s"), *PackageName, *Name, *Name);

			const TValueOrError<FGraphDslResult, FGraphDslError> Result =
				FGraphDslService::Get().Read(FBlueprintDslDomain::Get(), Path, FString(), /*bIncludePositions*/ false);
			if (TestTrue(TEXT("the read is refused"), Result.HasError()))
			{
				const FString Message = Result.GetError().FormatForModel();
				TestTrue(FString::Printf(TEXT("the refusal is asset-package-not-loaded (got: %s)"), *Message),
					TestKit::HasErrorCode(Message, UE::GraphDsl::ErrorCodes::AssetPackageNotLoaded));
				TestFalse(FString::Printf(TEXT("the refusal is not asset-load-failed (got: %s)"), *Message),
					TestKit::HasErrorCode(Message, UE::GraphDsl::ErrorCodes::AssetLoadFailed));
			}

			AddExpectedErrorPlain(TEXT("which isn't loaded"), EAutomationExpectedErrorFlags::Contains, -1);
			UE::ToolsetRegistry::FToolCallExceptionHandler Errors;
			Errors.CaptureErrorsIn([&Path]()
			{
				UBlueprintDslToolset::FindNodeReferences(Path, TEXT("print"));
			});
			TestTrue(FString::Printf(TEXT("FindNodeReferences refuses the same way (got: %s)"), *Errors.GetException()),
				Errors.GetException().Contains(FName(UE::GraphDsl::ErrorCodes::AssetPackageNotLoaded).ToString(), ESearchCase::CaseSensitive));

			TestNull(TEXT("the package is still not in memory"), FindPackage(nullptr, *PackageName));
		});

		It(TEXT("MapNotLoaded"), [this]()
		{
			const FString MapPackage = TEXT("/Engine/Maps/Entry");
			const FString MapPath = TEXT("/Engine/Maps/Entry.Entry");
			const FAssetData MapData = IAssetRegistry::GetChecked().GetAssetByObjectPath(FSoftObjectPath(MapPath));
			if (!MapData.IsValid() || MapData.AssetClassPath != UWorld::StaticClass()->GetClassPathName()
				|| FindPackage(nullptr, *MapPackage) != nullptr)
			{
				AddInfo(TEXT("No unloaded engine map is registered; skipped."));
				return;
			}
			AddExpectedErrorPlain(TEXT("which isn't loaded"), EAutomationExpectedErrorFlags::Contains, -1);
			// The package-only spelling first: LoadObject resolves it to the same map.
			for (const FString& Path : { MapPackage, MapPath })
			{
				const TValueOrError<FGraphDslResult, FGraphDslError> Result =
					FGraphDslService::Get().Read(FBlueprintDslDomain::Get(), Path, FString(), /*bIncludePositions*/ false);
				if (TestTrue(FString::Printf(TEXT("the read of %s is refused"), *Path), Result.HasError()))
				{
					const FString Message = Result.GetError().FormatForModel();
					TestTrue(FString::Printf(TEXT("the refusal of %s is asset-package-not-loaded (got: %s)"), *Path, *Message),
						TestKit::HasErrorCode(Message, UE::GraphDsl::ErrorCodes::AssetPackageNotLoaded));
				}

				UE::ToolsetRegistry::FToolCallExceptionHandler Errors;
				Errors.CaptureErrorsIn([&Path]()
				{
					UBlueprintDslToolset::FindNodeReferences(Path, TEXT("print"));
				});
				TestTrue(FString::Printf(TEXT("FindNodeReferences refuses %s the same way (got: %s)"), *Path, *Errors.GetException()),
					Errors.GetException().Contains(FName(UE::GraphDsl::ErrorCodes::AssetPackageNotLoaded).ToString(), ESearchCase::CaseSensitive));

				TestNull(FString::Printf(TEXT("the map is still not in memory after %s"), *Path), FindPackage(nullptr, *MapPackage));
			}
		});

		It(TEXT("MapPathNamesLevelBlueprint"), [this]()
		{
			const FString WorldPath = LevelScript->World->GetPathName();
			const TValueOrError<FGraphDslResult, FGraphDslError> Result =
				FGraphDslService::Get().Read(FBlueprintDslDomain::Get(), WorldPath, FString(), /*bIncludePositions*/ false);
			if (!TestTrue(TEXT("the read is refused"), Result.HasError()))
			{
				return;
			}
			const FString Message = Result.GetError().FormatForModel();
			const FString Expected = FString::Printf(TEXT("is a map; its Level Blueprint is at '%s'."), *LevelScript->Blueprint->GetPathName());
			TestTrue(FString::Printf(TEXT("the refusal is wrong-asset-class (got: %s)"), *Message),
				TestKit::HasErrorCode(Message, UE::GraphDsl::ErrorCodes::WrongAssetClass));
			TestTrue(FString::Printf(TEXT("the message names the Level Blueprint path (got: %s)"), *Message),
				Message.Contains(Expected, ESearchCase::CaseSensitive));
		});
	});

	Describe(TEXT("Graphs"), [this]()
	{
		It(TEXT("NonK2Skipped"), [this]()
		{
			UBlueprint* Blueprint = Temp.Make(TEXT("GraphDslSubclass"), TEXT("NonK2"));
			UEdGraph* EventGraph = FBlueprintEditorUtils::FindEventGraph(Blueprint);
			if (!TestNotNull(TEXT("the Blueprint has an event graph"), EventGraph))
			{
				return;
			}
			UEdGraph* NotScript = FBlueprintEditorUtils::CreateNewGraph(
				Blueprint, TEXT("NotScript"), UEdGraph::StaticClass(), UBlueprintDslNonScriptTestSchema::StaticClass());
			FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, NotScript, /*bIsUserCreated*/ true, nullptr);
			UEdGraph* ChildPage = FBlueprintEditorUtils::CreateNewGraph(
				EventGraph, TEXT("ChildPage"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			EventGraph->SubGraphs.Add(ChildPage);
			const TValueOrError<FGraphDslResult, FGraphDslError> Seeded = BlueprintDslTest::WriteDoc(*Blueprint, TEXT(
				"(event DoThing\n"
				"\t(KismetSystemLibrary.PrintString \"hello\"))\n"));
			if (!TestFalse(FString::Printf(TEXT("the seed document writes (got: %s)"),
				Seeded.HasError() ? *Seeded.GetError().FormatForModel() : TEXT("")), Seeded.HasError()))
			{
				return;
			}

			for (const FBlueprintDslGraphInfo& Info : NativeOps().GetGraphInfos(Blueprint))
			{
				TestFalse(FString::Printf(TEXT("\"%s\" is not the non-K2 graph"), *Info.Name), Info.Graph == NotScript);
				TestFalse(FString::Printf(TEXT("\"%s\" is not the child graph"), *Info.Name), Info.Graph == ChildPage);
			}
			const TValueOrError<FGraphDslResult, FGraphDslError> Whole = Read(*Blueprint);
			if (!TestFalse(FString::Printf(TEXT("the whole read succeeds (got: %s)"),
				Whole.HasError() ? *Whole.GetError().FormatForModel() : TEXT("")), Whole.HasError()))
			{
				return;
			}
			ExpectRefusal(*Blueprint, BlueprintDsl::ErrorCodes::UnsupportedGraph, TEXT("isn't a Blueprint script graph"), TEXT("NotScript"));

			const TValueOrError<FGraphDslResult, FGraphDslError> Written = BlueprintDslTest::WriteDoc(*Blueprint, Whole.GetValue().Dsl);
			TestFalse(FString::Printf(TEXT("the whole write succeeds (got: %s)"),
				Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError());
			TestTrue(TEXT("the non-K2 graph remains"), Blueprint->FunctionGraphs.Contains(NotScript));
			TestTrue(TEXT("the child graph remains"), EventGraph->SubGraphs.Contains(ChildPage));
		});
	});
}
} // namespace BlueprintDslDomainTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
