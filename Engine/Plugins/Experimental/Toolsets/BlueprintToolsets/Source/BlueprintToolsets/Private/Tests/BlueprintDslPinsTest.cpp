// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslOps.h"
#include "BlueprintDslTestFixture.h"
#include "BlueprintDslToolset.h"

#include "K2Node_DoOnceMultiInput.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_FormatText.h"
#include "K2Node_MakeArray.h"
#include "K2Node_MultiGate.h"
#include "K2Node_Select.h"
#include "K2Node_SpawnActorFromClass.h"
#include "K2Node_SwitchInteger.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslPinsTestScope
{

using namespace BlueprintDslTest;

namespace
{
	const TCHAR* PinsEntry = TEXT("DslPins");

	FString Print(const TCHAR* Text)
	{
		return FString::Printf(TEXT("(`KismetSystemLibrary.PrintString` \"%s\")"), Text);
	}

	FString EntryDoc(const FString& Body)
	{
		return FString::Printf(TEXT("(event `%s`\n  %s)\n"), PinsEntry, *Body);
	}

	// The pins a node grows and sheds: elements, options, outputs, cases or arguments, in order.
	TArray<UEdGraphPin*> DynamicPins(UEdGraphNode* Node)
	{
		TArray<UEdGraphPin*> Out;
		if (UK2Node_Select* Select = Cast<UK2Node_Select>(Node))
		{
			Select->GetOptionPins(Out);
			return Out;
		}
		const UK2Node_FormatText* Format = Cast<UK2Node_FormatText>(Node);
		const UK2Node_SwitchInteger* Switch = Cast<UK2Node_SwitchInteger>(Node);
		const bool bOutputs = Node && (Node->IsA<UK2Node_ExecutionSequence>() || Switch || Node->IsA<UK2Node_MultiGate>());
		for (UEdGraphPin* Pin : Node ? Node->Pins : TArray<UEdGraphPin*>())
		{
			if (!Pin || Pin->bHidden || Pin->Direction != (bOutputs ? EGPD_Output : EGPD_Input))
			{
				continue;
			}
			if ((Format && Pin == Format->GetFormatPin()) || (Switch && Pin == Switch->GetDefaultPin())
				|| (!bOutputs && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec))
			{
				continue;
			}
			Out.Add(Pin);
		}
		return Out;
	}

	// What a pin carries: its default and what each link leads to, by node title and input defaults.
	FString Carried(const UEdGraphPin* Pin)
	{
		if (!Pin)
		{
			return TEXT("<none>");
		}
		FString Out = FString::Printf(TEXT("default '%s%s'"), *Pin->DefaultValue, *Pin->DefaultTextValue.ToString());
		for (const UEdGraphPin* Linked : Pin->LinkedTo)
		{
			const UEdGraphNode* Node = Linked->GetOwningNode();
			Out += FString::Printf(TEXT(" -> %s"), *Node->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString());
			for (const UEdGraphPin* In : Node->Pins)
			{
				if (In && In->Direction == EGPD_Input && !In->bHidden && !In->DefaultValue.IsEmpty())
				{
					Out += FString::Printf(TEXT(" %s=%s"), *In->PinName.ToString(), *In->DefaultValue);
				}
			}
		}
		return Out;
	}

	// One variadic node class, written with three dynamic pins whose last carries a link or a default.
	struct FPinCase
	{
		const TCHAR* Name;
		UClass* NodeClass;
		FString Three;
		// The same statement with a fourth pin.
		FString Four;
		// The same statement with the middle pin deleted and the later one shifted down.
		FString Two;
		// Text only the four-pin statement reads back with.
		const TCHAR* FourthMarker;
	};

	TArray<FPinCase> PinCases()
	{
		const FString Length = TEXT("(`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_IntToString` (`KismetArrayLibrary.Array_Length` (`|MakeArray` %s))))");
		const FString Select = TEXT("(`KismetSystemLibrary.PrintString` (select `int` (`KismetMathLibrary.RandomInteger` 3) %s))");
		const FString Format = TEXT("(`KismetSystemLibrary.PrintText` (`|FormatText` (`self.DslFormat`) %s))");
		const FString Name = TEXT("(`KismetSystemLibrary.GetDisplayName` self)");
		const FString Random = TEXT("(`KismetMathLibrary.RandomInteger` 9)");
		const FString Text = TEXT("(`KismetTextLibrary.Conv_StringToText` (`KismetSystemLibrary.GetDisplayName` self))");
		const FString A = Print(TEXT("a"));
		const FString B = Print(TEXT("b"));
		const FString C = Print(TEXT("c"));
		const FString D = Print(TEXT("d"));
		return {
			{ TEXT("MakeArray"), UK2Node_MakeArray::StaticClass(),
				Length.Replace(TEXT("%s"), *FString::Printf(TEXT("1 2 %s"), *Random)),
				Length.Replace(TEXT("%s"), *FString::Printf(TEXT("1 2 %s 4"), *Random)),
				Length.Replace(TEXT("%s"), *FString::Printf(TEXT("1 %s"), *Random)),
				TEXT(" 4)") },
			{ TEXT("Select"), UK2Node_Select::StaticClass(),
				Select.Replace(TEXT("%s"), *FString::Printf(TEXT(":`0` \"a\" :`1` \"b\" :`2` %s"), *Name)),
				Select.Replace(TEXT("%s"), *FString::Printf(TEXT(":`0` \"a\" :`1` \"b\" :`2` %s :`3` \"d\""), *Name)),
				Select.Replace(TEXT("%s"), *FString::Printf(TEXT(":`0` \"a\" :`1` %s"), *Name)),
				TEXT(":`3` \"d\"") },
			{ TEXT("Sequence"), UK2Node_ExecutionSequence::StaticClass(),
				FString::Printf(TEXT("(`|ExecutionSequence` (:`then_0` %s) (:`then_1` %s) (:`then_2` %s))"), *A, *B, *C),
				FString::Printf(TEXT("(`|ExecutionSequence` (:`then_0` %s) (:`then_1` %s) (:`then_2` %s) (:`then_3` %s))"), *A, *B, *C, *D),
				FString::Printf(TEXT("(`|ExecutionSequence` (:`then_0` %s) (:`then_1` %s))"), *A, *C),
				TEXT("\"d\"") },
			{ TEXT("SwitchOnInt"), UK2Node_SwitchInteger::StaticClass(),
				FString::Printf(TEXT("(switch `int` (`KismetMathLibrary.RandomInteger` 3) (:`0` %s) (:`1` %s) (:`2` %s))"), *A, *B, *C),
				FString::Printf(TEXT("(switch `int` (`KismetMathLibrary.RandomInteger` 3) (:`0` %s) (:`1` %s) (:`2` %s) (:`3` %s))"), *A, *B, *C, *D),
				FString::Printf(TEXT("(switch `int` (`KismetMathLibrary.RandomInteger` 3) (:`0` %s) (:`1` %s))"), *A, *C),
				TEXT("\"d\"") },
			{ TEXT("FormatText"), UK2Node_FormatText::StaticClass(),
				Format.Replace(TEXT("%s"), *FString::Printf(TEXT(":`A` \"x\" :`B` \"y\" :`C` %s"), *Text)),
				Format.Replace(TEXT("%s"), *FString::Printf(TEXT(":`A` \"x\" :`B` \"y\" :`C` %s :`D` \"w\""), *Text)),
				Format.Replace(TEXT("%s"), *FString::Printf(TEXT(":`A` \"x\" :`C` %s"), *Text)),
				TEXT(":`D` \"w\"") },
		};
	}

	// The text variable a wired Format Text reads its format from.
	void AddPinsVariables(UBlueprint& Blueprint)
	{
		AddVariable(Blueprint, TEXT("DslFormat"), PinType(UEdGraphSchema_K2::PC_Text));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
	}
}

BEGIN_DEFINE_SPEC(FBlueprintDslPinsSpec, "GraphDsl.Blueprint.Pins", BlueprintDslTest::SpecFlags)
	FTempBlueprints Temp;
	TUniquePtr<UE::ToolsetRegistry::FToolCallExceptionHandler> Errors;

	UBlueprint* Make(const TCHAR* Name) { return Temp.Make(TEXT("GraphDslPins"), Name); }

	static UEdGraph& EventGraphOf(UBlueprint& Blueprint)
	{
		return *FBlueprintEditorUtils::FindEventGraph(&Blueprint);
	}

	FGraphDslReadResult Read(UBlueprint& Blueprint, const FString& Scope = FString())
	{
		FGraphDslReadResult Result;
		Errors->CaptureErrorsIn([&Result, &Blueprint, &Scope]()
		{
			Result = UBlueprintDslToolset::Read(Blueprint.GetPathName(), Scope);
		});
		return Result;
	}

	FGraphDslWriteResult Write(UBlueprint& Blueprint, const FString& Dsl, const FString& Scope = FString())
	{
		FGraphDslWriteResult Result;
		Errors->CaptureErrorsIn([&Result, &Blueprint, &Dsl, &Scope]()
		{
			Result = UBlueprintDslToolset::Write(Blueprint.GetPathName(), Dsl, Scope);
		});
		return Result;
	}

	// Takes a tool error out of the handler, so a case can report it under its own name.
	FString TakeError()
	{
		const FString Message = Errors->GetException();
		Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
		return Message;
	}

	// Writes Dsl into the pins entry, failing the case with the tool error when the write fails.
	bool WriteEntry(UBlueprint& Blueprint, const FString& Dsl, const TCHAR* Step)
	{
		Write(Blueprint, Dsl, EntryScope(PinsEntry));
		const FString Error = TakeError();
		return TestEqualSensitive(FString::Printf(TEXT("%s writes"), Step), Error, FString());
	}

	// The one node of Class on the event graph, or null with an error.
	UEdGraphNode* SoleOf(UBlueprint& Blueprint, UClass* Class, const TCHAR* Step)
	{
		TArray<UEdGraphNode*> Found;
		for (UEdGraphNode* Node : EventGraphOf(Blueprint).Nodes)
		{
			if (Node && Node->IsA(Class))
			{
				Found.Add(Node);
			}
		}
		return TestEqual(FString::Printf(TEXT("%s: one %s"), Step, *Class->GetName()), Found.Num(), 1) ? Found[0] : nullptr;
	}
END_DEFINE_SPEC(FBlueprintDslPinsSpec)

void FBlueprintDslPinsSpec::Define()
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

	// A pin written past the node's last one grows the node the statement already has.
	It(TEXT("AddPin"), [this]()
	{
		for (const FPinCase& Case : PinCases())
		{
			UBlueprint& Blueprint = *Make(*FString::Printf(TEXT("Add%s"), Case.Name));
			AddPinsVariables(Blueprint);
			if (!WriteEntry(Blueprint, EntryDoc(Case.Three), Case.Name))
			{
				continue;
			}
			UEdGraphNode* Before = SoleOf(Blueprint, Case.NodeClass, Case.Name);
			if (!Before || !TestEqual(FString::Printf(TEXT("%s starts with three pins"), Case.Name), DynamicPins(Before).Num(), 3)
				|| !WriteEntry(Blueprint, EntryDoc(Case.Four), Case.Name))
			{
				continue;
			}
			UEdGraphNode* After = SoleOf(Blueprint, Case.NodeClass, Case.Name);
			TestTrue(FString::Printf(TEXT("%s keeps its node"), Case.Name), After == Before);
			const TArray<UEdGraphPin*> Pins = DynamicPins(After);
			if (TestEqual(FString::Printf(TEXT("%s has four pins"), Case.Name), Pins.Num(), 4))
			{
				TestFalse(FString::Printf(TEXT("%s's fourth pin carries its value (%s)"), Case.Name, *Carried(Pins[3])),
					Carried(Pins[3]).Equals(TEXT("default ''")));
			}
			const FString Dsl = Read(Blueprint, EntryScope(PinsEntry)).Dsl;
			TestTrue(FString::Printf(TEXT("%s reads back what was written:\n%s"), Case.Name, *Dsl),
				Dsl.Contains(Case.FourthMarker));
		}
	});

	// Deleting the middle of three pins from the text removes that pin; the last one shifts down with what it carries.
	It(TEXT("RemoveMiddlePinShiftsLater"), [this]()
	{
		for (const FPinCase& Case : PinCases())
		{
			UBlueprint& Blueprint = *Make(*FString::Printf(TEXT("Remove%s"), Case.Name));
			AddPinsVariables(Blueprint);
			if (!WriteEntry(Blueprint, EntryDoc(Case.Three), Case.Name))
			{
				continue;
			}
			UEdGraphNode* Before = SoleOf(Blueprint, Case.NodeClass, Case.Name);
			const TArray<UEdGraphPin*> PinsBefore = DynamicPins(Before);
			if (!Before || !TestEqual(FString::Printf(TEXT("%s starts with three pins"), Case.Name), PinsBefore.Num(), 3))
			{
				continue;
			}
			const FString LastCarried = Carried(PinsBefore[2]);
			if (!WriteEntry(Blueprint, EntryDoc(Case.Two), Case.Name))
			{
				continue;
			}
			UEdGraphNode* After = SoleOf(Blueprint, Case.NodeClass, Case.Name);
			TestTrue(FString::Printf(TEXT("%s keeps its node"), Case.Name), After == Before);
			const TArray<UEdGraphPin*> Pins = DynamicPins(After);
			if (TestEqual(FString::Printf(TEXT("%s has two pins"), Case.Name), Pins.Num(), 2))
			{
				TestEqualSensitive(FString::Printf(TEXT("%s's new pin 1 carries what pin 2 did"), Case.Name), Carried(Pins[1]), LastCarried);
			}
		}
	});

	// A MultiGate reads as a multi-exec call and writes back as the same node.
	It(TEXT("MultiGateRoundTrip"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("MultiGate"));
		const FString Doc = EntryDoc(FString::Printf(TEXT("(`|MultiGate` :`Loop` true\n    (:`Out 0` %s)\n    (:`Out 1` %s))"),
			*Print(TEXT("a")), *Print(TEXT("b"))));
		if (!WriteEntry(Blueprint, Doc, TEXT("MultiGate")))
		{
			return;
		}
		UEdGraphNode* Gate = SoleOf(Blueprint, UK2Node_MultiGate::StaticClass(), TEXT("written"));
		const TArray<UEdGraphPin*> Outs = DynamicPins(Gate);
		if (!Gate || !TestEqual(TEXT("two outputs"), Outs.Num(), 2))
		{
			return;
		}
		TestTrue(TEXT("Out 0 leads to the first print"), Carried(Outs[0]).Contains(TEXT("InString=a")));
		TestTrue(TEXT("Out 1 leads to the second print"), Carried(Outs[1]).Contains(TEXT("InString=b")));
		const UEdGraphPin* Loop = Gate->FindPin(TEXT("Loop"), EGPD_Input);
		TestEqualSensitive(TEXT("Loop holds its value"), Loop ? Loop->DefaultValue : FString(), FString(TEXT("true")));

		const FGraphDslReadResult Read1 = Read(Blueprint, EntryScope(PinsEntry));
		const FString ReadError = TakeError();
		if (!TestEqualSensitive(TEXT("the MultiGate reads"), ReadError, FString()))
		{
			return;
		}
		TestTrue(FString::Printf(TEXT("the read spells both outputs:\n%s"), *Read1.Dsl),
			Read1.Dsl.Contains(TEXT("(:`Out 0`")) && Read1.Dsl.Contains(TEXT("(:`Out 1`")));
		if (!WriteEntry(Blueprint, Read1.Dsl, TEXT("the read")))
		{
			return;
		}
		TestTrue(TEXT("the write keeps the gate"), SoleOf(Blueprint, UK2Node_MultiGate::StaticClass(), TEXT("rewritten")) == Gate);
		TestEqualSensitive(TEXT("the read is stable"), Read(Blueprint, EntryScope(PinsEntry)).Dsl, Read1.Dsl);
	});

	// A spawn's class-dependent pin, exposed on spawn by the spawned class, survives writes of its statement and of others.
	It(TEXT("SpawnActorExposedPins"), [this]()
	{
		UBlueprint& Spawnee = *Make(TEXT("Spawnee"));
		AddVariable(Spawnee, TEXT("DslExposed"), IntType());
		FBlueprintEditorUtils::SetBlueprintOnlyEditableFlag(&Spawnee, TEXT("DslExposed"), /*bNewBlueprintOnly*/ false);
		FBlueprintEditorUtils::SetBlueprintVariableMetaData(&Spawnee, TEXT("DslExposed"), nullptr, FBlueprintMetadata::MD_ExposeOnSpawn, TEXT("true"));
		FKismetEditorUtilities::CompileBlueprint(&Spawnee);
		UBlueprint& Blueprint = *Make(TEXT("Spawner"));
		auto Doc = [&Spawnee](const TCHAR* Value, const TCHAR* After)
		{
			return EntryDoc(FString::Printf(TEXT("(bind _spawned (`|SpawnActorFromClass` :`Class` \"%s\" :`SpawnTransform` (`Actor.GetTransform` self) :`DslExposed` %s))\n  %s"),
				*Spawnee.GeneratedClass->GetPathName(), Value, *Print(After)));
		};
		auto ExpectExposed = [this, &Blueprint](const TCHAR* Value, const TCHAR* Step)
		{
			UEdGraphNode* Spawn = SoleOf(Blueprint, UK2Node_SpawnActorFromClass::StaticClass(), Step);
			const UEdGraphPin* Exposed = Spawn ? Spawn->FindPin(TEXT("DslExposed"), EGPD_Input) : nullptr;
			TestEqualSensitive(FString::Printf(TEXT("%s: the exposed pin holds its value"), Step), Exposed ? Exposed->DefaultValue : FString(TEXT("<no pin>")), FString(Value));
			return Spawn;
		};
		if (!WriteEntry(Blueprint, Doc(TEXT("7"), TEXT("after")), TEXT("the spawn")))
		{
			return;
		}
		UEdGraphNode* Spawn = ExpectExposed(TEXT("7"), TEXT("written"));
		// The read spells the exposed pin positionally, after the spawn's own inputs.
		const FString Dsl = Read(Blueprint, EntryScope(PinsEntry)).Dsl;
		if (!TestTrue(FString::Printf(TEXT("the read spells the exposed pin:\n%s"), *Dsl), Dsl.Contains(TEXT(" 7 null)"))))
		{
			return;
		}
		if (WriteEntry(Blueprint, Dsl.Replace(TEXT("\"after\""), TEXT("\"changed\"")), TEXT("another statement")))
		{
			TestTrue(TEXT("an edit elsewhere keeps the spawn"), ExpectExposed(TEXT("7"), TEXT("edited elsewhere")) == Spawn);
		}
		if (WriteEntry(Blueprint, Read(Blueprint, EntryScope(PinsEntry)).Dsl.Replace(TEXT(" 7 null)"), TEXT(" 8 null)")), TEXT("the spawn's value")))
		{
			TestTrue(TEXT("an edit of the spawn keeps it"), ExpectExposed(TEXT("8"), TEXT("edited")) == Spawn);
		}
		if (WriteEntry(Blueprint, Read(Blueprint, EntryScope(PinsEntry)).Dsl, TEXT("the read")))
		{
			ExpectExposed(TEXT("8"), TEXT("read written back"));
		}
	});

	// A bind of several outputs captures each by position, and the read names the pin a later statement uses.
	It(TEXT("MultiOutputBindNames"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("Binds"));
		const FString Doc = EntryDoc(TEXT("(bind (_x _y _z) (`KismetMathLibrary.BreakVector` (`Actor.K2_GetActorLocation` self)))\n"
			"  (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_DoubleToString` _y))"));
		if (!WriteEntry(Blueprint, Doc, TEXT("the bind")))
		{
			return;
		}
		const UEdGraphNode* Convert = nullptr;
		for (UEdGraphNode* Node : EventGraphOf(Blueprint).Nodes)
		{
			const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
			Convert = Call && Call->GetTargetFunction() && Call->GetTargetFunction()->GetFName() == TEXT("Conv_DoubleToString") ? Node : Convert;
		}
		const UEdGraphPin* In = Convert ? Convert->FindPin(TEXT("InDouble"), EGPD_Input) : nullptr;
		TestTrue(TEXT("the conversion reads the Y output"), In && In->LinkedTo.Num() == 1 && In->LinkedTo[0]->PinName == TEXT("Y"));
		const FString Dsl = Read(Blueprint, EntryScope(PinsEntry)).Dsl;
		TestTrue(FString::Printf(TEXT("the read names the Y output:\n%s"), *Dsl), Dsl.Contains(TEXT("(.y ")) || Dsl.Contains(TEXT("(_x _y")));
		if (WriteEntry(Blueprint, Dsl, TEXT("the read")))
		{
			TestEqualSensitive(TEXT("the read is stable"), Read(Blueprint, EntryScope(PinsEntry)).Dsl, Dsl);
		}
	});

	// Wiring a Select's enum index through the DSL rebuilds its options for that enum.
	It(TEXT("SelectEnumReconstructsAfterConnect"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("SelectEnum"));
		AddReasonVariable(Blueprint);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Doc = EntryDoc(TEXT("(`KismetSystemLibrary.PrintString` (select `/Script/Engine.EEndPlayReason` (`self.DslReason`) :`Destroyed` \"gone\" :`Quit` \"quit\"))"));
		if (!WriteEntry(Blueprint, Doc, TEXT("the select")))
		{
			return;
		}
		UK2Node_Select* Select = Cast<UK2Node_Select>(SoleOf(Blueprint, UK2Node_Select::StaticClass(), TEXT("written")));
		if (!Select)
		{
			return;
		}
		const UEnum* Enum = StaticEnum<EEndPlayReason::Type>();
		TestTrue(TEXT("the index pin takes the enum"), Select->GetIndexPin() && Select->GetIndexPin()->PinType.PinSubCategoryObject == Enum);
		TArray<UEdGraphPin*> Options;
		Select->GetOptionPins(Options);
		TestEqual(TEXT("one option per enum entry"), Options.Num(), Enum->NumEnums() - 1);
		const UEdGraphPin* Destroyed = Select->FindPin(TEXT("Destroyed"), EGPD_Input);
		TestEqualSensitive(TEXT("the Destroyed option holds its value"), Destroyed ? Destroyed->DefaultValue : FString(TEXT("<no pin>")), FString(TEXT("gone")));
		const FString Dsl = Read(Blueprint, EntryScope(PinsEntry)).Dsl;
		if (WriteEntry(Blueprint, Dsl, TEXT("the read")))
		{
			TestEqualSensitive(TEXT("the read is stable"), Read(Blueprint, EntryScope(PinsEntry)).Dsl, Dsl);
		}
	});

	// Redeclaring a function's outputs keeps its callers wired to the output that stays.
	It(TEXT("ReturnParamRecreateKeepsCallers"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("Returns"));
		AddOwnFunction(Blueprint, TEXT("DslPick"), TEXT("Test"));
		if (!TestEqualSensitive(TEXT("the function writes"), (Write(Blueprint, TEXT("(fn `DslPick`\n  (returns (Out :type Integer))\n  (return 1))\n"), TEXT("DslPick")), TakeError()), FString())
			|| !WriteEntry(Blueprint, EntryDoc(TEXT("(`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_IntToString` (`self.DslPick`)))")), TEXT("the caller")))
		{
			return;
		}
		auto CallerOut = [this, &Blueprint](const TCHAR* Step) -> const UEdGraphPin*
		{
			for (UEdGraphNode* Node : EventGraphOf(Blueprint).Nodes)
			{
				const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
				if (Call && Call->FunctionReference.GetMemberName() == TEXT("DslPick"))
				{
					return Node->FindPin(TEXT("Out"), EGPD_Output);
				}
			}
			AddError(FString::Printf(TEXT("%s: no call to DslPick"), Step));
			return nullptr;
		};
		const UEdGraphPin* Before = CallerOut(TEXT("written"));
		if (!TestTrue(TEXT("the caller's output is wired"), Before && Before->LinkedTo.Num() == 1))
		{
			return;
		}
		Write(Blueprint, TEXT("(fn `DslPick`\n  (returns (Out :type Integer) (Extra :type Boolean))\n  (return 1 true))\n"), TEXT("DslPick"));
		if (!TestEqualSensitive(TEXT("the outputs are redeclared"), TakeError(), FString()))
		{
			return;
		}
		const UEdGraphPin* After = CallerOut(TEXT("redeclared"));
		TestTrue(TEXT("the caller's output is still wired"), After && After->LinkedTo.Num() == 1 && !After->bOrphanedPin);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		TestEqual(TEXT("the Blueprint compiles"), static_cast<int32>(Blueprint.Status), static_cast<int32>(BS_UpToDate));
	});

	// A handler for the Blueprint's own dispatcher keeps the dispatcher's parameters when its entry is rewritten.
	It(TEXT("DispatcherHandlerKeepsSignature"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("Handler"));
		AddOwnDispatcher(Blueprint, TEXT("DslOnScored"));
		for (UEdGraph* Signature : Blueprint.DelegateSignatureGraphs)
		{
			for (UEdGraphNode* Node : Signature->Nodes)
			{
				if (UK2Node_FunctionEntry* Entry = Cast<UK2Node_FunctionEntry>(Node))
				{
					Entry->CreateUserDefinedPin(TEXT("Points"), IntType(), EGPD_Output);
				}
			}
		}
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(&Blueprint);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		auto Doc = [](const TCHAR* Text)
		{
			return FString::Printf(TEXT("(event `%s` :!signature `self.DslOnScored`\n  (params (Points))\n  (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_IntToString` Points))\n  %s)\n"),
				PinsEntry, *Print(Text));
		};
		for (const TCHAR* Text : { TEXT("first"), TEXT("second") })
		{
			if (!WriteEntry(Blueprint, Doc(Text), Text))
			{
				return;
			}
			const UK2Node_CustomEvent* Handler = Cast<UK2Node_CustomEvent>(SoleOf(Blueprint, UK2Node_CustomEvent::StaticClass(), Text));
			const UEdGraphPin* Points = Handler ? Handler->FindPin(TEXT("Points"), EGPD_Output) : nullptr;
			TestTrue(FString::Printf(TEXT("%s: the handler has the dispatcher's parameter, wired"), Text), Points && Points->LinkedTo.Num() == 1);
		}
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		TestEqual(TEXT("the Blueprint compiles"), static_cast<int32>(Blueprint.Status), static_cast<int32>(BS_UpToDate));
	});

	// Float arithmetic makes a real operator, a typed equality id writes, and self wires into a keyword argument.
	It(TEXT("FloatMathAndTypedEqual"), [this]()
	{
		UBlueprint& Maths = *Make(TEXT("Maths"));
		if (WriteEntry(Maths, EntryDoc(TEXT("(`self.SetActorTickInterval` (+ 1.5 2.5))")), TEXT("the float sum")))
		{
			ExpectRealOperatorWithoutConversion(*this, Maths);
		}
		UBlueprint& Blueprint = *Make(TEXT("Equal"));
		const FString Doc = EntryDoc(TEXT("(if (`KismetMathLibrary.EqualEqual_ObjectObject` self self)\n"
			"    (`KismetSystemLibrary.PrintString` :`InString` (`KismetSystemLibrary.GetDisplayName` :`Object` self)))"));
		if (!WriteEntry(Blueprint, Doc, TEXT("the equality")))
		{
			return;
		}
		TestEqual(TEXT("one typed object equality"), CountCallsTo(Blueprint, TEXT("EqualEqual_ObjectObject")), 1);
		const UEdGraphNode* Name = nullptr;
		for (UEdGraphNode* Node : EventGraphOf(Blueprint).Nodes)
		{
			const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
			Name = Call && Call->GetTargetFunction() && Call->GetTargetFunction()->GetFName() == TEXT("GetDisplayName") ? Node : Name;
		}
		const UEdGraphPin* Object = Name ? Name->FindPin(TEXT("Object"), EGPD_Input) : nullptr;
		TestTrue(TEXT("self is wired into the keyword argument"), Object && Object->LinkedTo.Num() == 1);
		// The typed equality reads as the operator token, which writes back the same function.
		const FString Dsl = Read(Blueprint, EntryScope(PinsEntry)).Dsl;
		if (WriteEntry(Blueprint, Dsl, TEXT("the read")))
		{
			TestEqual(TEXT("the rewrite keeps the typed object equality"), CountCallsTo(Blueprint, TEXT("EqualEqual_ObjectObject")), 1);
			TestEqualSensitive(TEXT("the read is stable"), Read(Blueprint, EntryScope(PinsEntry)).Dsl, Dsl);
		}
	});

	// A function spelled thread-safe is made thread-safe, reads back so, and a write that omits the keyword clears it.
	It(TEXT("ThreadSafeKeyword"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("ThreadSafe"));
		AddOwnFunction(Blueprint, TEXT("DslSafe"), TEXT("Test"));
		auto EntryOf = [&Blueprint]() -> UK2Node_FunctionEntry*
		{
			UEdGraph* Graph = FindFunctionGraph(Blueprint, TEXT("DslSafe"));
			for (UEdGraphNode* Node : Graph ? Graph->Nodes : TArray<TObjectPtr<UEdGraphNode>>())
			{
				if (UK2Node_FunctionEntry* Entry = Cast<UK2Node_FunctionEntry>(Node))
				{
					return Entry;
				}
			}
			return nullptr;
		};
		const FString Safe = TEXT("(fn `DslSafe` :threadsafe true\n  (`KismetMathLibrary.Abs` 1.0))\n");
		Write(Blueprint, Safe, TEXT("DslSafe"));
		if (!TestEqualSensitive(TEXT("the thread-safe function writes"), TakeError(), FString()) || !TestNotNull(TEXT("the entry"), EntryOf()))
		{
			return;
		}
		TestTrue(TEXT("the function is thread-safe"), EntryOf()->MetaData.bThreadSafe);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const UFunction* Compiled = Blueprint.GeneratedClass ? Blueprint.GeneratedClass->FindFunctionByName(TEXT("DslSafe")) : nullptr;
		TestTrue(TEXT("the compiled function carries the thread-safe flag"), Compiled && Compiled->HasMetaData(FBlueprintMetadata::MD_ThreadSafe));
		const FString Dsl = Read(Blueprint, TEXT("DslSafe")).Dsl;
		TestTrue(FString::Printf(TEXT("the read spells the keyword:\n%s"), *Dsl), Dsl.Contains(TEXT("(fn `DslSafe` :threadsafe true")));
		Write(Blueprint, TEXT("(fn `DslSafe`\n  (`KismetMathLibrary.Abs` 1.0))\n"), TEXT("DslSafe"));
		TestEqualSensitive(TEXT("the plain function writes"), TakeError(), FString());
		TestFalse(TEXT("omitting the keyword clears it"), EntryOf()->MetaData.bThreadSafe);
	});

	// Resetting a reused integer switch whose Default pin is off leaves a fresh node's cases, which are none.
	It(TEXT("SwitchWithoutDefaultResetsToFreshCases"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("SwitchNoDefault"));
		if (!WriteEntry(Blueprint, EntryDoc(FString::Printf(TEXT("(switch `int` (`KismetMathLibrary.RandomInteger` 3) (:`0` %s) (:`1` %s) (:`2` %s))"),
			*Print(TEXT("a")), *Print(TEXT("b")), *Print(TEXT("c")))), TEXT("the three cases")))
		{
			return;
		}
		UK2Node_SwitchInteger* Switch = Cast<UK2Node_SwitchInteger>(SoleOf(Blueprint, UK2Node_SwitchInteger::StaticClass(), TEXT("written")));
		if (!Switch)
		{
			return;
		}
		Switch->bHasDefaultPin = false;
		Switch->ReconstructNode();
		if (!TestEqual(TEXT("three cases"), DynamicPins(Switch).Num(), 3) || !TestNull(TEXT("and no Default pin"), Switch->GetDefaultPin()))
		{
			return;
		}
		UE::GraphDsl::BlueprintDsl::FBlueprintDslOps Ops;
		const UE::GraphDsl::BlueprintDsl::FBlueprintDslOpResult Reset = Ops.ResetNodeForReuse(Switch);
		TestTrue(FString::Printf(TEXT("the reset runs (%s)"), *Reset.Error), Reset.bSuccess);
		TestEqual(TEXT("no case pin is left, as on a fresh switch"), DynamicPins(Switch).Num(), 0);
	});

	// Resetting a reused DoOnce MultiInput sheds an extra input together with its paired output.
	It(TEXT("DoOnceMultiInputShedsPairedOutput"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("DoOnceMulti"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FGraphNodeCreator<UK2Node_DoOnceMultiInput> Creator(Graph);
		UK2Node_DoOnceMultiInput* Once = Creator.CreateNode(/*bSelectNewNode*/ false);
		Creator.Finalize();
		const auto CountPins = [Once](EEdGraphPinDirection Direction)
		{
			int32 Count = 0;
			for (const UEdGraphPin* Pin : Once->Pins)
			{
				Count += Pin && !Pin->bHidden && Pin->Direction == Direction && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec ? 1 : 0;
			}
			return Count;
		};
		const int32 FreshIns = CountPins(EGPD_Input);
		const int32 FreshOuts = CountPins(EGPD_Output);
		Once->AddInputPin();
		if (!TestEqual(TEXT("the added input"), CountPins(EGPD_Input), FreshIns + 1) || !TestEqual(TEXT("comes with an output"), CountPins(EGPD_Output), FreshOuts + 1))
		{
			return;
		}
		UE::GraphDsl::BlueprintDsl::FBlueprintDslOps Ops;
		const UE::GraphDsl::BlueprintDsl::FBlueprintDslOpResult Reset = Ops.ResetNodeForReuse(Once);
		TestTrue(FString::Printf(TEXT("the reset runs (%s)"), *Reset.Error), Reset.bSuccess);
		TestEqual(TEXT("the extra input is gone"), CountPins(EGPD_Input), FreshIns);
		TestEqual(TEXT("and so is its output"), CountPins(EGPD_Output), FreshOuts);
		TestNotNull(TEXT("the first input keeps its name"), Once->FindPin(TEXT("A In"), EGPD_Input));
		TestNotNull(TEXT("and so does the reset input"), Once->FindPin(TEXT("Reset In"), EGPD_Input));
	});
}
} // namespace BlueprintDslPinsTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
