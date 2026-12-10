// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslDomain.h"

#include "Animation/WidgetAnimation.h"
#include "BlueprintActionDatabase.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/PanelWidget.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextBlock.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphNode_Comment.h"
#include "EdGraphSchema_K2.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/Engine.h"
#include "Engine/Level.h"
#include "Engine/LevelScriptBlueprint.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GraphDsl/GraphDslTestKit.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_PromotableOperator.h"
#include "K2Node_Timeline.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Internationalization/Internationalization.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "MovieScene.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "WidgetBlueprint.h"

// Real-Blueprint fixtures and builders shared by round-trip, graph-shape, and refusal specs.
namespace BlueprintDslTest
{
	constexpr EAutomationTestFlags SpecFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter | EAutomationTestFlags::CriticalPriority;

	/** Runs one case in English and restores the editor's culture after. For cases that check the
	 *  text of an engine message (compiler, schema), which the engine translates and the tools pass
	 *  through as it is, so the suites still run in other languages. */
	struct FScopedEnglishMessages
	{
		FInternationalization::FCultureStateSnapshot Saved;
		FScopedEnglishMessages()
		{
			FInternationalization::Get().BackupCultureState(Saved);
			FInternationalization::Get().SetCurrentCulture(TEXT("en"));
		}
		~FScopedEnglishMessages() { FInternationalization::Get().RestoreCultureState(Saved); }
		FScopedEnglishMessages(const FScopedEnglishMessages&) = delete;
		FScopedEnglishMessages& operator=(const FScopedEnglishMessages&) = delete;
	};

	using FRoundTrip = UE::GraphDsl::TestKit::TDialectConformance<UBlueprint>;
	using FCaseResult = UE::GraphDsl::TestKit::TCaseResult<UBlueprint>;

	// A user-defined pin on an entry or result node: a parameter or a return value.
	struct FPin
	{
		FName Name;
		FEdGraphPinType Type;
		FString Default;
	};

	// Whole-page cases scope to the event graph, which leaves out the construction script entry.
	inline FString GraphScope()
	{
		return UEdGraphSchema_K2::GN_EventGraph.ToString();
	}

	// Entry scoping isolates cases from any default event nodes created by editor settings.
	inline FString EntryScope(const TCHAR* EntryName)
	{
		return FString::Printf(TEXT("%s/%s"), *GraphScope(), EntryName);
	}

	inline TArray<UEdGraphNode*> PageNodes(UBlueprint& Blueprint)
	{
		TArray<UEdGraphNode*> Nodes;
		for (UEdGraph* Page : Blueprint.UbergraphPages)
		{
			if (Page)
			{
				Nodes.Append(Page->Nodes);
			}
		}
		return Nodes;
	}

	// The one node of TNode the case is about, or null with an error naming the class.
	template <typename TNode>
	TNode* SoleNode(FAutomationTestBase& Test, UBlueprint& Blueprint)
	{
		TArray<TNode*> Found;
		for (UEdGraphNode* Node : PageNodes(Blueprint))
		{
			if (TNode* Typed = Cast<TNode>(Node))
			{
				Found.Add(Typed);
			}
		}
		if (!Test.TestEqual(FString::Printf(TEXT("exactly one %s on the page"), *TNode::StaticClass()->GetName()),
			Found.Num(), 1))
		{
			return nullptr;
		}
		return Found[0];
	}

	// Visible pin names in declaration order, joined so failures show the complete shape.
	inline FString VisiblePinNames(const UEdGraphNode& Node, EEdGraphPinDirection Direction)
	{
		TArray<FString> Names;
		for (const UEdGraphPin* Pin : Node.Pins)
		{
			if (Pin && !Pin->bHidden && Pin->Direction == Direction)
			{
				Names.Add(Pin->PinName.ToString());
			}
		}
		return FString::Join(Names, TEXT(", "));
	}

	// The engine's name for a dynamic cast's result pin, which follows the class's display name in
	// the current language (the dialect reads it as As plus the English name).
	inline FString CastResultPinName(const UClass* TargetClass)
	{
		return UEdGraphSchema_K2::PN_CastedValuePrefix + TargetClass->GetDisplayNameText().ToString();
	}

