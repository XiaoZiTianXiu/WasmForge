// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/WidgetSwitcher.h"
#include "EdGraphSchema_K2.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "MVVMBlueprintViewEvent.h"
#include "MVVMEditorSubsystem.h"
#include "UObject/Package.h"
#include "WidgetBlueprint.h"
#include "WidgetBlueprintFactory.h"

#if WITH_AUTOMATION_WORKER

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMVVMEventArgumentTest, "System.Plugins.MVVM.EventArgument", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMVVMEventArgumentTest::RunTest(const FString& Parameters)
{
	if (!TestNotNull(TEXT("GEditor"), GEditor) || !GEditor)
	{
		return false;
	}
	UMVVMEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>();
	if (!TestNotNull(TEXT("MVVM editor subsystem"), Subsystem) || !Subsystem)
	{
		return false;
	}

	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/MVVMEventArgumentTest_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UWidgetBlueprintFactory* Factory = NewObject<UWidgetBlueprintFactory>();
	Factory->ParentClass = UUserWidget::StaticClass();
	UWidgetBlueprint* WidgetBlueprint = Cast<UWidgetBlueprint>(Factory->FactoryCreateNew(UWidgetBlueprint::StaticClass(), Package, TEXT("WBP_EventArgument"), RF_Public | RF_Standalone | RF_Transactional, nullptr, GWarn));
	if (!TestNotNull(TEXT("Widget blueprint"), WidgetBlueprint))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		// The undo buffer still references the blueprint, so it is left to the garbage collector.
		Package->SetDirtyFlag(false);
		WidgetBlueprint->ClearFlags(RF_Public | RF_Standalone);
	};

	// OnVisibilityChanged => Switcher.SetActiveWidgetIndex(Index), and an int variable Count to bind Index to.
	UWidgetSwitcher* Switcher = WidgetBlueprint->WidgetTree->ConstructWidget<UWidgetSwitcher>(UWidgetSwitcher::StaticClass(), TEXT("Switcher"));
	Switcher->bIsVariable = true;
	WidgetBlueprint->WidgetTree->RootWidget = Switcher;
	FEdGraphPinType IntType;
	IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
	FBlueprintEditorUtils::AddMemberVariable(WidgetBlueprint, TEXT("Count"), IntType);
	FKismetEditorUtilities::CompileBlueprint(WidgetBlueprint, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipGarbageCollection);

	UMVVMBlueprintViewEvent* Event = Subsystem->AddEvent(WidgetBlueprint);
	if (!TestNotNull(TEXT("Event"), Event))
	{
		return false;
	}
	FString PathError;
	Subsystem->SetEventPath(Event, Subsystem->ResolvePropertyPath(WidgetBlueprint, nullptr, TEXT("OnVisibilityChanged"), PathError), false);
	Subsystem->SetEventDestinationPath(Event, Subsystem->ResolvePropertyPath(WidgetBlueprint, Switcher, TEXT("SetActiveWidgetIndex"), PathError));
	if (!TestNotNull(TEXT("Event wrapper graph: ") + PathError, Event->GetOrCreateWrapperGraph()))
	{
		return false;
	}

	auto SetLiteral = [Subsystem, WidgetBlueprint, Event](const TCHAR* PinName, const TCHAR* Value)
	{
		FText Error;
		return Subsystem->SetEventArgumentLiteral(WidgetBlueprint, Event, PinName, Value, Error);
	};
	auto GetSavedIndex = [Event]()
	{
		const FMVVMBlueprintPin* Pin = Event->GetPins().FindByPredicate([](const FMVVMBlueprintPin& Other) { return Other.GetId().ToString() == TEXT("Index"); });
		return Pin ? Pin->GetValueAsString(nullptr) : FString(TEXT("<no saved pin>"));
	};

	TestTrue(TEXT("Set Index"), SetLiteral(TEXT("Index"), TEXT("42")));
	TestEqual(TEXT("Index read-back"), GetSavedIndex(), FString(TEXT("42")));

	TestFalse(TEXT("Unknown pin is refused"), SetLiteral(TEXT("NoSuchPin"), TEXT("1")));
	TestFalse(TEXT("Invalid int is refused"), SetLiteral(TEXT("Index"), TEXT("abc")));
	TestEqual(TEXT("Refused value leaves the pin"), GetSavedIndex(), FString(TEXT("42")));

	// An empty value resets the pin to its default.
	TestTrue(TEXT("Reset Index"), SetLiteral(TEXT("Index"), TEXT("")));
	TestEqual(TEXT("Index read-back after reset"), GetSavedIndex(), FString(TEXT("0")));

	// Each change is one undo entry; setting the value a pin already has is a no-op.
	const int32 UndoQueueLength = GEditor->Trans->GetQueueLength();
	TestTrue(TEXT("Set Index to 1"), SetLiteral(TEXT("Index"), TEXT("1")));
	TestTrue(TEXT("Change Index to 2"), SetLiteral(TEXT("Index"), TEXT("2")));
	TestTrue(TEXT("Re-set Index to 2"), SetLiteral(TEXT("Index"), TEXT("2")));
	TestEqual(TEXT("Two undo entries"), GEditor->Trans->GetQueueLength(), UndoQueueLength + 2);

	TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
	TestEqual(TEXT("Index read-back after undo"), GetSavedIndex(), FString(TEXT("1")));

	const FName Index(TEXT("Index"));
	Subsystem->SetEventArgumentPath(Event, FMVVMBlueprintPinId(MakeArrayView(&Index, 1)), Subsystem->ResolvePropertyPath(WidgetBlueprint, nullptr, TEXT("Count"), PathError));
	TestFalse(TEXT("Pin bound to a path is refused"), SetLiteral(TEXT("Index"), TEXT("1")));

	// A sub-pin of a split struct pin: OnVisibilityChanged => SetRenderTranslation(Translation_X).
	UMVVMBlueprintViewEvent* SplitEvent = Subsystem->AddEvent(WidgetBlueprint);
	Subsystem->SetEventPath(SplitEvent, Subsystem->ResolvePropertyPath(WidgetBlueprint, nullptr, TEXT("OnVisibilityChanged"), PathError), false);
	Subsystem->SetEventDestinationPath(SplitEvent, Subsystem->ResolvePropertyPath(WidgetBlueprint, nullptr, TEXT("SetRenderTranslation"), PathError));
	const FName Translation(TEXT("Translation"));
	Subsystem->SplitPin(WidgetBlueprint, SplitEvent, FMVVMBlueprintPinId(MakeArrayView(&Translation, 1)));
	FText SplitError;
	TestTrue(TEXT("Set split sub-pin Translation_X"), Subsystem->SetEventArgumentLiteral(WidgetBlueprint, SplitEvent, TEXT("Translation_X"), TEXT("0.5"), SplitError));
	TArray<FString> SplitPinIds;
	FString SubPinValue = SplitError.ToString();
	for (const FMVVMBlueprintPin& Pin : SplitEvent->GetPins())
	{
		SplitPinIds.Add(Pin.GetId().ToString());
		SubPinValue = Pin.GetId().ToString() == TEXT("Translation_X") ? Pin.GetValueAsString(nullptr) : SubPinValue;
	}
	TestEqual(FString::Printf(TEXT("Translation_X read-back (pins: %s)"), *FString::Join(SplitPinIds, TEXT(", "))), SubPinValue, FString(TEXT("0.5")));

	return true;
}

#endif // WITH_AUTOMATION_WORKER
