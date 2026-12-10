// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslDomain.h"
#include "BlueprintDslErrorCodes.h"
#include "BlueprintDslSupport.h"
#include "BlueprintDslTestFixture.h"
#include "BlueprintDslToolset.h"

#include "BlueprintActionDatabase.h"
#include "BlueprintNodeSpawner.h"
#include "Components/Button.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "GraphDsl/GraphDslErrorCodes.h"
#include "GraphDsl/GraphDslService.h"
#include "GraphDsl/GraphDslTestKit.h"
#include "K2Node_CallFunction.h"
#include "K2Node_ComponentBoundEvent.h"
#include "K2Node_FunctionEntry.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "UObject/EnumProperty.h"
#include "UObject/ObjectKey.h"
#include "UObject/TopLevelAssetPath.h"
#include "WidgetBlueprint.h"
#include "WidgetGraphSchema.h"

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslWidgetTestScope
{

using namespace UE::GraphDsl;
using namespace UE::GraphDsl::BlueprintDsl;

// Widget and Editor Utility Widget Blueprints: their script graphs are served, their designer data is refused.
BEGIN_DEFINE_SPEC(FBlueprintDslWidgetSpec, "GraphDsl.Blueprint.Widget", BlueprintDslTest::SpecFlags)
	BlueprintDslTest::FTempBlueprints Temp;

	UWidgetBlueprint* MakeWidget(const TCHAR* Name, UClass* ParentClass = UUserWidget::StaticClass(),
		UClass* BlueprintClass = UWidgetBlueprint::StaticClass())
	{
		Temp.Assets.Add(MakeUnique<TestKit::TGraphDslAssetFixture<UBlueprint>>(
			*FString::Printf(TEXT("/Temp/GraphDslWidget_%s"), Name), Name,
			[this, ParentClass, BlueprintClass](UPackage* Package, const TCHAR* AssetName)
			{
				return Temp.Fixtures.MakeWidget(Package, AssetName, ParentClass, BlueprintClass);
			}));
		UWidgetBlueprint* Blueprint = CastChecked<UWidgetBlueprint>(Temp.Assets.Last()->Asset);
		BlueprintDslTest::ClearEventGraphs(*Blueprint);
		return Blueprint;
	}

	/** An Editor Utility Widget Blueprint, whose class shows library calls' world context pins,
	 *  or null with a note when Blutility is not loaded. */
	UWidgetBlueprint* MakeEditorUtilityWidget(const TCHAR* Name)
	{
		UClass* BlueprintClass = FindClass(TEXT("/Script/Blutility"), TEXT("EditorUtilityWidgetBlueprint"));
		UClass* ParentClass = FindClass(TEXT("/Script/Blutility"), TEXT("EditorUtilityWidget"));
		if (!BlueprintClass || !ParentClass)
		{
			AddInfo(TEXT("Blutility is not loaded; skipped."));
			return nullptr;
		}
		return MakeWidget(Name, ParentClass, BlueprintClass);
	}

	UBlueprint* MakeOfClass(const TCHAR* Name, UClass* ParentClass, UClass* BlueprintClass)
	{
		Temp.Assets.Add(MakeUnique<TestKit::TGraphDslAssetFixture<UBlueprint>>(
			*FString::Printf(TEXT("/Temp/GraphDslWidget_%s"), Name), Name,
			[this, ParentClass, BlueprintClass](UPackage* Package, const TCHAR* AssetName)
			{
				return Temp.Fixtures.Make(Package, AssetName, ParentClass, BlueprintClass);
			}));
		UBlueprint* Blueprint = Temp.Assets.Last()->Asset;
		BlueprintDslTest::ClearEventGraphs(*Blueprint);
		return Blueprint;
	}

	static UClass* FindClass(const TCHAR* PackageName, const TCHAR* ClassName)
	{
		return FindObject<UClass>(FTopLevelAssetPath(PackageName, ClassName));
	}

	TValueOrError<FGraphDslResult, FGraphDslError> Read(UBlueprint& Blueprint, const FString& Scope = FString())
	{
		return FGraphDslService::Get().Read(FBlueprintDslDomain::Get(), Blueprint.GetPathName(), Scope, /*bIncludePositions*/ false);
	}

	// Reads the whole Blueprint, or an empty string with a test error.
	FString ReadOk(UBlueprint& Blueprint)
	{
		const TValueOrError<FGraphDslResult, FGraphDslError> Result = Read(Blueprint);
		if (!TestFalse(FString::Printf(TEXT("the read succeeds (got: %s)"),
			Result.HasError() ? *Result.GetError().FormatForModel() : TEXT("")), Result.HasError()))
		{
			return FString();
		}
		return Result.GetValue().Dsl;
	}

	void ExpectError(const FString& What, const TValueOrError<FGraphDslResult, FGraphDslError>& Result, FName ErrorCode, const TCHAR* MessagePart)
	{
		if (!TestTrue(FString::Printf(TEXT("%s is refused"), *What), Result.HasError()))
		{
			return;
		}
		const FString Message = Result.GetError().FormatForModel();
		TestTrue(FString::Printf(TEXT("%s: the refusal is %s (got: %s)"), *What, *ErrorCode.ToString(), *Message),
			TestKit::HasErrorCode(Message, ErrorCode));
		TestTrue(FString::Printf(TEXT("%s: the message says \"%s\" (got: %s)"), *What, MessagePart, *Message),
			Message.Contains(MessagePart, ESearchCase::CaseSensitive));
	}

	void ExpectScopeRefused(UBlueprint& Blueprint, const FString& Scope, FName ErrorCode, const TCHAR* MessagePart)
	{
		ExpectError(FString::Printf(TEXT("the read of scope \"%s\""), *Scope), Read(Blueprint, Scope), ErrorCode, MessagePart);
	}

	// Writes Doc, then checks that Read, Write of that text, Read gives the same text.
	void ExpectRoundTrip(UBlueprint& Blueprint, const FString& Doc, const TArray<const TCHAR*>& ExpectedParts)
	{
		const TValueOrError<FGraphDslResult, FGraphDslError> Seeded = BlueprintDslTest::WriteDoc(Blueprint, Doc);
		if (!TestFalse(FString::Printf(TEXT("the document writes (got: %s)"),
			Seeded.HasError() ? *Seeded.GetError().FormatForModel() : TEXT("")), Seeded.HasError()))
		{
			return;
		}
		const FString FirstText = ReadOk(Blueprint);
		if (FirstText.IsEmpty())
		{
			return;
		}
		for (const TCHAR* Part : ExpectedParts)
		{
			TestTrue(FString::Printf(TEXT("the read holds %s (got: %s)"), Part, *FirstText),
				FirstText.Contains(Part, ESearchCase::CaseSensitive));
		}
		const TValueOrError<FGraphDslResult, FGraphDslError> Rewritten = BlueprintDslTest::WriteDoc(Blueprint, FirstText);
		if (!TestFalse(FString::Printf(TEXT("the read text writes back (got: %s)"),
			Rewritten.HasError() ? *Rewritten.GetError().FormatForModel() : TEXT("")), Rewritten.HasError()))
		{
			return;
		}
		TestEqual(TEXT("the text survives the round trip"), ReadOk(Blueprint), FirstText);
	}

	// The palette actions UMG registers for the animations of Blueprint: a Started and a Finished event for each.
	static TArray<UBlueprintNodeSpawner*> AnimationEventSpawners(const UWidgetBlueprint& Blueprint)
	{
		TArray<UBlueprintNodeSpawner*> Spawners;
		if (const FBlueprintActionDatabase::FActionList* Actions = FBlueprintActionDatabase::Get().GetAllActions().Find(FObjectKey(&Blueprint)))
		{
			for (UBlueprintNodeSpawner* Spawner : *Actions)
			{
				if (Spawner && Spawner->NodeClass && Spawner->NodeClass->GetName() == TEXT("K2Node_WidgetAnimationEvent"))
				{
					Spawners.Add(Spawner);
				}
			}
		}
		return Spawners;
	}

	// The action of AnimationEventSpawners that makes Action ("Started" or "Finished"), or null.
	static UBlueprintNodeSpawner* AnimationEventSpawner(const UWidgetBlueprint& Blueprint, const TCHAR* Action)
	{
		for (UBlueprintNodeSpawner* Spawner : AnimationEventSpawners(Blueprint))
		{
			const UEdGraphNode* Template = Spawner->GetTemplateNode();
			const FEnumProperty* ActionProperty = Template ? FindFProperty<FEnumProperty>(Template->GetClass(), TEXT("Action")) : nullptr;
			if (ActionProperty)
			{
				const int64 Value = ActionProperty->GetUnderlyingProperty()->GetSignedIntPropertyValue(ActionProperty->ContainerPtrToValuePtr<void>(Template));
				if (ActionProperty->GetEnum()->GetNameStringByValue(Value) == Action)
				{
					return Spawner;
				}
			}
		}
		return nullptr;
	}

	// Wires a PrintString of Text after Event's exec output, as the editor would.
	void AddPrintAfter(UEdGraphNode& Event, const TCHAR* Text)
	{
		UEdGraph* Graph = Event.GetGraph();
		UK2Node_CallFunction* Print = NewObject<UK2Node_CallFunction>(Graph);
		Print->FunctionReference.SetExternalMember(GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, PrintString), UKismetSystemLibrary::StaticClass());
		Graph->AddNode(Print, /*bFromUI*/ false, /*bSelectNewNode*/ false);
		Print->CreateNewGuid();
		Print->PostPlacedNewNode();
		Print->AllocateDefaultPins();
		Print->NodePosX = Event.NodePosX + 300;
		Print->NodePosY = Event.NodePosY;
		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
		TestTrue(TEXT("the print wires after the event"),
			Schema->TryCreateConnection(Event.FindPinChecked(UEdGraphSchema_K2::PN_Then), Print->GetExecPin()));
		Schema->TrySetDefaultValue(*Print->FindPinChecked(TEXT("InString"), EGPD_Input), Text);
	}

	static constexpr const TCHAR* PrintDoc = TEXT(
		"(event Probe\n"
		"\t(KismetSystemLibrary.PrintString \"hello\"))\n");

	// Writes Doc whole, or adds a test error and returns false.
	bool WriteOk(UBlueprint& Blueprint, const FString& Doc, const TCHAR* What)
	{
		const TValueOrError<FGraphDslResult, FGraphDslError> Written = BlueprintDslTest::WriteDoc(Blueprint, Doc);
		return TestFalse(FString::Printf(TEXT("%s writes (got: %s)"), What,
			Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError());
	}

	// The widget animation event nodes of Blueprint's pages, in no particular order.
	static TArray<UEdGraphNode*> AnimationEvents(UBlueprint& Blueprint)
	{
		return BlueprintDslTest::Nodes(Blueprint).FilterByPredicate([](const UEdGraphNode* Node)
		{
			return Node->GetClass()->GetName() == TEXT("K2Node_WidgetAnimationEvent");
		});
	}

	// An animation event form with the given label spelling whose body prints Text.
	static FString StartedEventDoc(const TCHAR* Label, const TCHAR* Text)
	{
		return FString::Printf(TEXT("(event `%s`\n\t(KismetSystemLibrary.PrintString \"%s\"))\n"), Label, Text);
	}
END_DEFINE_SPEC(FBlueprintDslWidgetSpec)

void FBlueprintDslWidgetSpec::Define()
{
	AfterEach([this]()
	{
		Temp.Release();
	});

	It(TEXT("RoundTripWidget"), [this]()
	{
		UWidgetBlueprint* Blueprint = MakeWidget(TEXT("RoundTrip"));
		TestTrue(TEXT("the toolset serves the class"), UE::BlueprintDsl::IsServedBlueprintClass(Blueprint->GetClass()));
		// A function made in the Widget Blueprint editor gets the widget schema, not exactly K2.
		UEdGraph* Function = FBlueprintEditorUtils::CreateNewGraph(
			Blueprint, TEXT("DslWidgetFn"), UEdGraph::StaticClass(), UWidgetGraphSchema::StaticClass());
		FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Function, /*bIsUserCreated*/ true, nullptr);
		ExpectRoundTrip(*Blueprint, FString(PrintDoc) + TEXT(
			"(fn DslWidgetFn\n"
			"\t(KismetSystemLibrary.PrintString \"in function\"))\n"),
			{ TEXT("`KismetSystemLibrary.PrintString`"), TEXT("(fn `DslWidgetFn`") });
	});

	It(TEXT("RoundTripEditorUtilityWidget"), [this]()
	{
		if (!FindClass(TEXT("/Script/EditorScriptingUtilities"), TEXT("EditorAssetLibrary")))
		{
			AddInfo(TEXT("EditorScriptingUtilities is not loaded; skipped."));
			return;
		}
		UWidgetBlueprint* Blueprint = MakeEditorUtilityWidget(TEXT("EditorUtilityWidget"));
		if (!Blueprint)
		{
			return;
		}
		TestTrue(TEXT("the toolset serves the class"), UE::BlueprintDsl::IsServedBlueprintClass(Blueprint->GetClass()));
		/** An editor-only library call, which only an editor-only Blueprint can make. The widget class
		 *  shows the world context pin, which leads PrintString's inputs and still takes no positional argument. */
		ExpectRoundTrip(*Blueprint, TEXT(
			"(event Probe\n"
			"\t(KismetSystemLibrary.PrintString \"hello\")\n"
			"\t(EditorAssetLibrary.DoesAssetExist \"/Engine/BasicShapes/Cube\"))\n"),
			{ TEXT("`KismetSystemLibrary.PrintString` \"hello\")"), TEXT("EditorAssetLibrary.DoesAssetExist") });
	});

	It(TEXT("EuwPositionalCallReadsBack"), [this]()
	{
		UWidgetBlueprint* Blueprint = MakeEditorUtilityWidget(TEXT("EuwPositionalCall"));
		if (!Blueprint)
		{
			return;
		}
		// Built as the editor builds it, so the read sees the world context pin the class shows.
		UEdGraph* Function = FBlueprintEditorUtils::CreateNewGraph(
			Blueprint, TEXT("DslEuwFn"), UEdGraph::StaticClass(), UWidgetGraphSchema::StaticClass());
		FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Function, /*bIsUserCreated*/ true, nullptr);
		UK2Node_FunctionEntry* Entry = nullptr;
		for (UEdGraphNode* Node : Function->Nodes)
		{
			Entry = Entry ? Entry : Cast<UK2Node_FunctionEntry>(Node);
		}
		UK2Node_CallFunction* Print = NewObject<UK2Node_CallFunction>(Function);
		Print->FunctionReference.SetExternalMember(GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, PrintString), UKismetSystemLibrary::StaticClass());
		Function->AddNode(Print, /*bFromUI*/ false, /*bSelectNewNode*/ false);
		Print->CreateNewGuid();
		Print->PostPlacedNewNode();
		Print->AllocateDefaultPins();
		const UEdGraphPin* ContextPin = Print->FindPin(TEXT("WorldContextObject"), EGPD_Input);
		if (!TestTrue(TEXT("the class shows PrintString's world context pin"), ContextPin && !ContextPin->bHidden)
			|| !TestNotNull(TEXT("the function has an entry"), Entry))
		{
			return;
		}
		check(Entry);
		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
		Schema->TryCreateConnection(Entry->FindPinChecked(UEdGraphSchema_K2::PN_Then), Print->GetExecPin());
		Schema->TrySetDefaultValue(*Print->FindPinChecked(TEXT("InString"), EGPD_Input), TEXT("hello"));
		FKismetEditorUtilities::CompileBlueprint(Blueprint);

		const FString FirstText = ReadOk(*Blueprint);
		TestTrue(FString::Printf(TEXT("the call reads positionally (got: %s)"), *FirstText),
			FirstText.Contains(TEXT("`KismetSystemLibrary.PrintString` \"hello\")"), ESearchCase::CaseSensitive));
		TestFalse(FString::Printf(TEXT("the read gives the world context no value (got: %s)"), *FirstText),
			FirstText.Contains(TEXT("WorldContextObject"), ESearchCase::CaseSensitive));

		auto FunctionNodePaths = [Function]()
		{
			TArray<FString> Paths;
			for (const UEdGraphNode* Node : Function->Nodes)
			{
				Paths.Add(Node->GetPathName());
			}
			Paths.Sort();
			return Paths;
		};
		const TArray<FString> PathsBefore = FunctionNodePaths();
		const TValueOrError<FGraphDslResult, FGraphDslError> Rewritten = BlueprintDslTest::WriteDoc(*Blueprint, FirstText);
		if (!TestFalse(FString::Printf(TEXT("the read text writes back (got: %s)"),
			Rewritten.HasError() ? *Rewritten.GetError().FormatForModel() : TEXT("")), Rewritten.HasError()))
		{
			return;
		}
		TestEqual(TEXT("the write back keeps the function's nodes"), FunctionNodePaths(), PathsBefore);
		TestEqual(TEXT("the print keeps its text"), Print->FindPinChecked(TEXT("InString"), EGPD_Input)->DefaultValue, FString(TEXT("hello")));
		const UEdGraphPin* ContextAfter = Print->FindPin(TEXT("WorldContextObject"), EGPD_Input);
		TestTrue(TEXT("the world context stays unwired and empty"),
			ContextAfter && ContextAfter->LinkedTo.IsEmpty() && ContextAfter->DefaultObject == nullptr && ContextAfter->DefaultValue.IsEmpty());
		TestEqual(TEXT("the text survives the round trip"), ReadOk(*Blueprint), FirstText);
	});

	It(TEXT("WidgetMemberGetter"), [this]()
	{
		UWidgetBlueprint* Blueprint = MakeWidget(TEXT("MemberGetter"));
		BlueprintDslTest::AddButtonWidget(*Blueprint, TEXT("Button_0"));
		BlueprintDslTest::AddWidgetAnimation(*Blueprint, TEXT("FadeIn"));
		ExpectRoundTrip(*Blueprint, TEXT(
			"(event Probe\n"
			"\t(KismetSystemLibrary.PrintString (KismetSystemLibrary.GetDisplayName (self.Button_0)))\n"
			"\t(self.PlayAnimation (self.FadeIn)))\n"),
			{ TEXT("(`self.Button_0`)"), TEXT("(`self.FadeIn`)") });
	});

	It(TEXT("BoundEventWritesBack"), [this]()
	{
		// As the designer's event buttons bind a widget: a bound event on the widget's member property.
		UWidgetBlueprint* Blueprint = MakeWidget(TEXT("BoundEvent"));
		BlueprintDslTest::AddButtonWidget(*Blueprint, TEXT("Button_0"));
		FObjectProperty* ButtonProperty = FindFProperty<FObjectProperty>(Blueprint->SkeletonGeneratedClass, TEXT("Button_0"));
		if (!TestNotNull(TEXT("the button has a member property"), ButtonProperty))
		{
			return;
		}
		FKismetEditorUtilities::CreateNewBoundEventForClass(UButton::StaticClass(), TEXT("OnClicked"), Blueprint, ButtonProperty, /*bShouldJumpToNode*/ false);
		const FString EditorText = ReadOk(*Blueprint);
		TestTrue(FString::Printf(TEXT("the editor's bound event reads (got: %s)"), *EditorText),
			EditorText.Contains(TEXT("`self.Button_0.OnClicked`"), ESearchCase::CaseSensitive));
		if (EditorText.IsEmpty())
		{
			return;
		}

		// The text read from it writes into a fresh Widget Blueprint, which makes the bound event itself.
		UWidgetBlueprint* Fresh = MakeWidget(TEXT("BoundEventFresh"));
		BlueprintDslTest::AddButtonWidget(*Fresh, TEXT("Button_0"));
		ExpectRoundTrip(*Fresh, EditorText + TEXT(
			"(event self.Button_0.OnHovered\n"
			"\t(KismetSystemLibrary.PrintString \"hovered\"))\n"),
			{ TEXT("`self.Button_0.OnClicked`"), TEXT("`self.Button_0.OnHovered`") });
		TArray<UK2Node_ComponentBoundEvent*> Bound;
		FBlueprintEditorUtils::GetAllNodesOfClass(Fresh, Bound);
		TestEqual(TEXT("the writes made two bound events"), Bound.Num(), 2);
		for (const UK2Node_ComponentBoundEvent* Node : Bound)
		{
			TestEqual(TEXT("each bound to the button"), Node->ComponentPropertyName, FName(TEXT("Button_0")));
		}
	});

	It(TEXT("AnimationEventsRoundTrip"), [this]()
	{
		UWidgetBlueprint* Blueprint = MakeWidget(TEXT("AnimationEvents"));
		BlueprintDslTest::AddWidgetAnimation(*Blueprint, TEXT("FadeIn"));
		// As the palette makes them: the Started and Finished actions UMG registers for each animation of the Blueprint.
		UEdGraph* EventGraph = FBlueprintEditorUtils::FindEventGraph(Blueprint);
		const TArray<UBlueprintNodeSpawner*> Spawners = AnimationEventSpawners(*Blueprint);
		if (!TestEqual(TEXT("the palette offers both events of the animation"), Spawners.Num(), 2))
		{
			return;
		}
		// The class outlives the spawners, which a later compile's action refresh replaces.
		const UClass* EventClass = Spawners[0]->NodeClass;
		for (int32 Index = 0; Index < Spawners.Num(); ++Index)
		{
			UEdGraphNode* Event = Spawners[Index]->Invoke(EventGraph, IBlueprintNodeBinder::FBindingSet(), FVector2D(0.0, 300.0 * Index));
			TestNotNull(TEXT("the palette action makes its event"), Event);
		}
		FKismetEditorUtilities::CompileBlueprint(Blueprint);

		const FString EditorText = ReadOk(*Blueprint);
		for (const TCHAR* Label : { TEXT("`WidgetAnimation|FadeIn|Started`"), TEXT("`WidgetAnimation|FadeIn|Finished`") })
		{
			TestTrue(FString::Printf(TEXT("the read holds %s (got: %s)"), Label, *EditorText), EditorText.Contains(Label, ESearchCase::CaseSensitive));
		}
		if (EditorText.IsEmpty())
		{
			return;
		}
		const TArray<FString> PathsBefore = BlueprintDslTest::NodePaths(*Blueprint);
		const TValueOrError<FGraphDslResult, FGraphDslError> Rewritten = BlueprintDslTest::WriteDoc(*Blueprint, EditorText);
		if (TestFalse(FString::Printf(TEXT("the read text writes back (got: %s)"),
			Rewritten.HasError() ? *Rewritten.GetError().FormatForModel() : TEXT("")), Rewritten.HasError()))
		{
			TestEqual(TEXT("writing the read text back keeps the events"), BlueprintDslTest::NodePaths(*Blueprint), PathsBefore);
		}

		// The same text makes both events in a fresh Widget Blueprint with the animation, through the palette's actions.
		UWidgetBlueprint* Fresh = MakeWidget(TEXT("AnimationEventsFresh"));
		BlueprintDslTest::AddWidgetAnimation(*Fresh, TEXT("FadeIn"));
		ExpectRoundTrip(*Fresh, EditorText, { TEXT("`WidgetAnimation|FadeIn|Started`"), TEXT("`WidgetAnimation|FadeIn|Finished`") });
		int32 Made = 0;
		for (const UEdGraphNode* Node : BlueprintDslTest::Nodes(*Fresh))
		{
			Made += Node->GetClass() == EventClass ? 1 : 0;
		}
		TestEqual(TEXT("the write made both animation events"), Made, 2);
		ExpectError(TEXT("an event of an animation the Blueprint lacks"), BlueprintDslTest::WriteDoc(*Fresh, TEXT(
			"(event `WidgetAnimation|NoSuchAnimation|Started`\n"
			"\t(KismetSystemLibrary.PrintString \"never\"))\n")),
			BlueprintDsl::ErrorCodes::EntryCreateFailed, TEXT("NoSuchAnimation"));
	});

	It(TEXT("DuplicateAnimationEventsRoundTrip"), [this]()
	{
		// The palette offers one action per animation and action, and nothing stops placing it twice: both nodes bind and fire.
		UWidgetBlueprint* Blueprint = MakeWidget(TEXT("DuplicateAnimationEvents"));
		BlueprintDslTest::AddWidgetAnimation(*Blueprint, TEXT("FadeIn"));
		UBlueprintNodeSpawner* Started = AnimationEventSpawner(*Blueprint, TEXT("Started"));
		if (!TestNotNull(TEXT("the palette offers the Started event"), Started))
		{
			return;
		}
		const UClass* EventClass = Started->NodeClass;
		UEdGraph* EventGraph = FBlueprintEditorUtils::FindEventGraph(Blueprint);
		UEdGraphNode* First = Started->Invoke(EventGraph, IBlueprintNodeBinder::FBindingSet(), FVector2D(0.0, 0.0));
		UEdGraphNode* Second = Started->Invoke(EventGraph, IBlueprintNodeBinder::FBindingSet(), FVector2D(0.0, 400.0));
		if (!TestNotNull(TEXT("the first placement makes an event"), First) || !TestNotNull(TEXT("the second placement makes an event"), Second)
			|| !TestNotEqual(TEXT("the second placement is its own node"), First, Second))
		{
			return;
		}
		AddPrintAfter(*First, TEXT("first"));
		AddPrintAfter(*Second, TEXT("second"));
		FKismetEditorUtilities::CompileBlueprint(Blueprint);

		auto CountEvents = [EventClass](UBlueprint& Of)
		{
			int32 Count = 0;
			for (const UEdGraphNode* Node : BlueprintDslTest::Nodes(Of))
			{
				Count += Node->GetClass() == EventClass ? 1 : 0;
			}
			return Count;
		};
		const FString EditorText = ReadOk(*Blueprint);
		const TCHAR* Label = TEXT("(event `WidgetAnimation|FadeIn|Started`");
		const int32 FirstLabel = EditorText.Find(Label, ESearchCase::CaseSensitive);
		TestTrue(FString::Printf(TEXT("the read names the event twice (got: %s)"), *EditorText), FirstLabel != INDEX_NONE
			&& EditorText.Find(Label, ESearchCase::CaseSensitive, ESearchDir::FromStart, FirstLabel + 1) != INDEX_NONE);
		if (EditorText.IsEmpty())
		{
			return;
		}

		// The text makes both events in a fresh Widget Blueprint and reads back the same.
		UWidgetBlueprint* Fresh = MakeWidget(TEXT("DuplicateAnimationEventsFresh"));
		BlueprintDslTest::AddWidgetAnimation(*Fresh, TEXT("FadeIn"));
		const TValueOrError<FGraphDslResult, FGraphDslError> Written = BlueprintDslTest::WriteDoc(*Fresh, EditorText);
		if (TestFalse(FString::Printf(TEXT("the read text writes into a fresh Widget Blueprint (got: %s)"),
			Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError()))
		{
			TestEqual(TEXT("the fresh Widget Blueprint reads back the same text"), ReadOk(*Fresh), EditorText);
			TestEqual(TEXT("the write made both events"), CountEvents(*Fresh), 2);
		}

		// A whole write of the unchanged text keeps both original nodes, each with its own body.
		const FGuid FirstGuid = First->NodeGuid;
		const FGuid SecondGuid = Second->NodeGuid;
		const TValueOrError<FGraphDslResult, FGraphDslError> Rewritten = BlueprintDslTest::WriteDoc(*Blueprint, EditorText);
		if (!TestFalse(FString::Printf(TEXT("the read text writes back (got: %s)"),
			Rewritten.HasError() ? *Rewritten.GetError().FormatForModel() : TEXT("")), Rewritten.HasError()))
		{
			return;
		}
		TArray<FGuid> Guids;
		for (const UEdGraphNode* Node : BlueprintDslTest::Nodes(*Blueprint))
		{
			if (Node->GetClass() == EventClass)
			{
				Guids.Add(Node->NodeGuid);
			}
		}
		TestEqual(TEXT("the write back keeps two events"), Guids.Num(), 2);
		TestTrue(TEXT("the write back keeps the first event's node"), Guids.Contains(FirstGuid));
		TestTrue(TEXT("the write back keeps the second event's node"), Guids.Contains(SecondGuid));
		TestEqual(TEXT("the text survives the write back"), ReadOk(*Blueprint), EditorText);
	});

	It(TEXT("RepeatedAnimationEventKeepsExistingNode"), [this]()
	{
		// One event exists; a write naming its label twice reuses it for the first form and makes a node for the second.
		UWidgetBlueprint* Blueprint = MakeWidget(TEXT("RepeatedAnimationEventKeeps"));
		BlueprintDslTest::AddWidgetAnimation(*Blueprint, TEXT("FadeIn"));
		const TCHAR* Label = TEXT("WidgetAnimation|FadeIn|Started");
		if (!WriteOk(*Blueprint, StartedEventDoc(Label, TEXT("one")), TEXT("the seed event")))
		{
			return;
		}
		const TArray<UEdGraphNode*> Before = AnimationEvents(*Blueprint);
		if (!TestEqual(TEXT("the seed makes one event"), Before.Num(), 1))
		{
			return;
		}
		const FGuid ExistingGuid = Before[0]->NodeGuid;
		if (!WriteOk(*Blueprint, StartedEventDoc(Label, TEXT("one")) + StartedEventDoc(Label, TEXT("two")), TEXT("two forms of the label")))
		{
			return;
		}
		const TArray<UEdGraphNode*> After = AnimationEvents(*Blueprint);
		TestEqual(TEXT("the write leaves two events"), After.Num(), 2);
		TestTrue(TEXT("the existing event survives"), After.ContainsByPredicate([&ExistingGuid](const UEdGraphNode* Node) { return Node->NodeGuid == ExistingGuid; }));
		const FString Text = ReadOk(*Blueprint);
		for (const TCHAR* Body : { TEXT("\"one\""), TEXT("\"two\"") })
		{
			TestTrue(FString::Printf(TEXT("the read keeps the body printing %s (got: %s)"), Body, *Text), Text.Contains(Body, ESearchCase::CaseSensitive));
		}
	});

	It(TEXT("RepeatedAnimationEventLabelsFoldCase"), [this]()
	{
		// Labels compare case-insensitively everywhere, so two spellings of one label are its two occurrences.
		UWidgetBlueprint* Blueprint = MakeWidget(TEXT("RepeatedAnimationEventCase"));
		BlueprintDslTest::AddWidgetAnimation(*Blueprint, TEXT("FadeIn"));
		const TCHAR* Label = TEXT("WidgetAnimation|FadeIn|Started");
		if (!WriteOk(*Blueprint, StartedEventDoc(Label, TEXT("first")) + StartedEventDoc(Label, TEXT("second")), TEXT("the seed events")))
		{
			return;
		}
		TArray<FGuid> GuidsBefore;
		for (const UEdGraphNode* Node : AnimationEvents(*Blueprint))
		{
			GuidsBefore.Add(Node->NodeGuid);
		}
		if (!TestEqual(TEXT("the seed makes two events"), GuidsBefore.Num(), 2)
			|| !WriteOk(*Blueprint, StartedEventDoc(TEXT("WidgetAnimation|fadein|started"), TEXT("one")) + StartedEventDoc(Label, TEXT("two")),
				TEXT("two spellings of the label")))
		{
			return;
		}
		TArray<FGuid> GuidsAfter;
		for (const UEdGraphNode* Node : AnimationEvents(*Blueprint))
		{
			GuidsAfter.Add(Node->NodeGuid);
		}
		GuidsBefore.Sort();
		GuidsAfter.Sort();
		TestEqual(TEXT("the write keeps both events"), GuidsAfter, GuidsBefore);
		const FString Text = ReadOk(*Blueprint);
		for (const TCHAR* Body : { TEXT("\"one\""), TEXT("\"two\"") })
		{
			TestTrue(FString::Printf(TEXT("the read holds the body printing %s (got: %s)"), Body, *Text), Text.Contains(Body, ESearchCase::CaseSensitive));
		}
		for (const TCHAR* Body : { TEXT("\"first\""), TEXT("\"second\"") })
		{
			TestFalse(FString::Printf(TEXT("the read no longer holds the body printing %s (got: %s)"), Body, *Text), Text.Contains(Body, ESearchCase::CaseSensitive));
		}
	});

	It(TEXT("AnimationEventPrefixDoesNotFoldCase"), [this]()
	{
		// Only the label after the family prefix folds case; a lowercase prefix names no animation event, so it may not repeat.
		UWidgetBlueprint* Blueprint = MakeWidget(TEXT("AnimationEventPrefixCase"));
		BlueprintDslTest::AddWidgetAnimation(*Blueprint, TEXT("FadeIn"));
		const FString Before = ReadOk(*Blueprint);
		const TCHAR* Label = TEXT("widgetanimation|FadeIn|Started");
		ExpectError(TEXT("two entries spelled with a lowercase animation event prefix"),
			BlueprintDslTest::WriteDoc(*Blueprint, StartedEventDoc(Label, TEXT("one")) + StartedEventDoc(Label, TEXT("two"))),
			BlueprintDsl::ErrorCodes::DuplicateDocument, Label);
		ExpectError(TEXT("a repeated custom event, for comparison"),
			BlueprintDslTest::WriteDoc(*Blueprint, StartedEventDoc(TEXT("OnFadeIn"), TEXT("one")) + StartedEventDoc(TEXT("OnFadeIn"), TEXT("two"))),
			BlueprintDsl::ErrorCodes::DuplicateDocument, TEXT("OnFadeIn"));
		TestEqual(TEXT("the refused writes made no animation event"), AnimationEvents(*Blueprint).Num(), 0);
		TestEqual(TEXT("the refused writes changed nothing"), ReadOk(*Blueprint), Before);
	});

	It(TEXT("RepeatedAnimationEventStaleLedgers"), [this]()
	{
		// Each occurrence of a repeated label is its own entry, so its (stale ...) references resolve within it.
		UWidgetBlueprint* Blueprint = MakeWidget(TEXT("RepeatedAnimationEventStale"));
		BlueprintDslTest::AddWidgetAnimation(*Blueprint, TEXT("FadeIn"));
		const TCHAR* Forward = TEXT(
			"(event `WidgetAnimation|FadeIn|Started`\n"
			"\t(if true\n"
			"\t\t(KismetSystemLibrary.PrintString (KismetSystemLibrary.GetDisplayName (stale _player)))\n"
			"\t\t(else\n"
			"\t\t\t(bind _player (self.PlayAnimation (self.FadeIn))))))\n");
		if (WriteOk(*Blueprint, FString(Forward) + Forward, TEXT("two occurrences that each read their own binding")))
		{
			TestEqual(TEXT("the write makes two events"), AnimationEvents(*Blueprint).Num(), 2);
		}

		UWidgetBlueprint* Other = MakeWidget(TEXT("RepeatedAnimationEventStaleOther"));
		BlueprintDslTest::AddWidgetAnimation(*Other, TEXT("FadeIn"));
		ExpectError(TEXT("a stale reference to a name only the other occurrence binds"), BlueprintDslTest::WriteDoc(*Other, FString(Forward) + TEXT(
			"(event `WidgetAnimation|FadeIn|Started`\n"
			"\t(KismetSystemLibrary.PrintString (KismetSystemLibrary.GetDisplayName (stale _player))))\n")),
			BlueprintDsl::ErrorCodes::StaleUnknownBinding, TEXT("_player"));
	});

	It(TEXT("OverlongAnimationEventPartRefused"), [this]()
	{
		UWidgetBlueprint* Blueprint = MakeWidget(TEXT("OverlongAnimationEventPart"));
		BlueprintDslTest::AddWidgetAnimation(*Blueprint, TEXT("FadeIn"));
		const FString TooLong = FString::ChrN(NAME_SIZE, TEXT('B'));
		ExpectError(TEXT("an animation name too long for a name"), BlueprintDslTest::WriteDoc(*Blueprint,
			FString::Printf(TEXT("(event `WidgetAnimation|%s|Started`)\n"), *TooLong)),
			BlueprintDsl::ErrorCodes::EntryCreateFailed, TEXT("animation name"));
		ExpectError(TEXT("a user tag too long for a name"), BlueprintDslTest::WriteDoc(*Blueprint,
			FString::Printf(TEXT("(event `WidgetAnimation|FadeIn|Started|%s`)\n"), *TooLong)),
			BlueprintDsl::ErrorCodes::EntryCreateFailed, TEXT("user tag"));
	});

	It(TEXT("OverlongDesignerNameRefused"), [this]()
	{
		UWidgetBlueprint* Blueprint = MakeWidget(TEXT("OverlongDesignerName"));
		const FString TooLong = FString::ChrN(NAME_SIZE, TEXT('B'));
		ExpectScopeRefused(*Blueprint, TooLong, BlueprintDsl::ErrorCodes::UnknownScopeSegment, TEXT("BBBB"));
		ExpectError(TEXT("a set of a self member too long for a name"), BlueprintDslTest::WriteDoc(*Blueprint,
			FString::Printf(TEXT("(event Probe (set self.%s true))\n"), *TooLong)),
			BlueprintDsl::ErrorCodes::NodeCreateFailed, TEXT("a name can hold at most"));
	});

	It(TEXT("BoundFunctionDeleteRefused"), [this]()
	{
		UWidgetBlueprint* Blueprint = MakeWidget(TEXT("BoundFunctionDelete"));
		BlueprintDslTest::AddTextBinding(*Blueprint, TEXT("TextBlock_0"), TEXT("Get_Text_0"));
		const FString Before = ReadOk(*Blueprint);
		TestTrue(FString::Printf(TEXT("the bound function reads as a plain function (got: %s)"), *Before),
			Before.Contains(TEXT("(fn `Get_Text_0`"), ESearchCase::CaseSensitive));

		ExpectError(TEXT("deleting a function a designer binding names"), BlueprintDslTest::WriteDoc(*Blueprint, TEXT("(fn Get_Text_0 :!delete)\n")),
			BlueprintDsl::ErrorCodes::BoundFunctionDelete, TEXT("TextBlock_0.Text"));
		TestNotNull(TEXT("the function graph survives"), BlueprintDslTest::FindFunctionGraph(*Blueprint, TEXT("Get_Text_0")));
		TestEqual(TEXT("the binding survives"), Blueprint->Bindings.Num(), 1);
		TestEqual(TEXT("the refused delete changed nothing"), ReadOk(*Blueprint), Before);
	});

	It(TEXT("BindingRenameRefused"), [this]()
	{
		UWidgetBlueprint* Blueprint = MakeWidget(TEXT("BindingRename"));
		BlueprintDslTest::AddTextBinding(*Blueprint, TEXT("TextBlock_0"), TEXT("Get_Text_0"));
		const FString Before = ReadOk(*Blueprint);
		if (Before.IsEmpty())
		{
			return;
		}
		// The unchanged text still writes: only a change to the bound signature is refused.
		const TValueOrError<FGraphDslResult, FGraphDslError> Unchanged = BlueprintDslTest::WriteDoc(*Blueprint, Before);
		TestFalse(FString::Printf(TEXT("the unchanged text writes back (got: %s)"),
			Unchanged.HasError() ? *Unchanged.GetError().FormatForModel() : TEXT("")), Unchanged.HasError());

		const TCHAR* const ReturnDecl = TEXT("(ReturnValue :type Text)");
		if (!TestTrue(FString::Printf(TEXT("the read declares the bound return %s (got: %s)"), ReturnDecl, *Before),
			Before.Contains(ReturnDecl, ESearchCase::CaseSensitive)))
		{
			return;
		}
		const TPair<const TCHAR*, const TCHAR*> Changes[] = {
			{ TEXT("renaming the bound function's return"), TEXT("(Label :type Text)") },
			{ TEXT("retyping the bound function's return"), TEXT("(ReturnValue :type String)") },
		};
		for (const TPair<const TCHAR*, const TCHAR*>& Change : Changes)
		{
			ExpectError(Change.Key, BlueprintDslTest::WriteDoc(*Blueprint, Before.Replace(ReturnDecl, Change.Value, ESearchCase::CaseSensitive)),
				BlueprintDsl::ErrorCodes::BoundFunctionSignature, TEXT("TextBlock_0.Text"));
			TestEqual(FString::Printf(TEXT("%s changed nothing"), Change.Key), ReadOk(*Blueprint), Before);
		}
	});

	// UMG resolves a binding with a SourcePath from its last segment, so the legacy fields don't decide what is bound.
	It(TEXT("SourcePathBindingDeleteRefused"), [this]()
	{
		UWidgetBlueprint* Blueprint = MakeWidget(TEXT("SourcePathBindingDelete"));
		const UEdGraph* Function = BlueprintDslTest::AddTextBinding(*Blueprint, TEXT("TextBlock_0"), TEXT("Get_Text_0"));
		FDelegateEditorBinding& Binding = Blueprint->Bindings[0];
		Binding.FunctionName = FName("Get_Elsewhere");
		Binding.MemberGuid = FGuid::NewGuid();
		BlueprintDslTest::SetSourcePathBinding(Binding, *Function, /*bByGuid*/ true);
		const FString Before = ReadOk(*Blueprint);

		ExpectError(TEXT("deleting the function a binding's source path names"), BlueprintDslTest::WriteDoc(*Blueprint, TEXT("(fn Get_Text_0 :!delete)\n")),
			BlueprintDsl::ErrorCodes::BoundFunctionDelete, TEXT("TextBlock_0.Text"));
		TestNotNull(TEXT("the function graph survives"), BlueprintDslTest::FindFunctionGraph(*Blueprint, TEXT("Get_Text_0")));
		TestEqual(TEXT("the refused delete changed nothing"), ReadOk(*Blueprint), Before);
	});

	It(TEXT("SourcePathBindingRenameRefused"), [this]()
	{
		UWidgetBlueprint* Blueprint = MakeWidget(TEXT("SourcePathBindingRename"));
		const UEdGraph* Function = BlueprintDslTest::AddTextBinding(*Blueprint, TEXT("TextBlock_0"), TEXT("Get_Text_0"));
		FDelegateEditorBinding& Binding = Blueprint->Bindings[0];
		Binding.FunctionName = NAME_None;
		Binding.MemberGuid = FGuid();
		BlueprintDslTest::SetSourcePathBinding(Binding, *Function, /*bByGuid*/ false);
		const FString Before = ReadOk(*Blueprint);

		const TCHAR* const ReturnDecl = TEXT("(ReturnValue :type Text)");
		if (!TestTrue(FString::Printf(TEXT("the read declares the bound return %s (got: %s)"), ReturnDecl, *Before),
			Before.Contains(ReturnDecl, ESearchCase::CaseSensitive)))
		{
			return;
		}
		ExpectError(TEXT("renaming the return of the function a binding's source path names"),
			BlueprintDslTest::WriteDoc(*Blueprint, Before.Replace(ReturnDecl, TEXT("(Label :type Text)"), ESearchCase::CaseSensitive)),
			BlueprintDsl::ErrorCodes::BoundFunctionSignature, TEXT("TextBlock_0.Text"));
		TestEqual(TEXT("the refused rename changed nothing"), ReadOk(*Blueprint), Before);
	});

	It(TEXT("MvvmGraphSkippedAndRefused"), [this]()
	{
		UClass* SchemaClass = FindClass(TEXT("/Script/ModelViewViewModelBlueprint"), TEXT("MVVMConversionFunctionGraphSchema"));
		if (!SchemaClass)
		{
			AddInfo(TEXT("ModelViewViewModelBlueprint is not loaded; skipped."));
			return;
		}
		UWidgetBlueprint* Blueprint = MakeWidget(TEXT("Mvvm"));
		const TValueOrError<FGraphDslResult, FGraphDslError> Seeded = BlueprintDslTest::WriteDoc(*Blueprint, PrintDoc);
		if (!TestFalse(FString::Printf(TEXT("the seed document writes (got: %s)"),
			Seeded.HasError() ? *Seeded.GetError().FormatForModel() : TEXT("")), Seeded.HasError()))
		{
			return;
		}
		// As the MVVM view model editor stores a conversion function: a function graph with its own K2-derived schema.
		UEdGraph* Conversion = FBlueprintEditorUtils::CreateNewGraph(
			Blueprint, TEXT("DslConversion"), UEdGraph::StaticClass(), SchemaClass);
		Blueprint->FunctionGraphs.Add(Conversion);

		const FString Whole = ReadOk(*Blueprint);
		TestTrue(FString::Printf(TEXT("the whole read holds the served event (got: %s)"), *Whole), Whole.Contains(TEXT("Probe")));
		TestFalse(FString::Printf(TEXT("the whole read omits the conversion graph (got: %s)"), *Whole), Whole.Contains(TEXT("DslConversion")));
		ExpectScopeRefused(*Blueprint, TEXT("DslConversion"), BlueprintDsl::ErrorCodes::UnsupportedGraph, TEXT("isn't a Blueprint script graph"));
	});

	It(TEXT("DesignerDataRefused"), [this]()
	{
		UWidgetBlueprint* Blueprint = MakeWidget(TEXT("Designer"));
		BlueprintDslTest::AddButtonWidget(*Blueprint, TEXT("Button_0"));
		BlueprintDslTest::AddWidgetAnimation(*Blueprint, TEXT("FadeIn"));
		const TValueOrError<FGraphDslResult, FGraphDslError> Seeded = BlueprintDslTest::WriteDoc(*Blueprint, PrintDoc);
		if (!TestFalse(FString::Printf(TEXT("the seed document writes (got: %s)"),
			Seeded.HasError() ? *Seeded.GetError().FormatForModel() : TEXT("")), Seeded.HasError()))
		{
			return;
		}
		const FString Before = ReadOk(*Blueprint);

		for (const TCHAR* Scope : { TEXT("WidgetTree"), TEXT("Button_0"), TEXT("FadeIn") })
		{
			ExpectScopeRefused(*Blueprint, Scope, BlueprintDsl::ErrorCodes::WidgetDesignerUnsupported, TEXT("Designer"));
		}
		ExpectError(TEXT("setting a widget"), BlueprintDslTest::WriteDoc(*Blueprint, TEXT(
			"(event Probe\n"
			"\t(set self.Button_0 (self.Button_0)))\n")),
			BlueprintDsl::ErrorCodes::WidgetDesignerUnsupported, TEXT("Designer"));
		ExpectError(TEXT("reading the widget tree"), BlueprintDslTest::WriteDoc(*Blueprint, TEXT(
			"(event Probe\n"
			"\t(KismetSystemLibrary.PrintString (KismetSystemLibrary.GetDisplayName (self.WidgetTree))))\n")),
			BlueprintDsl::ErrorCodes::WidgetDesignerUnsupported, TEXT("Designer"));
		TestEqual(TEXT("the refused writes changed nothing"), ReadOk(*Blueprint), Before);
	});

	// A name too long for an FName can't be a designer member; the check must not build one.
	It(TEXT("OverlongSelfHeadRefused"), [this]()
	{
		UWidgetBlueprint* Blueprint = MakeWidget(TEXT("OverlongSelfHead"));
		if (!WriteOk(*Blueprint, PrintDoc, TEXT("the seed document")))
		{
			return;
		}
		const FString Before = ReadOk(*Blueprint);
		const FString TooLong = FString::ChrN(1100, TEXT('W'));
		const TValueOrError<FGraphDslResult, FGraphDslError> Written = BlueprintDslTest::WriteDoc(*Blueprint, FString::Printf(TEXT(
			"(event Probe\n"
			"\t(KismetSystemLibrary.PrintString (KismetSystemLibrary.GetDisplayName (self.%s))))\n"), *TooLong));
		TestTrue(TEXT("a self head too long for a name is refused"), Written.HasError());
		TestEqual(TEXT("the refused write changed nothing"), ReadOk(*Blueprint), Before);
	});

	It(TEXT("OverlongScopeRefused"), [this]()
	{
		UWidgetBlueprint* Blueprint = MakeWidget(TEXT("OverlongScope"));
		if (!WriteOk(*Blueprint, PrintDoc, TEXT("the seed document")))
		{
			return;
		}
		ExpectScopeRefused(*Blueprint, FString::ChrN(1100, TEXT('W')), UE::GraphDsl::ErrorCodes::UnknownScopeSegment, TEXT("No graph named"));
	});

	It(TEXT("InterchangeEditorPipelineServed"), [this]()
	{
		UClass* BlueprintClass = FindClass(TEXT("/Script/InterchangeEditorPipelines"), TEXT("InterchangeEditorBlueprintPipelineBase"));
		UClass* ParentClass = FindClass(TEXT("/Script/InterchangeEditorPipelines"), TEXT("InterchangeEditorPipelineBase"));
		if (!BlueprintClass || !ParentClass)
		{
			AddInfo(TEXT("InterchangeEditorPipelines is not loaded; skipped."));
			return;
		}
		TestTrue(TEXT("the class is served"), UE::BlueprintDsl::IsServedBlueprintClass(BlueprintClass));
		UBlueprint* Blueprint = MakeOfClass(TEXT("InterchangeEditorPipeline"), ParentClass, BlueprintClass);
		TestTrue(TEXT("the toolset serves the class"), UE::BlueprintDsl::IsServedBlueprintClass(Blueprint->GetClass()));
		ExpectRoundTrip(*Blueprint, PrintDoc, { TEXT("`KismetSystemLibrary.PrintString`") });
	});
}
} // namespace BlueprintDslWidgetTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