	// Nodes calling the named function, which is how a created MakeLiteral node is identified.
	inline int32 CountCallsTo(UBlueprint& Blueprint, const TCHAR* FunctionName)
	{
		const FName Wanted(FunctionName);
		int32 Count = 0;
		for (UEdGraphNode* Node : PageNodes(Blueprint))
		{
			const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
			const UFunction* Target = Call ? Call->GetTargetFunction() : nullptr;
			Count += Target && Target->GetFName() == Wanted;
		}
		return Count;
	}

	// The note stored on the one node calling FunctionName, or an empty string.
	inline FString NoteOnCallTo(UBlueprint& Blueprint, const TCHAR* FunctionName)
	{
		const FName Wanted(FunctionName);
		for (UEdGraphNode* Node : PageNodes(Blueprint))
		{
			const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
			const UFunction* Target = Call ? Call->GetTargetFunction() : nullptr;
			if (Target && Target->GetFName() == Wanted)
			{
				return Node->NodeComment;
			}
		}
		return FString();
	}

	/** Checks that literals typed a promotable operator's operands themselves: both pins carry
	 *  Category and no MakeLiteral node was created to feed them. */
	inline void ExpectLiteralTypedOperator(FAutomationTestBase& Test, UBlueprint& Blueprint, const TCHAR* MakerFunction, FName Category)
	{
		UK2Node_PromotableOperator* Operator = SoleNode<UK2Node_PromotableOperator>(Test, Blueprint);
		if (!Operator)
		{
			return;
		}
		Test.TestEqual(FString::Printf(TEXT("no %s node carries a literal"), MakerFunction),
			CountCallsTo(Blueprint, MakerFunction), 0);
		for (const TCHAR* Operand : { TEXT("A"), TEXT("B") })
		{
			const UEdGraphPin* Pin = Operator->FindPin(FName(Operand), EGPD_Input);
			if (Test.TestNotNull(FString::Printf(TEXT("operand pin %s"), Operand), Pin))
			{
				check(Pin);
				Test.TestEqual(FString::Printf(TEXT("operand %s took the literal's type"), Operand),
					Pin->PinType.PinCategory, Category);
			}
		}
	}

	// Checks the sole promotable operator produces a real value and no conversion node feeds or reads it.
	inline void ExpectRealOperatorWithoutConversion(FAutomationTestBase& Test, UBlueprint& Blueprint)
	{
		UK2Node_PromotableOperator* Operator = SoleNode<UK2Node_PromotableOperator>(Test, Blueprint);
		const UEdGraphPin* Output = Operator ? Operator->GetReturnValuePin() : nullptr;
		Test.TestTrue(TEXT("the operator's output is real"), Output && Output->PinType.PinCategory == UEdGraphSchema_K2::PC_Real);
		Test.TestEqual(TEXT("no conversion node was created"), CountCallsTo(Blueprint, TEXT("Conv_IntToDouble")), 0);
	}

	inline FEdGraphPinType PinType(FName Category, UObject* SubCategoryObject = nullptr, FName SubCategory = NAME_None)
	{
		FEdGraphPinType Type;
		Type.PinCategory = Category;
		Type.PinSubCategory = SubCategory;
		Type.PinSubCategoryObject = SubCategoryObject;
		return Type;
	}

	inline FEdGraphPinType FloatType() { return PinType(UEdGraphSchema_K2::PC_Real, nullptr, UEdGraphSchema_K2::PC_Double); }
	inline FEdGraphPinType IntType() { return PinType(UEdGraphSchema_K2::PC_Int); }
	inline FEdGraphPinType BoolType() { return PinType(UEdGraphSchema_K2::PC_Boolean); }
	inline FEdGraphPinType StringType() { return PinType(UEdGraphSchema_K2::PC_String); }
	inline FEdGraphPinType ObjectType(UClass* Class = UObject::StaticClass()) { return PinType(UEdGraphSchema_K2::PC_Object, Class); }
	inline FEdGraphPinType StructType(UScriptStruct* Struct) { return PinType(UEdGraphSchema_K2::PC_Struct, Struct); }
	inline FEdGraphPinType VectorType() { return StructType(TBaseStructure<FVector>::Get()); }

	// The variable's own palette actions exist only after the database rebuilds this entry.
	inline void AddVariable(UBlueprint& Blueprint, const TCHAR* VariableName, const FEdGraphPinType& Type)
	{
		FBlueprintEditorUtils::AddMemberVariable(&Blueprint, FName(VariableName), Type);
		FBlueprintActionDatabase::Get().RefreshAssetActions(&Blueprint);
	}

