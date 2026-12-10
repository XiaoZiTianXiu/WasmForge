// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "Bindings/ConversionLibraries/MVVMSlateBrushConversionLibrary.h"
#include "Blueprint/UserWidget.h"
#include "EdGraph/EdGraphPin.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "MVVMBlueprintView.h"
#include "MVVMBlueprintViewConversionFunction.h"
#include "MVVMEditorSubsystem.h"
#include "UObject/Package.h"
#include "WidgetBlueprint.h"
#include "WidgetBlueprintFactory.h"

#if WITH_AUTOMATION_WORKER

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMVVMConversionFunctionArgumentTest, "System.Plugins.MVVM.ConversionFunctionArgument", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMVVMConversionFunctionArgumentTest::RunTest(const FString& Parameters)
{
	UMVVMEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>() : nullptr;
	if (Subsystem == nullptr)
	{
		AddError(TEXT("MVVM editor subsystem is not available."));
		return false;
	}

	// Structural edits compile the blueprint, which reports the binding as having no source path.
	AddExpectedErrorPlain(TEXT("A source path is required, but not set."), EAutomationExpectedErrorFlags::Contains, 0);

	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/MVVMConversionFunctionArgumentTest_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UWidgetBlueprintFactory* Factory = NewObject<UWidgetBlueprintFactory>();
	Factory->ParentClass = UUserWidget::StaticClass();
	UWidgetBlueprint* WidgetBlueprint = Cast<UWidgetBlueprint>(Factory->FactoryCreateNew(UWidgetBlueprint::StaticClass(), Package, TEXT("WBP_ConversionArgument"), RF_Public | RF_Standalone | RF_Transactional, nullptr, GWarn));
	if (!TestNotNull(TEXT("Widget blueprint"), WidgetBlueprint) || !TestNotNull(TEXT("MVVM view"), Subsystem->RequestView(WidgetBlueprint)))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		// The undo buffer still references the blueprint, so it is left to the garbage collector.
		Package->SetDirtyFlag(false);
		WidgetBlueprint->ClearFlags(RF_Public | RF_Standalone);
	};

	// Conv_SetScalarParameter(Brush, ParameterName, Value): ParameterName is a name pin, Value a float pin.
	const FGuid BindingId = Subsystem->AddBinding(WidgetBlueprint).BindingId;
	// Undo restores the view's binding array, so the binding is looked up again after each edit.
	auto GetBinding = [Subsystem, WidgetBlueprint, BindingId]() { return Subsystem->GetView(WidgetBlueprint)->GetBinding(BindingId); };
	const UFunction* Function = UMVVMSlateBrushConversionLibrary::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UMVVMSlateBrushConversionLibrary, Conv_SetScalarParameter));
	Subsystem->SetSourceToDestinationConversionFunction(WidgetBlueprint, *GetBinding(), FMVVMBlueprintFunctionReference(WidgetBlueprint, Function));
	const UMVVMBlueprintViewConversionFunction* ConversionFunction = GetBinding()->Conversion.GetConversionFunction(true);
	if (!TestNotNull(TEXT("Conversion function"), ConversionFunction))
	{
		return false;
	}

	auto SetLiteral = [this, Subsystem, WidgetBlueprint, BindingId](const TCHAR* PinName, const TCHAR* Value)
	{
		FText Error;
		const bool bResult = Subsystem->SetConversionFunctionArgumentLiteral(WidgetBlueprint, BindingId, PinName, Value, true, Error);
		if (!bResult)
		{
			AddInfo(FString::Printf(TEXT("Set %s = '%s' refused: %s"), PinName, Value, *Error.ToString()));
		}
		return bResult;
	};
	// The literal ListWidgetViewBindings reports: the value saved on the conversion function.
	auto GetSavedLiteral = [ConversionFunction](const TCHAR* PinName)
	{
		const FMVVMBlueprintPin* Pin = ConversionFunction->GetPins().FindByPredicate([PinName](const FMVVMBlueprintPin& Other) { return Other.GetId().ToString() == PinName; });
		return Pin ? Pin->GetValueAsString(nullptr) : FString(TEXT("<no saved pin>"));
	};

	// Each change is one undo entry; setting the value a pin already has is a no-op.
	const int32 UndoQueueLength = GEditor->Trans->GetQueueLength();
	TestTrue(TEXT("Set ParameterName"), SetLiteral(TEXT("ParameterName"), TEXT("First")));
	TestTrue(TEXT("Change ParameterName"), SetLiteral(TEXT("ParameterName"), TEXT("Second")));
	TestTrue(TEXT("Re-set ParameterName"), SetLiteral(TEXT("ParameterName"), TEXT("Second")));
	TestEqual(TEXT("Two undo entries"), GEditor->Trans->GetQueueLength(), UndoQueueLength + 2);
	TestEqual(TEXT("Read-back"), GetSavedLiteral(TEXT("ParameterName")), FString(TEXT("Second")));

	TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
	TestEqual(TEXT("Read-back after undo"), GetSavedLiteral(TEXT("ParameterName")), FString(TEXT("First")));

	// An empty value resets the pin to its default.
	TestTrue(TEXT("Reset ParameterName"), SetLiteral(TEXT("ParameterName"), TEXT("")));
	const FName ParameterName(TEXT("ParameterName"));
	const UEdGraphPin* ParameterNamePin = Subsystem->GetConversionFunctionArgumentPin(WidgetBlueprint, *GetBinding(), FMVVMBlueprintPinId(MakeArrayView(&ParameterName, 1)), true);
	if (TestNotNull(TEXT("ParameterName pin"), ParameterNamePin))
	{
		TestEqual(TEXT("Read-back after reset"), GetSavedLiteral(TEXT("ParameterName")), ParameterNamePin->AutogeneratedDefaultValue);
	}

	TestFalse(TEXT("Unknown pin is refused"), SetLiteral(TEXT("NoSuchPin"), TEXT("1")));
	TestFalse(TEXT("Invalid float is refused"), SetLiteral(TEXT("Value"), TEXT("abc")));

	// A pin bound to a property path is refused until the path is removed, as the toolset's ClearConversionFunctionArgumentPath does.
	const FName Value(TEXT("Value"));
	const FMVVMBlueprintPinId ValuePinId(MakeArrayView(&Value, 1));
	FString PathError;
	const FMVVMBlueprintPropertyPath RenderOpacityPath = Subsystem->ResolvePropertyPath(WidgetBlueprint, nullptr, TEXT("RenderOpacity"), PathError);
	if (TestTrue(TEXT("RenderOpacity path resolved: ") + PathError, RenderOpacityPath.IsValid()))
	{
		Subsystem->SetPathForConversionFunctionArgument(WidgetBlueprint, *GetBinding(), ValuePinId, RenderOpacityPath, true);
		TestFalse(TEXT("Pin bound to a path is refused"), SetLiteral(TEXT("Value"), TEXT("1.0")));
		Subsystem->SetPathForConversionFunctionArgument(WidgetBlueprint, *GetBinding(), ValuePinId, FMVVMBlueprintPropertyPath(), true);
	}
	TestTrue(TEXT("Set Value"), SetLiteral(TEXT("Value"), TEXT("0.25")));
	TestEqual(TEXT("Value read-back"), GetSavedLiteral(TEXT("Value")), FString(TEXT("0.25")));

	return true;
}

#endif // WITH_AUTOMATION_WORKER