	// Adds an int member variable, which gives a Select a typed index the document can reference.
	inline void AddChoiceVariable(UBlueprint& Blueprint)
	{
		AddVariable(Blueprint, TEXT("DslChoice"), IntType());
	}

	// Adds an enum member variable for a Select's enum or byte index.
	inline void AddReasonVariable(UBlueprint& Blueprint)
	{
		AddVariable(Blueprint, TEXT("DslReason"), PinType(UEdGraphSchema_K2::PC_Byte, StaticEnum<EEndPlayReason::Type>()));
	}

	/** Adds an object-reference member variable, or an array of them. A parent and a child component
	 *  class give a wildcard container node two operands whose types differ only by inheritance. */
	inline void AddObjectVariable(UBlueprint& Blueprint, const TCHAR* VariableName, UClass* ObjectClass, bool bAsArray)
	{
		FEdGraphPinType Type = ObjectType(ObjectClass);
		Type.ContainerType = bAsArray ? EPinContainerType::Array : EPinContainerType::None;
		AddVariable(Blueprint, VariableName, Type);
	}

	/** Adds a construction-script mesh component, whose class inherits the multicast delegates a
	 *  bound event binds. The skeleton recompile puts the component property on the class. */
	inline void AddMeshComponent(UBlueprint& Blueprint, const TCHAR* ComponentName)
	{
		USimpleConstructionScript* Scs = Blueprint.SimpleConstructionScript;
		USCS_Node* Added = Scs ? Scs->CreateNode(UStaticMeshComponent::StaticClass(), FName(ComponentName)) : nullptr;
		if (Added)
		{
			Scs->AddNode(Added);
			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(&Blueprint);
		}
	}

	/** Removes the event nodes editor settings place on a new Blueprint, so a whole-document
	 *  case reads back only what it wrote. */
	inline void ClearEventGraphs(UBlueprint& Blueprint)
	{
		for (UEdGraphNode* Node : PageNodes(Blueprint))
		{
			FBlueprintEditorUtils::RemoveNode(&Blueprint, Node, /*bDontRecompile*/ true);
		}
	}

	/** Adds a button variable under the widget tree's root, as the designer does. The compile
	 *  generates its member property and the refresh gives it a getter action. */
	inline void AddButtonWidget(UWidgetBlueprint& Blueprint, const TCHAR* WidgetName)
	{
		UButton* Button = Blueprint.WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), FName(WidgetName));
		Button->bIsVariable = true;
		CastChecked<UPanelWidget>(Blueprint.WidgetTree->RootWidget)->AddChild(Button);
		Blueprint.OnVariableAdded(Button->GetFName());
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(&Blueprint);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		FBlueprintActionDatabase::Get().RefreshAssetActions(&Blueprint);
	}

	// Adds an empty widget animation, as the designer's Animations tab does, and compiles its member property.
	inline void AddWidgetAnimation(UWidgetBlueprint& Blueprint, const TCHAR* AnimationName)
	{
		UWidgetAnimation* Animation = NewObject<UWidgetAnimation>(&Blueprint, FName(AnimationName), RF_Transactional);
		Animation->SetDisplayLabel(AnimationName);
		Animation->MovieScene = NewObject<UMovieScene>(Animation, FName(AnimationName), RF_Transactional);
		Blueprint.Animations.Add(Animation);
		Blueprint.OnVariableAdded(Animation->GetFName());
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(&Blueprint);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		FBlueprintActionDatabase::Get().RefreshAssetActions(&Blueprint);
	}

	/** Adds a text block variable and binds its Text to a new function, as the designer's Bind > Create Binding does:
	 *  a pure function graph made from the delegate's signature and a function binding that names it. */
	inline UEdGraph* AddTextBinding(UWidgetBlueprint& Blueprint, const TCHAR* WidgetName, const TCHAR* FunctionName)
	{
		UTextBlock* TextBlock = Blueprint.WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), FName(WidgetName));
		TextBlock->bIsVariable = true;
		CastChecked<UPanelWidget>(Blueprint.WidgetTree->RootWidget)->AddChild(TextBlock);
		Blueprint.OnVariableAdded(TextBlock->GetFName());
		const FDelegateProperty* TextDelegate = FindFProperty<FDelegateProperty>(UTextBlock::StaticClass(), TEXT("TextDelegate"));
		check(TextDelegate);
		UEdGraph* Function = FBlueprintEditorUtils::CreateNewGraph(
			&Blueprint, FName(FunctionName), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		FBlueprintEditorUtils::AddFunctionGraph(&Blueprint, Function, /*bIsUserCreated*/ true, TextDelegate->SignatureFunction.Get());
		// A getter binding must call a pure function, so the designer marks the new one pure.
		GetDefault<UEdGraphSchema_K2>()->AddExtraFunctionFlags(Function, FUNC_BlueprintPure);
		FDelegateEditorBinding Binding;
		Binding.ObjectName = WidgetName;
		Binding.PropertyName = TEXT("Text");
		Binding.FunctionName = Function->GetFName();
		Binding.MemberGuid = Function->GraphGuid;
		Binding.Kind = EBindingKind::Function;
		Blueprint.Bindings.Add(Binding);
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(&Blueprint);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		FBlueprintActionDatabase::Get().RefreshAssetActions(&Blueprint);
		return Function;
	}

	/** Points Binding at Function through a one-segment SourcePath, which UMG resolves ahead of the legacy
	 *  MemberGuid and FunctionName. bByGuid false leaves the segment's member guid unset, so it names the
	 *  function only by member name. */
	inline void SetSourcePathBinding(FDelegateEditorBinding& Binding, const UEdGraph& Function, bool bByGuid)
	{
		FEditorPropertyPathSegment Segment(&Function);
		if (!bByGuid)
		{
			// MemberGuid is private; a segment made from a native function has none, as this leaves it.
			const FStructProperty* GuidProperty = FindFProperty<FStructProperty>(FEditorPropertyPathSegment::StaticStruct(), TEXT("MemberGuid"));
			check(GuidProperty);
			*GuidProperty->ContainerPtrToValuePtr<FGuid>(&Segment) = FGuid();
		}
		Binding.SourcePath.Segments.Reset();
		Binding.SourcePath.Segments.Add(MoveTemp(Segment));
	}

	// A timeline node is never created from text; the case starts from an existing one.
	inline void AddTimelineNode(UBlueprint& Blueprint, const TCHAR* TimelineName)
	{
		FBlueprintEditorUtils::AddNewTimeline(&Blueprint, FName(TimelineName));
		UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(&Blueprint);
		UK2Node_Timeline* Node = NewObject<UK2Node_Timeline>(Graph);
		Node->TimelineName = FName(TimelineName);
		Graph->AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
		Node->CreateNewGuid();
		Node->PostPlacedNewNode();
		Node->AllocateDefaultPins();
	}

	/** Adds a custom event carrying Params as output pins. Text never declares an entry's
	 *  parameters; the graph does, and (params ...) describes them. */
	inline void AddCustomEvent(UBlueprint& Blueprint, const TCHAR* EventName, const TArray<FPin>& Params)
	{
		UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(&Blueprint);
		UK2Node_CustomEvent* Node = NewObject<UK2Node_CustomEvent>(Graph);
		Node->CustomFunctionName = FName(EventName);
		Graph->AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
		Node->CreateNewGuid();
		Node->PostPlacedNewNode();
		Node->AllocateDefaultPins();
		for (const FPin& Param : Params)
		{
			Node->CreateUserDefinedPin(Param.Name, Param.Type, EGPD_Output);
		}
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(&Blueprint);
	}

	// Adds a user-defined pin and, when given, the default the entry declares for it.
	inline void AddUserPin(UK2Node_EditablePinBase& Node, const FPin& Pin, EEdGraphPinDirection Direction)
	{
		UEdGraphPin* Created = Node.CreateUserDefinedPin(Pin.Name, Pin.Type, Direction);
		if (Created && !Pin.Default.IsEmpty())
		{
			Created->DefaultValue = Pin.Default;
			Node.UserDefinedPins.Last()->PinDefaultValue = Pin.Default;
		}
	}

	/** Adds and compiles a categorized function with Params (entry outputs) and Returns (result
	 *  inputs), giving it an owner-neutral Category|Name palette id while making it available to
	 *  self-head skeleton lookup. */
	inline void AddOwnFunction(UBlueprint& Blueprint, const TCHAR* FunctionName, const TCHAR* Category,
		const TArray<FPin>& Params = {}, const TArray<FPin>& Returns = {})
	{
		UEdGraph* Fn = FBlueprintEditorUtils::CreateNewGraph(
			&Blueprint, FName(FunctionName), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		FBlueprintEditorUtils::AddFunctionGraph<UClass>(&Blueprint, Fn, /*bIsUserCreated*/ true, nullptr);
		for (UEdGraphNode* Node : Fn->Nodes)
		{
			UK2Node_FunctionEntry* Entry = Cast<UK2Node_FunctionEntry>(Node);
			if (!Entry)
			{
				continue;
			}
			Entry->MetaData.Category = FText::FromString(Category);
			for (const FPin& Param : Params)
			{
				AddUserPin(*Entry, Param, EGPD_Output);
			}
			if (!Returns.IsEmpty())
			{
				UK2Node_FunctionResult* Result = FBlueprintEditorUtils::FindOrCreateFunctionResultNode(Entry);
				for (const FPin& Return : Returns)
				{
					AddUserPin(*Result, Return, EGPD_Input);
				}
			}
			break;
		}
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		FBlueprintActionDatabase::Get().RefreshAssetActions(&Blueprint);
	}

	/** Adds an impure own function with two vector outputs. The engine's bounds getters are pure
	 *  on K2, so this is the multi-output statement the documents bind. */
	inline void AddBoundsFunction(UBlueprint& Blueprint)
	{
		AddOwnFunction(Blueprint, TEXT("DslBounds"), TEXT("Test"), {},
			{ { TEXT("Origin"), VectorType() }, { TEXT("BoxExtent"), VectorType() } });
	}

	inline UEdGraph* FindFunctionGraph(UBlueprint& Blueprint, const TCHAR* Name)
	{
		const TObjectPtr<UEdGraph>* Found = Blueprint.FunctionGraphs.FindByPredicate(
			[Name](const TObjectPtr<UEdGraph>& Graph) { return Graph && Graph->GetFName() == FName(Name); });
		return Found ? Found->Get() : nullptr;
	}

	// Adds and compiles an event dispatcher.
	inline void AddOwnDispatcher(UBlueprint& Blueprint, const TCHAR* DispatcherName)
	{
		// The member variable generates the delegate property resolved from the skeleton.
		FBlueprintEditorUtils::AddMemberVariable(&Blueprint, FName(DispatcherName), PinType(UEdGraphSchema_K2::PC_MCDelegate));
		UEdGraph* SigGraph = FBlueprintEditorUtils::CreateNewGraph(
			&Blueprint, FName(DispatcherName), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		SigGraph->bEditable = false;
		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
		Schema->CreateDefaultNodesForGraph(*SigGraph);
		Schema->CreateFunctionGraphTerminators(*SigGraph, static_cast<UClass*>(nullptr));
		Schema->AddExtraFunctionFlags(SigGraph, FUNC_BlueprintCallable | FUNC_BlueprintEvent | FUNC_Public);
		Schema->MarkFunctionEntryAsEditable(SigGraph, true);
		Blueprint.DelegateSignatureGraphs.Add(SigGraph);
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(&Blueprint);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		FBlueprintActionDatabase::Get().RefreshAssetActions(&Blueprint);
	}

	/** Non-transient Blueprint fixtures with the generated class and registered actions the
	 *  domain requires, released together after each case. */
	struct FBlueprintFixtures
	{
		TArray<TWeakObjectPtr<UBlueprint>> Fixtures;

		UBlueprint* Make(UPackage* Package, const TCHAR* AssetName, UClass* ParentClass = AActor::StaticClass(),
			UClass* BlueprintClass = UBlueprint::StaticClass(), UClass* GeneratedClass = UBlueprintGeneratedClass::StaticClass(),
			EBlueprintType Type = BPTYPE_Normal)
		{
			Package->ClearFlags(RF_Transient);
			// Use a fresh name because the spec may run repeatedly in one editor session.
			const FName Unique = MakeUniqueObjectName(Package, BlueprintClass, FName(AssetName));
			UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(
				ParentClass, Package, Unique, Type, BlueprintClass, GeneratedClass);
			Fixtures.Add(Blueprint);
			return Blueprint;
		}

		/** A Widget Blueprint, or a subclass such as an Editor Utility Widget Blueprint, with the
		 *  canvas root the widget factory gives a new one. */
		UWidgetBlueprint* MakeWidget(UPackage* Package, const TCHAR* AssetName, UClass* ParentClass = UUserWidget::StaticClass(),
			UClass* BlueprintClass = UWidgetBlueprint::StaticClass())
		{
			UWidgetBlueprint* Blueprint = CastChecked<UWidgetBlueprint>(
				Make(Package, AssetName, ParentClass, BlueprintClass, UWidgetBlueprintGeneratedClass::StaticClass()));
			UCanvasPanel* Root = Blueprint->WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("CanvasPanel_0"));
			Blueprint->WidgetTree->RootWidget = Root;
			Blueprint->OnVariableAdded(Root->GetFName());
			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
			return Blueprint;
		}

		/** An action-database entry left behind outlives its Blueprint, and the next palette
		 *  query would walk the spawners of a dead one. */
		void Release()
		{
			for (const TWeakObjectPtr<UBlueprint>& Weak : Fixtures)
			{
				UBlueprint* Blueprint = Weak.Get();
				if (!Blueprint)
				{
					continue;
				}
				FBlueprintActionDatabase::Get().ClearAssetActions(Blueprint);
				if (UPackage* Package = Blueprint->GetOutermost())
				{
					// Restored so nothing downstream considers this package for saving.
					Package->SetDirtyFlag(false);
					Package->SetFlags(RF_Transient);
				}
				// CreateBlueprint applies RF_Standalone; clear it so the fixture can be collected.
				Blueprint->ClearFlags(RF_Standalone);
			}
			Fixtures.Reset();
		}
	};

	// Temporary Blueprint assets a spec makes per case and releases together in AfterEach.
	struct FTempBlueprints
	{
		FBlueprintFixtures Fixtures;
		TArray<TUniquePtr<UE::GraphDsl::TestKit::TGraphDslAssetFixture<UBlueprint>>> Assets;

		// A Blueprint as the editor creates it, with the disabled placeholder events it places in the event graph.
		UBlueprint* MakeWithDefaultEvents(const TCHAR* Prefix, const TCHAR* Name, UClass* ParentClass = AActor::StaticClass())
		{
			Assets.Add(MakeUnique<UE::GraphDsl::TestKit::TGraphDslAssetFixture<UBlueprint>>(
				*FString::Printf(TEXT("/Temp/%s_%s"), Prefix, Name), Name,
				[this, ParentClass](UPackage* Package, const TCHAR* AssetName) { return Fixtures.Make(Package, AssetName, ParentClass); }));
			return Assets.Last()->Asset;
		}

		UBlueprint* Make(const TCHAR* Prefix, const TCHAR* Name)
		{
			UBlueprint* Blueprint = MakeWithDefaultEvents(Prefix, Name);
			ClearEventGraphs(*Blueprint);
			return Blueprint;
		}

		void Release()
		{
			Assets.Reset();
			Fixtures.Release();
		}
	};

	/** A level Blueprint in its own editor world, with one spawned actor. The world is not the
	 *  editor's, so a case opens its level with UE::BlueprintDsl::Private::FScopedOpenLevelOverride. */
	struct FLevelScriptFixture
	{
		UWorld* World = nullptr;
		ULevelScriptBlueprint* Blueprint = nullptr;
		AActor* Actor = nullptr;

		FLevelScriptFixture()
		{
			// Use a fresh name because the spec may run repeatedly in one editor session.
			const FString PackageName = MakeUniqueObjectName(nullptr, UPackage::StaticClass(), FName(TEXT("/Temp/GraphDslLevelScript"))).ToString();
			UPackage* Package = CreatePackage(*PackageName);
			World = UWorld::CreateWorld(EWorldType::Editor, /*bInformEngineOfWorld*/ false, FName(FPackageName::GetShortName(PackageName)), Package);
			// Registered with the engine as an opened map's world is; without a context, DestroyActor logs "World has no context!".
			GEngine->CreateNewWorldContext(EWorldType::Editor).SetCurrentWorld(World);
			Blueprint = World->PersistentLevel->GetLevelScriptBlueprint(/*bDontCreate*/ false);
			Actor = World->SpawnActor<AActor>();
		}

		~FLevelScriptFixture()
		{
			// Creating the level Blueprint registered actions for the world as well as for the Blueprint.
			FBlueprintActionDatabase::Get().ClearAssetActions(Blueprint);
			FBlueprintActionDatabase::Get().ClearAssetActions(World);
			UPackage* Package = World->GetPackage();
			// Restored so nothing downstream considers this package for saving.
			Package->SetDirtyFlag(false);
			Package->SetFlags(RF_Transient);
			// The undo buffer records the level and its Blueprint's graphs, which would keep the world reachable.
			GEditor->ResetTransaction(INVTEXT("Graph DSL level script test teardown"));
			World->DestroyWorld(/*bInformEngineOfWorld*/ false);
			GEngine->DestroyWorldContext(World);
		}

		FLevelScriptFixture(const FLevelScriptFixture&) = delete;
		FLevelScriptFixture& operator=(const FLevelScriptFixture&) = delete;
	};

	// Writes Doc through the service, the path every tool write takes.
	inline TValueOrError<UE::GraphDsl::FGraphDslResult, UE::GraphDsl::FGraphDslError> WriteDoc(
		UBlueprint& Blueprint, const FString& Doc, const FString& Scope = FString())
	{
		return UE::GraphDsl::FGraphDslService::Get().Write(
			UE::GraphDsl::BlueprintDsl::FBlueprintDslDomain::Get(), Blueprint.GetPathName(), Doc, Scope);
	}

	// The page's statement and expression nodes; comment boxes are geometry, not nodes.
	inline TArray<UEdGraphNode*> Nodes(UBlueprint& Blueprint)
	{
		return PageNodes(Blueprint).FilterByPredicate([](UEdGraphNode* Node) { return !Node->IsA<UEdGraphNode_Comment>(); });
	}

	inline TArray<FString> NodePaths(UBlueprint& Blueprint)
	{
		TArray<FString> Paths;
		for (UEdGraphNode* Node : Nodes(Blueprint))
		{
			Paths.Add(Node->GetPathName());
		}
		Paths.Sort();
		return Paths;
	}

	inline TArray<UEdGraphNode_Comment*> Boxes(UBlueprint& Blueprint)
	{
		TArray<UEdGraphNode_Comment*> Out;
		for (UEdGraphNode* Node : PageNodes(Blueprint))
		{
			if (UEdGraphNode_Comment* Box = Cast<UEdGraphNode_Comment>(Node))
			{
				Out.Add(Box);
			}
		}
		return Out;
	}

	// The PrintString statement whose text is Marker.
	inline UEdGraphNode* PrintOf(UBlueprint& Blueprint, const TCHAR* Marker)
	{
		for (UEdGraphNode* Node : Nodes(Blueprint))
		{
			const UEdGraphPin* Pin = Node->FindPin(FName(TEXT("InString")), EGPD_Input);
			if (Pin && Pin->DefaultValue == Marker)
			{
				return Node;
			}
		}
		return nullptr;
	}

	inline UEdGraphNode* EventOf(UBlueprint& Blueprint, const TCHAR* Name)
	{
		for (UEdGraphNode* Node : Nodes(Blueprint))
		{
			UK2Node_CustomEvent* Event = Cast<UK2Node_CustomEvent>(Node);
			if (Event && Event->CustomFunctionName == FName(Name))
			{
				return Event;
			}
		}
		return nullptr;
	}

	inline int32 NotesReading(UBlueprint& Blueprint, const TCHAR* Text)
	{
		return Nodes(Blueprint).FilterByPredicate([Text](UEdGraphNode* Node) { return Node->NodeComment == Text; }).Num();
	}

	inline FIntPoint PosOf(const UEdGraphNode* Node)
	{
		return FIntPoint(Node->NodePosX, Node->NodePosY);
	}

	// Every node position, ordered so twin graphs compare regardless of node order.
	inline TArray<FIntPoint> Positions(UBlueprint& Blueprint)
	{
		TArray<FIntPoint> Out;
		for (UEdGraphNode* Node : Nodes(Blueprint))
		{
			Out.Add(PosOf(Node));
		}
		Out.Sort([](const FIntPoint& L, const FIntPoint& R) { return L.X != R.X ? L.X < R.X : L.Y < R.Y; });
		return Out;
	}

	// A round-trip registration over the Blueprint domain with the shared fixture factory.
	inline FRoundTrip MakeRoundTrip(FBlueprintFixtures& Fixtures)
	{
		FRoundTrip RoundTrip;
		RoundTrip.Domain = &UE::GraphDsl::BlueprintDsl::FBlueprintDslDomain::Get();
		// Every write compiles the Blueprint, which broadcasts OnCompiled and moves the counter.
		RoundTrip.bExpectChangeCounter = true;
		RoundTrip.AssetName = TEXT("RoundTripBP");
		RoundTrip.FixtureFactory = [&Fixtures](UPackage* Package, const TCHAR* AssetName)
		{
			return Fixtures.Make(Package, AssetName);
		};
		return RoundTrip;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
