// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/Image.h"
#include "Components/ListView.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/WidgetSwitcher.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "EdGraphSchema_K2.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "K2Node_CallFunction.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/PackageName.h"
#include "Misc/Optional.h"
#include "MVVMBlueprintPin.h"
#include "MVVMBlueprintView.h"
#include "MVVMBlueprintViewBinding.h"
#include "MVVMBlueprintViewCondition.h"
#include "MVVMBlueprintViewConversionFunction.h"
#include "MVVMBlueprintViewEvent.h"
#include "MVVMBlueprintViewModelContext.h"
#include "MVVMDeveloperProjectSettings.h"
#include "MVVMEditorSubsystem.h"
#include "MVVMPropertyPath.h"
#include "MVVMTestFlags.h"
#include "MVVMTestFixtures.h"
#include "MVVMToolset/MVVMToolset.h"
#include "PackageTools.h"
#include "ScopedTransaction.h"
#include "ToolsetRegistry/Tests/TestAssetSandbox.h"
#include "Serialization/ObjectWriter.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"
#include "Types/MVVMConditionOperation.h"
#include "Types/MVVMConversionFunctionValue.h"
#include "WidgetBlueprint.h"

#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/ScopeExit.h"

#include "AsyncFunctionResult/AsyncFunctionResultString.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

namespace MVVMToolSetTest
{
	// An AddExpectedError pattern for a tool error containing Message, which mustn't hold regex syntax. A plain Contains pattern
	// would also match the failure of an assertion that quotes the error ("Expected '...' to be true.") and so hide it.
	static FString ToolErrorPattern(const TCHAR* Message)
	{
		return FString::Printf(TEXT("^(?!Expected ')[\\s\\S]*%s"), Message);
	}
}

BEGIN_DEFINE_SPEC(FMVVMTest_WorkingPath,
	"AIAssistant.Toolsets.MVVM.WorkingPath", MVVMToolSetTest::Flags)
	TUniquePtr<FTestAssetSandbox> Sandbox;
	UWidgetBlueprint* WidgetBlueprint = nullptr;
	UBlueprint* ViewModel = nullptr;
	int32 TestCounter = 0;
	TUniquePtr<UE::ToolsetRegistry::FToolCallExceptionHandler> Handler;
END_DEFINE_SPEC(FMVVMTest_WorkingPath)

void FMVVMTest_WorkingPath::Define()
{
	// Shared by every test; each creates its assets under names no other test uses
	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FTestAssetSandbox>(TEXT("MVVMToolSetTest"));
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	BeforeEach([this]()
	{
		FString ViewModelName = FString::Printf(TEXT("VM_WorkingPath_%d"), TestCounter);
		ViewModel = UMVVMToolset::CreateViewModel(ViewModelName, Sandbox->Folder(), nullptr);
		FString WidgetBlueprintName = FString::Printf(TEXT("WWidgetBlueprint_WorkingPath_%d"), TestCounter++);
		WidgetBlueprint = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), WidgetBlueprintName);
		Handler = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
		
		if (IsValid(WidgetBlueprint) && IsValid(ViewModel))
		{
			UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModel->SkeletonGeneratedClass);
		}

		if (IsValid(ViewModel))
		{
			//Assumed ViewModel variables 
			UMVVMToolset::AddViewModelProperty(ViewModel, TEXT("Health"), TEXT("float"), TEXT(""));
		}
	});

	AfterEach([this]()
	{
		Handler.Reset();
		WidgetBlueprint = nullptr;
		ViewModel = nullptr;
	});

	// ---- CreateViewModel ----

	It("CreateViewModel returns non-null blueprint", [this]()
	{
		TestNotNull(TEXT("ViewModel created"), ViewModel);
	});

	It("CreateViewModel with native parent class succeeds", [this]()
	{
		FString Name = FString::Printf(TEXT("VM_CustomParent_%d"), TestCounter);
		UBlueprint* CustomViewModel = UMVVMToolset::CreateViewModel(Name, Sandbox->Folder(), UMVVMTestBaseViewModel::StaticClass());
		TestNotNull(TEXT("ViewModel created with custom parent"), CustomViewModel);
	});

	// ---- AddViewModelProperty ----

	It("AddViewModelProperty returns true for a valid float property", [this]()
	{
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(ViewModel))
		{
			AddInfo(TEXT("Skipped: [Invalid Test ViewModel Blueprint]"));
			return;
		}

		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::AddViewModelProperty(ViewModel, TEXT("Stamina"), TEXT("float"), TEXT(""));
		});
		TestTrue(TEXT("Property added"), Handler->GetException().IsEmpty());
	});

	It("AddViewModelProperty returns true for a valid bool property with default value", [this]()
	{
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(ViewModel))
		{
			AddInfo(TEXT("Skipped: [Invalid Test ViewModel Blueprint]"));
			return;
		}

		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::AddViewModelProperty(ViewModel, TEXT("bIsAlive"), TEXT("bool"), TEXT("true"));
		});
		TestTrue(TEXT("Bool property added"), Handler->GetException().IsEmpty());
	});

	It("AddViewModelProperty adds multiple distinct properties", [this]()
	{
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(ViewModel))
		{
			AddInfo(TEXT("Skipped: [Invalid Test ViewModel Blueprint]"));
			return;
		}

		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::AddViewModelProperty(ViewModel, TEXT("Stamina"), TEXT("float"), TEXT(""));
			UMVVMToolset::AddViewModelProperty(ViewModel, TEXT("Shield"),  TEXT("float"), TEXT(""));
		});
		TestTrue(TEXT("Properties added"), Handler->GetException().IsEmpty());
	});

	// ---- ListViewModels ----

	It("ListViewModels includes the created ViewModel", [this]()
	{
		TArray<UClass*> ViewModels = UMVVMToolset::ListViewModels(Sandbox->Folder());
		TestTrue(TEXT("At least one ViewModel found"), ViewModels.Num() > 0);
	});
	
	It("ListViewModels honors search path argument", [this]()
	{
		TArray<UClass*> ViewModels = UMVVMToolset::ListViewModels(TEXT("/Nonexistent/Path"));
		TestTrue(TEXT("No ViewModel found"), ViewModels.Num() == 0);
	});

	It("ListViewModels with empty search path returns all ViewModels", [this]()
	{
		TArray<UClass*> ViewModels = UMVVMToolset::ListViewModels(TEXT(""));
		TestTrue(TEXT("Non-empty result with empty search path"), ViewModels.Num() > 0);
	});

	It("ListViewModels with returns native ViewModels", [this]()
	{
		TArray<UClass*> ViewModels = UMVVMToolset::ListViewModels(TEXT(""));
		TestTrue(TEXT("Native ViewModel class in results"), ViewModels.Contains(UMVVMTestBaseViewModel::StaticClass()));
	});

	It("ListViewModels returns the generated class of Blueprint ViewModels, never the SKEL_ class", [this]()
	{
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(ViewModel) || !IsValid(ViewModel->GeneratedClass) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		TArray<UClass*> ViewModels = UMVVMToolset::ListViewModels(Sandbox->Folder());
		TestTrue(TEXT("Generated class in results"), ViewModels.Contains(ViewModel->GeneratedClass.Get()));
		TestFalse(TEXT("Skeleton class not in results"), ViewModels.Contains(ViewModel->SkeletonGeneratedClass.Get()));
		for (const UClass* Class : ViewModels)
		{
			TestFalse(FString::Printf(TEXT("'%s' is not a skeleton class"), *Class->GetName()), FKismetEditorUtilities::IsClassABlueprintSkeleton(Class));
			TestFalse(FString::Printf(TEXT("'%s' is not a stale class"), *Class->GetName()), Class->HasAnyClassFlags(CLASS_NewerVersionExists));
		}
	});

	It("AddViewModelToWidget registers the generated class when given the SKEL_ class", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->GeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		// BeforeEach passed the SkeletonGeneratedClass to AddViewModelToWidget
		TArray<UClass*> ViewModels = UMVVMToolset::ListWidgetViewModels(WidgetBlueprint);
		TestTrue(TEXT("Generated class registered on widget"), ViewModels.Contains(ViewModel->GeneratedClass.Get()));
		TestFalse(TEXT("Skeleton class not registered on widget"), ViewModels.Contains(ViewModel->SkeletonGeneratedClass.Get()));
	});

	It("CreateViewBinding binds a newly added ViewModel property without a manual compile", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->GeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString VM2Name = FString::Printf(TEXT("VM_BindUncompiled_%d"), TestCounter);
		UBlueprint* ViewModel2 = UMVVMToolset::CreateViewModel(VM2Name, Sandbox->Folder(), nullptr);
		if (!IsValid(ViewModel2) || !IsValid(ViewModel2->GeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Could not create second ViewModel]"));
			return;
		}

		// Use the classes an agent would get from ListViewModels: the generated classes, which don't
		// contain the newly added "Health" property until the ViewModel Blueprints are compiled.
		// Add the property after AddViewModelToWidget, which compiles the ViewModel, so both ViewModels
		// are out of date when CreateViewBinding is called (BeforeEach does the same for ViewModel).
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModel2->GeneratedClass);
		UMVVMToolset::AddViewModelProperty(ViewModel2, TEXT("Health"), TEXT("float"), TEXT(""));
		TestFalse(TEXT("Source ViewModel has uncompiled changes before binding"), ViewModel->IsUpToDate());
		TestFalse(TEXT("Destination ViewModel has uncompiled changes before binding"), ViewModel2->IsUpToDate());

		FGuid BindingId = UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("Health"), TEXT("Health"),
			ViewModel->GeneratedClass, ViewModel2->GeneratedClass,
			NAME_None);
		TestTrue(TEXT("Binding GUID is valid"), BindingId.IsValid());
		TestTrue(TEXT("Source ViewModel compiled on demand"), ViewModel->IsUpToDate());
		TestTrue(TEXT("Destination ViewModel compiled on demand"), ViewModel2->IsUpToDate());

		FKismetEditorUtilities::CompileBlueprint(WidgetBlueprint, EBlueprintCompileOptions::SkipSave);
		TestTrue(TEXT("Widget with the new binding compiles"), WidgetBlueprint->Status != BS_Error);
	});

	// ---- WidgetBlueprint with MVVM ----

	It("CreateTestWidgetBlueprintWithMVVM produces a valid blueprint", [this]()
	{
		TestNotNull(TEXT("Widget WidgetBlueprint created"), WidgetBlueprint);
	});

	// ---- AddViewModelToWidget ----

	It("AddViewModelToWidget makes the ViewModel visible via ListWidgetViewModels", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		if (!IsValid(WidgetBlueprint))
		{
			AddInfo(TEXT("Skipped: [Invalid Test Widget Blueprint]"));
			return;
		}

		// BeforeEach already called AddViewModelToWidget — verify it registered
		TArray<UClass*> ViewModels = UMVVMToolset::ListWidgetViewModels(WidgetBlueprint);
		TestTrue(TEXT("ViewModel visible on widget"), ViewModels.Num() > 0);
	});

	It("AddViewModelToWidget makes native ViewModel visible via ListWidgetViewModels", [this]()
	{
		FString FreshName = FString::Printf(TEXT("WWidgetBlueprint_NoVM_%d"), TestCounter);
		UWidgetBlueprint* FreshWidget = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), FreshName);
		TestNotNull(TEXT("Fresh widget created"), FreshWidget);
		if (!IsValid(FreshWidget))
		{
			AddInfo(TEXT("Skipped: [Could not create fresh widget]"));
			return;
		}

		UMVVMToolset::AddViewModelToWidget(FreshWidget, UMVVMTestBaseViewModel::StaticClass());

		TArray<UClass*> ViewModels = UMVVMToolset::ListWidgetViewModels(FreshWidget);
		TestTrue(TEXT("Native ViewModel on fresh widget"), ViewModels.Contains(UMVVMTestBaseViewModel::StaticClass()));
	});


	// ---- ListWidgetViewModels ----

	It("ListWidgetViewModels returns empty for widget with no ViewModels assigned", [this]()
	{
		FString FreshName = FString::Printf(TEXT("WWidgetBlueprint_NoVM_%d"), TestCounter);
		UWidgetBlueprint* FreshWidget = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), FreshName);
		TestNotNull(TEXT("Fresh widget created"), FreshWidget);
		if (!IsValid(FreshWidget))
		{
			AddInfo(TEXT("Skipped: [Could not create fresh widget]"));
			return;
		}

		TArray<UClass*> ViewModels = UMVVMToolset::ListWidgetViewModels(FreshWidget);
		TestEqual(TEXT("No ViewModels on fresh widget"), ViewModels.Num(), 0);
	});

	// ---- ListWidgetViewBindings ----

	It("ListWidgetViewBindings returns empty array on fresh blueprint", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		if (!IsValid(WidgetBlueprint))
		{
			AddInfo(TEXT("Skipped: [Invalid Test Widget Blueprint]"));
			return;
		}

		TArray<FMVVMViewBindingDescription> Bindings = UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint);
		TestEqual(TEXT("No bindings on fresh blueprint"), Bindings.Num(), 0);
	});

	// ---- CreateViewBinding ----

	It("CreateViewBinding returns a valid GUID", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString VM2Name = FString::Printf(TEXT("VM_BindDest_%d"), TestCounter);
		UBlueprint* ViewModel2 = UMVVMToolset::CreateViewModel(VM2Name, Sandbox->Folder(), nullptr);
		if (!IsValid(ViewModel2) || !IsValid(ViewModel2->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Could not create second ViewModel]"));
			return;
		}

		UMVVMToolset::AddViewModelProperty(ViewModel2, TEXT("Health"), TEXT("float"), TEXT(""));
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModel2->SkeletonGeneratedClass);

		FGuid BindingId = UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("Health"), TEXT("Health"),
			ViewModel->SkeletonGeneratedClass, ViewModel2->SkeletonGeneratedClass,
			NAME_None);
		TestTrue(TEXT("Binding GUID is valid"), BindingId.IsValid());
	});

	It("CreateViewBinding adds a binding visible via ListWidgetViewBindings", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString VM2Name = FString::Printf(TEXT("VM_BindDestList_%d"), TestCounter);
		UBlueprint* ViewModel2 = UMVVMToolset::CreateViewModel(VM2Name, Sandbox->Folder(), nullptr);
		if (!IsValid(ViewModel2) || !IsValid(ViewModel2->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Could not create second ViewModel]"));
			return;
		}
		UMVVMToolset::AddViewModelProperty(ViewModel2, TEXT("Health"), TEXT("float"), TEXT(""));
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModel2->SkeletonGeneratedClass);

		UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("Health"), TEXT("Health"),
			ViewModel->SkeletonGeneratedClass, ViewModel2->SkeletonGeneratedClass,
			NAME_None);

		TArray<FMVVMViewBindingDescription> Bindings = UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint);
		TestEqual(TEXT("One binding exists after create"), Bindings.Num(), 1);
	});

	It("CreateViewBinding ID matches what ListWidgetViewBindings reports", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString VM2Name = FString::Printf(TEXT("VM_BindIdCheck_%d"), TestCounter);
		UBlueprint* ViewModel2 = UMVVMToolset::CreateViewModel(VM2Name, Sandbox->Folder(), nullptr);
		if (!IsValid(ViewModel2) || !IsValid(ViewModel2->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Could not create second ViewModel]"));
			return;
		}
		UMVVMToolset::AddViewModelProperty(ViewModel2, TEXT("Health"), TEXT("float"), TEXT(""));
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModel2->SkeletonGeneratedClass);

		FGuid CreatedId = UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("Health"), TEXT("Health"),
			ViewModel->SkeletonGeneratedClass, ViewModel2->SkeletonGeneratedClass,
			NAME_None);

		TArray<FMVVMViewBindingDescription> Bindings = UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint);
		TestEqual(TEXT("One binding"), Bindings.Num(), 1);
		if (Bindings.Num() > 0)
		{
			TestEqual(TEXT("Binding IDs match"), Bindings[0].BindingId, CreatedId);
		}
	});

	It("CreateViewBinding without ConversionName keeps a direct binding between matching types", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString VM2Name = FString::Printf(TEXT("VM_BindTextDirect_%d"), TestCounter);
		UBlueprint* ViewModel2 = UMVVMToolset::CreateViewModel(VM2Name, Sandbox->Folder(), nullptr);
		if (!IsValid(ViewModel2) || !IsValid(ViewModel2->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Could not create second ViewModel]"));
			return;
		}
		UMVVMToolset::AddViewModelProperty(ViewModel, TEXT("Label"), TEXT("text"), TEXT(""));
		UMVVMToolset::AddViewModelProperty(ViewModel2, TEXT("Label"), TEXT("text"), TEXT(""));
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModel2->SkeletonGeneratedClass);

		FGuid BindingId = UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("Label"), TEXT("Label"),
			ViewModel->SkeletonGeneratedClass, ViewModel2->SkeletonGeneratedClass,
			NAME_None);
		TestTrue(TEXT("Binding GUID is valid"), BindingId.IsValid());

		TArray<FMVVMViewBindingDescription> Bindings = UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint);
		TestEqual(TEXT("One binding"), Bindings.Num(), 1);
		if (Bindings.Num() > 0)
		{
			TestTrue(TEXT("No conversion function inferred"), Bindings[0].SourceToDestinationConversion.FunctionName.IsEmpty());
			TestFalse(TEXT("Direct source path"), Bindings[0].SourcePath.IsEmpty());
		}
	});

	// Functions with more inputs also take the source (TextFromStringTable, Multiply_IntFloat), but their other inputs would
	// be left at their defaults.
	It("CreateViewBinding without ConversionName infers the one-input Conv_StringToText from string to text", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString VM2Name = FString::Printf(TEXT("VM_InferStringToText_%d"), TestCounter);
		UBlueprint* ViewModel2 = UMVVMToolset::CreateViewModel(VM2Name, Sandbox->Folder(), nullptr);
		if (!IsValid(ViewModel2) || !IsValid(ViewModel2->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Could not create second ViewModel]"));
			return;
		}
		UMVVMToolset::AddViewModelProperty(ViewModel, TEXT("PlayerName"), TEXT("string"), TEXT(""));
		UMVVMToolset::AddViewModelProperty(ViewModel2, TEXT("Label"), TEXT("text"), TEXT(""));
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModel2->SkeletonGeneratedClass);

		FGuid BindingId = UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("PlayerName"), TEXT("Label"),
			ViewModel->SkeletonGeneratedClass, ViewModel2->SkeletonGeneratedClass,
			NAME_None);
		TestTrue(TEXT("Binding GUID is valid"), BindingId.IsValid());

		TArray<FMVVMViewBindingDescription> Bindings = UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint);
		if (TestEqual(TEXT("One binding"), Bindings.Num(), 1))
		{
			TestEqual(TEXT("Inferred conversion function"), Bindings[0].SourceToDestinationConversion.FunctionName, FString(TEXT("Conv_StringToText")));
			const TArray<FMVVMViewBindingSource>& Sources = Bindings[0].SourceToDestinationConversion.Sources;
			if (TestEqual(TEXT("Conversion inputs"), Sources.Num(), 1))
			{
				TestTrue(FString::Printf(TEXT("Input reads PlayerName (%s)"), *Sources[0].Path), !Sources[0].bIsLiteralValue && Sources[0].Path.Contains(TEXT("PlayerName")));
			}
		}
	});

	// Conv_IntToText's other inputs have defaults, so they don't count; DailyMinutesToText also takes an int but is not a Conv_.
	It("CreateViewBinding without ConversionName infers Conv_IntToText from int to text, whose other inputs have defaults", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString VM2Name = FString::Printf(TEXT("VM_InferIntToText_%d"), TestCounter);
		UBlueprint* ViewModel2 = UMVVMToolset::CreateViewModel(VM2Name, Sandbox->Folder(), nullptr);
		if (!IsValid(ViewModel2) || !IsValid(ViewModel2->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Could not create second ViewModel]"));
			return;
		}
		UMVVMToolset::AddViewModelProperty(ViewModel, TEXT("Count"), TEXT("int"), TEXT(""));
		UMVVMToolset::AddViewModelProperty(ViewModel2, TEXT("Label"), TEXT("text"), TEXT(""));
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModel2->SkeletonGeneratedClass);

		FGuid BindingId = UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("Count"), TEXT("Label"),
			ViewModel->SkeletonGeneratedClass, ViewModel2->SkeletonGeneratedClass,
			NAME_None);
		TestTrue(TEXT("Binding GUID is valid"), BindingId.IsValid());

		TArray<FMVVMViewBindingDescription> Bindings = UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint);
		if (TestEqual(TEXT("One binding"), Bindings.Num(), 1))
		{
			TestEqual(TEXT("Inferred conversion function"), Bindings[0].SourceToDestinationConversion.FunctionName, FString(TEXT("Conv_IntToText")));
			const FMVVMViewBindingSource* Value = Bindings[0].SourceToDestinationConversion.Sources.FindByPredicate([](const FMVVMViewBindingSource& Source) { return Source.ArgumentName == TEXT("Value"); });
			TestTrue(TEXT("Value reads Count"), Value && !Value->bIsLiteralValue && Value->Path.Contains(TEXT("Count")));
		}
	});

	It("CreateViewBinding without ConversionName infers Conv_BoolToSlateVisibility from bool to a widget's Visibility", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		UWidget* Img = WidgetBlueprint->WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Img"));
		WidgetBlueprint->WidgetTree->RootWidget = Img;
		UMVVMToolset::AddViewModelProperty(ViewModel, TEXT("IsShown"), TEXT("bool"), TEXT(""));

		FGuid BindingId = UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("IsShown"), TEXT("Visibility"),
			ViewModel->SkeletonGeneratedClass, Img,
			NAME_None);
		TestTrue(TEXT("Binding GUID is valid"), BindingId.IsValid());

		TArray<FMVVMViewBindingDescription> Bindings = UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint);
		if (TestEqual(TEXT("One binding"), Bindings.Num(), 1))
		{
			TestEqual(TEXT("Inferred conversion function"), Bindings[0].SourceToDestinationConversion.FunctionName, FString(TEXT("Conv_BoolToSlateVisibility")));
			const FMVVMViewBindingSource* IsVisible = Bindings[0].SourceToDestinationConversion.Sources.FindByPredicate([](const FMVVMViewBindingSource& Source) { return Source.ArgumentName == TEXT("bIsVisible"); });
			TestTrue(TEXT("bIsVisible reads IsShown"), IsVisible && !IsVisible->bIsLiteralValue && IsVisible->Path.Contains(TEXT("IsShown")));
		}
	});

	// Conv_DoubleToText's RoundingMode has no C++ default, but an unconnected enum pin takes the enum's first value.
	It("CreateViewBinding without ConversionName infers Conv_DoubleToText from float to text, whose enum input needs no default", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString VM2Name = FString::Printf(TEXT("VM_InferFloatToText_%d"), TestCounter);
		UBlueprint* ViewModel2 = UMVVMToolset::CreateViewModel(VM2Name, Sandbox->Folder(), nullptr);
		if (!IsValid(ViewModel2) || !IsValid(ViewModel2->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Could not create second ViewModel]"));
			return;
		}
		UMVVMToolset::AddViewModelProperty(ViewModel2, TEXT("Label"), TEXT("text"), TEXT(""));
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModel2->SkeletonGeneratedClass);

		FGuid BindingId = UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("Health"), TEXT("Label"),
			ViewModel->SkeletonGeneratedClass, ViewModel2->SkeletonGeneratedClass,
			NAME_None);
		TestTrue(TEXT("Binding GUID is valid"), BindingId.IsValid());

		TArray<FMVVMViewBindingDescription> Bindings = UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint);
		if (TestEqual(TEXT("One binding"), Bindings.Num(), 1))
		{
			TestEqual(TEXT("Inferred conversion function"), Bindings[0].SourceToDestinationConversion.FunctionName, FString(TEXT("Conv_DoubleToText")));
			const FMVVMViewBindingSource* Value = Bindings[0].SourceToDestinationConversion.Sources.FindByPredicate([](const FMVVMViewBindingSource& Source) { return Source.ArgumentName == TEXT("Value"); });
			TestTrue(TEXT("Value reads Health"), Value && !Value->bIsLiteralValue && Value->Path.Contains(TEXT("Health")));
		}
	});

	// Conv_StringToInt also takes the string and sorts first by name, but its int32 result would cut an int64 short.
	It("CreateViewBinding without ConversionName infers Conv_StringToInt64 from string to int64, whose result is the destination's type", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString VM2Name = FString::Printf(TEXT("VM_InferStringToInt64_%d"), TestCounter);
		UBlueprint* ViewModel2 = UMVVMToolset::CreateViewModel(VM2Name, Sandbox->Folder(), nullptr);
		if (!IsValid(ViewModel2) || !IsValid(ViewModel2->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Could not create second ViewModel]"));
			return;
		}
		UMVVMToolset::AddViewModelProperty(ViewModel, TEXT("Digits"), TEXT("string"), TEXT(""));
		UMVVMToolset::AddViewModelProperty(ViewModel2, TEXT("Total"), TEXT("int64"), TEXT(""));
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModel2->SkeletonGeneratedClass);

		FGuid BindingId = UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("Digits"), TEXT("Total"),
			ViewModel->SkeletonGeneratedClass, ViewModel2->SkeletonGeneratedClass,
			NAME_None);
		TestTrue(TEXT("Binding GUID is valid"), BindingId.IsValid());

		TArray<FMVVMViewBindingDescription> Bindings = UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint);
		if (TestEqual(TEXT("One binding"), Bindings.Num(), 1))
		{
			TestEqual(TEXT("Inferred conversion function"), Bindings[0].SourceToDestinationConversion.FunctionName, FString(TEXT("Conv_StringToInt64")));
		}
	});

	It("CreateViewBinding without ConversionName infers no conversion when only functions with more inputs convert the types", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		// Conv_SetScalarParameter and Conv_SetScalarParameterMID take the float, but also a brush and a parameter name.
		UWidget* Img = WidgetBlueprint->WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Img"));
		WidgetBlueprint->WidgetTree->RootWidget = Img;

		// Otherwise an empty result would not show that the multi-input candidates were filtered out.
		const UMVVMEditorSubsystem* MVVMEditorSubsystem = GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>();
		const FProperty* HealthProperty = ViewModel->SkeletonGeneratedClass->FindPropertyByName(TEXT("Health"));
		const FProperty* BrushProperty = UImage::StaticClass()->FindPropertyByName(TEXT("Brush"));
		const bool bHasMultiInputCandidate = MVVMEditorSubsystem && HealthProperty && BrushProperty
			&& MVVMEditorSubsystem->GetConversionFunctions(WidgetBlueprint, HealthProperty, BrushProperty).ContainsByPredicate([](const UE::MVVM::FConversionFunctionValue& Function)
				{
					return Function.GetName().StartsWith(TEXT("Conv_SetScalarParameter"));
				});
		TestTrue(TEXT("Conv_SetScalarParameter is a candidate"), bHasMultiInputCandidate);

		FGuid BindingId = UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("Health"), TEXT("Brush"),
			ViewModel->SkeletonGeneratedClass, Img,
			NAME_None);
		TestTrue(TEXT("Binding GUID is valid"), BindingId.IsValid());

		TArray<FMVVMViewBindingDescription> Bindings = UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint);
		if (TestEqual(TEXT("One binding"), Bindings.Num(), 1))
		{
			TestTrue(TEXT("No conversion function inferred"), Bindings[0].SourceToDestinationConversion.FunctionName.IsEmpty());
		}
	});

	It("CreateViewBinding applies an explicit ConversionName between matching types", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		UMVVMEditorSubsystem* MVVMEditorSubsystem = GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>();
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass) || !IsValid(MVVMEditorSubsystem))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString VM2Name = FString::Printf(TEXT("VM_BindTextConv_%d"), TestCounter);
		UBlueprint* ViewModel2 = UMVVMToolset::CreateViewModel(VM2Name, Sandbox->Folder(), nullptr);
		if (!IsValid(ViewModel2) || !IsValid(ViewModel2->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Could not create second ViewModel]"));
			return;
		}
		UMVVMToolset::AddViewModelProperty(ViewModel, TEXT("Label"), TEXT("text"), TEXT(""));
		UMVVMToolset::AddViewModelProperty(ViewModel2, TEXT("Label"), TEXT("text"), TEXT(""));
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModel2->SkeletonGeneratedClass);

		// The available conversion functions depend on the project settings, so pick any FText -> FText one
		const FProperty* SourceProperty = ViewModel->SkeletonGeneratedClass->FindPropertyByName(TEXT("Label"));
		const FProperty* DestinationProperty = ViewModel2->SkeletonGeneratedClass->FindPropertyByName(TEXT("Label"));
		TestNotNull(TEXT("Source text property exists"), SourceProperty);
		TestNotNull(TEXT("Destination text property exists"), DestinationProperty);
		if (SourceProperty == nullptr || DestinationProperty == nullptr)
		{
			return;
		}

		FName ConversionName;
		for (const UE::MVVM::FConversionFunctionValue& ConversionFunction : MVVMEditorSubsystem->GetConversionFunctions(WidgetBlueprint, SourceProperty, DestinationProperty))
		{
			if (ConversionFunction.IsFunction())
			{
				ConversionName = ConversionFunction.GetFName();
				break;
			}
		}
		if (ConversionName.IsNone())
		{
			AddInfo(TEXT("Skipped: [No FText -> FText conversion function available in this project]"));
			return;
		}

		FGuid BindingId = UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("Label"), TEXT("Label"),
			ViewModel->SkeletonGeneratedClass, ViewModel2->SkeletonGeneratedClass,
			ConversionName);
		TestTrue(TEXT("Binding GUID is valid"), BindingId.IsValid());

		TArray<FMVVMViewBindingDescription> Bindings = UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint);
		TestEqual(TEXT("One binding"), Bindings.Num(), 1);
		if (Bindings.Num() > 0)
		{
			TestEqual(TEXT("Requested conversion function applied"), Bindings[0].SourceToDestinationConversion.FunctionName, ConversionName.ToString());
		}
	});

	It("Multiple CreateViewBinding calls each produce a unique binding", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString VM2Name = FString::Printf(TEXT("VM_BindUniq_%d"), TestCounter);
		UBlueprint* ViewModel2 = UMVVMToolset::CreateViewModel(VM2Name, Sandbox->Folder(), nullptr);
		if (!IsValid(ViewModel2) || !IsValid(ViewModel2->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Could not create second ViewModel]"));
			return;
		}
		UMVVMToolset::AddViewModelProperty(ViewModel2, TEXT("Health"), TEXT("float"), TEXT(""));
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModel2->SkeletonGeneratedClass);

		FGuid IdA = UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("Health"), TEXT("Health"),
			ViewModel->SkeletonGeneratedClass, ViewModel2->SkeletonGeneratedClass,
			NAME_None);
		FGuid IdB = UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("Health"), TEXT("Health"),
			ViewModel->SkeletonGeneratedClass, ViewModel2->SkeletonGeneratedClass,
			NAME_None);

		TestNotEqual(TEXT("Binding IDs are unique"), IdA, IdB);

		TArray<FMVVMViewBindingDescription> Bindings = UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint);
		TestEqual(TEXT("Two bindings exist"), Bindings.Num(), 2);
	});

	// ---- RemoveWidgetViewBinding ----

	It("RemoveWidgetViewBinding returns true and removes the binding", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString VM2Name = FString::Printf(TEXT("VM_RemoveTest_%d"), TestCounter);
		UBlueprint* ViewModel2 = UMVVMToolset::CreateViewModel(VM2Name, Sandbox->Folder(), nullptr);
		if (!IsValid(ViewModel2) || !IsValid(ViewModel2->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Could not create second ViewModel]"));
			return;
		}
		UMVVMToolset::AddViewModelProperty(ViewModel2, TEXT("Health"), TEXT("float"), TEXT(""));
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModel2->SkeletonGeneratedClass);

		FGuid BindingId = UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("Health"), TEXT("Health"),
			ViewModel->SkeletonGeneratedClass, ViewModel2->SkeletonGeneratedClass,
			NAME_None);

		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::RemoveWidgetViewBinding(WidgetBlueprint, BindingId);
		});
		TestTrue(TEXT("Remove raised no error"), Handler->GetException().IsEmpty());

		TArray<FMVVMViewBindingDescription> Bindings = UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint);
		TestEqual(TEXT("Binding list is empty after remove"), Bindings.Num(), 0);
	});

	It("RemoveWidgetViewBinding removes only the targeted binding", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString VM2Name = FString::Printf(TEXT("VM_RemoveSelective_%d"), TestCounter);
		UBlueprint* ViewModel2 = UMVVMToolset::CreateViewModel(VM2Name, Sandbox->Folder(), nullptr);
		if (!IsValid(ViewModel2) || !IsValid(ViewModel2->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Could not create second ViewModel]"));
			return;
		}
		UMVVMToolset::AddViewModelProperty(ViewModel2, TEXT("Health"), TEXT("float"), TEXT(""));
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModel2->SkeletonGeneratedClass);

		FGuid IdA = UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("Health"), TEXT("Health"),
			ViewModel->SkeletonGeneratedClass, ViewModel2->SkeletonGeneratedClass,
			NAME_None);
		FGuid IdB = UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("Health"), TEXT("Health"),
			ViewModel->SkeletonGeneratedClass, ViewModel2->SkeletonGeneratedClass,
			NAME_None);

		UMVVMToolset::RemoveWidgetViewBinding(WidgetBlueprint, IdA);

		TArray<FMVVMViewBindingDescription> Bindings = UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint);
		TestEqual(TEXT("One binding remains"), Bindings.Num(), 1);
		if (Bindings.Num() > 0)
		{
			TestEqual(TEXT("Remaining binding is IdB"), Bindings[0].BindingId, IdB);
		}
	});

	// ---- SetWidgetViewBindingEnabled ----

	It("SetWidgetViewBindingEnabled returns true and disables the targeted binding", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString VM2Name = FString::Printf(TEXT("VM_EnableDisable_%d"), TestCounter);
		UBlueprint* ViewModel2 = UMVVMToolset::CreateViewModel(VM2Name, Sandbox->Folder(), nullptr);
		if (!IsValid(ViewModel2) || !IsValid(ViewModel2->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Could not create second ViewModel]"));
			return;
		}
		UMVVMToolset::AddViewModelProperty(ViewModel2, TEXT("Health"), TEXT("float"), TEXT(""));
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModel2->SkeletonGeneratedClass);

		FGuid BindingId = UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("Health"), TEXT("Health"),
			ViewModel->SkeletonGeneratedClass, ViewModel2->SkeletonGeneratedClass,
			NAME_None);

		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::SetWidgetViewBindingEnabled(WidgetBlueprint, BindingId, /*bEnabled=*/false, /*bCompile=*/true);
		});
		TestTrue(TEXT("Set raised no error"), Handler->GetException().IsEmpty());

		TArray<FMVVMViewBindingDescription> Bindings = UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint);
		TestEqual(TEXT("One binding exists"), Bindings.Num(), 1);
		if (Bindings.Num() > 0)
		{
			TestFalse(TEXT("Binding disabled"), Bindings[0].bEnabled);
			TestTrue(TEXT("Binding still compiles"), Bindings[0].bCompile);
		}
	});

	It("SetWidgetViewBindingEnabled toggles the compile flag", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString VM2Name = FString::Printf(TEXT("VM_Compile_%d"), TestCounter);
		UBlueprint* ViewModel2 = UMVVMToolset::CreateViewModel(VM2Name, Sandbox->Folder(), nullptr);
		if (!IsValid(ViewModel2) || !IsValid(ViewModel2->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Could not create second ViewModel]"));
			return;
		}
		UMVVMToolset::AddViewModelProperty(ViewModel2, TEXT("Health"), TEXT("float"), TEXT(""));
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModel2->SkeletonGeneratedClass);

		FGuid BindingId = UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("Health"), TEXT("Health"),
			ViewModel->SkeletonGeneratedClass, ViewModel2->SkeletonGeneratedClass,
			NAME_None);

		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::SetWidgetViewBindingEnabled(WidgetBlueprint, BindingId, /*bEnabled=*/true, /*bCompile=*/false);
		});
		TestTrue(TEXT("Set raised no error"), Handler->GetException().IsEmpty());

		TArray<FMVVMViewBindingDescription> Bindings = UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint);
		TestEqual(TEXT("One binding exists"), Bindings.Num(), 1);
		if (Bindings.Num() > 0)
		{
			TestTrue(TEXT("Binding still enabled"), Bindings[0].bEnabled);
			TestFalse(TEXT("Binding excluded from compilation"), Bindings[0].bCompile);
		}
	});

	It("SetWidgetViewBindingEnabled can re-enable a previously disabled binding", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString VM2Name = FString::Printf(TEXT("VM_ReEnable_%d"), TestCounter);
		UBlueprint* ViewModel2 = UMVVMToolset::CreateViewModel(VM2Name, Sandbox->Folder(), nullptr);
		if (!IsValid(ViewModel2) || !IsValid(ViewModel2->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Could not create second ViewModel]"));
			return;
		}
		UMVVMToolset::AddViewModelProperty(ViewModel2, TEXT("Health"), TEXT("float"), TEXT(""));
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModel2->SkeletonGeneratedClass);

		FGuid BindingId = UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("Health"), TEXT("Health"),
			ViewModel->SkeletonGeneratedClass, ViewModel2->SkeletonGeneratedClass,
			NAME_None);

		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::SetWidgetViewBindingEnabled(WidgetBlueprint, BindingId, /*bEnabled=*/false, /*bCompile=*/false);
			UMVVMToolset::SetWidgetViewBindingEnabled(WidgetBlueprint, BindingId, /*bEnabled=*/true, /*bCompile=*/true);
		});
		TestTrue(TEXT("Re-enable raised no error"), Handler->GetException().IsEmpty());

		TArray<FMVVMViewBindingDescription> Bindings = UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint);
		TestEqual(TEXT("One binding exists"), Bindings.Num(), 1);
		if (Bindings.Num() > 0)
		{
			TestTrue(TEXT("Binding enabled again"), Bindings[0].bEnabled);
			TestTrue(TEXT("Binding compiles again"), Bindings[0].bCompile);
		}
	});

	It("SetWidgetViewBindingEnabled only affects the targeted binding", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString VM2Name = FString::Printf(TEXT("VM_EnableSelective_%d"), TestCounter);
		UBlueprint* ViewModel2 = UMVVMToolset::CreateViewModel(VM2Name, Sandbox->Folder(), nullptr);
		if (!IsValid(ViewModel2) || !IsValid(ViewModel2->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Could not create second ViewModel]"));
			return;
		}
		UMVVMToolset::AddViewModelProperty(ViewModel2, TEXT("Health"), TEXT("float"), TEXT(""));
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModel2->SkeletonGeneratedClass);

		FGuid IdA = UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("Health"), TEXT("Health"),
			ViewModel->SkeletonGeneratedClass, ViewModel2->SkeletonGeneratedClass,
			NAME_None);
		FGuid IdB = UMVVMToolset::CreateViewBinding(
			WidgetBlueprint,
			TEXT("Health"), TEXT("Health"),
			ViewModel->SkeletonGeneratedClass, ViewModel2->SkeletonGeneratedClass,
			NAME_None);

		UMVVMToolset::SetWidgetViewBindingEnabled(WidgetBlueprint, IdA, /*bEnabled=*/false, /*bCompile=*/false);

		TArray<FMVVMViewBindingDescription> Bindings = UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint);
		TestEqual(TEXT("Two bindings exist"), Bindings.Num(), 2);
		for (const FMVVMViewBindingDescription& Binding : Bindings)
		{
			if (Binding.BindingId == IdA)
			{
				TestFalse(TEXT("Target binding disabled"), Binding.bEnabled);
				TestFalse(TEXT("Target binding compile cleared"), Binding.bCompile);
			}
			else if (Binding.BindingId == IdB)
			{
				TestTrue(TEXT("Other binding still enabled"), Binding.bEnabled);
				TestTrue(TEXT("Other binding still compiles"), Binding.bCompile);
			}
		}
	});

	// ---- SetBindingMode ----

	It("SetBindingMode switches a binding to TwoWay", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		UWidget* Img = WidgetBlueprint->WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Img"));
		WidgetBlueprint->WidgetTree->RootWidget = Img;

		FGuid Id = UMVVMToolset::CreateViewBinding(WidgetBlueprint, TEXT("Health"), TEXT("RenderOpacity"), ViewModel->SkeletonGeneratedClass, Img, NAME_None);
		TestTrue(TEXT("binding created"), Id.IsValid());

		Handler->CaptureErrorsIn([&]()
		{
			TestTrue(TEXT("mode set"), UMVVMToolset::SetBindingMode(WidgetBlueprint, Id, EMVVMBindingMode::TwoWay));
		});
		TestTrue(TEXT("Set raised no error"), Handler->GetException().IsEmpty());

		TArray<FMVVMViewBindingDescription> Bindings = UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint);
		TestEqual(TEXT("One binding exists"), Bindings.Num(), 1);
		if (Bindings.Num() > 0)
		{
			TestEqual(TEXT("Binding mode is TwoWay"), Bindings[0].BindingType, EMVVMBindingMode::TwoWay);
		}
	});

	// ---- ListBindableWidgetProperties ----

	It("ListBindableWidgetProperties lists a known property on a widget", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		if (!IsValid(WidgetBlueprint))
		{
			AddInfo(TEXT("Skipped: [Invalid Test Widget Blueprint]"));
			return;
		}

		UWidget* Img = WidgetBlueprint->WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Img"));
		WidgetBlueprint->WidgetTree->RootWidget = Img;

		TArray<FString> Properties;
		Handler->CaptureErrorsIn([&]()
		{
			Properties = UMVVMToolset::ListBindableWidgetProperties(WidgetBlueprint, Img);
		});
		TestTrue(TEXT("List raised no error"), Handler->GetException().IsEmpty());
		TestTrue(TEXT("RenderOpacity is a bindable property"), Properties.Contains(TEXT("RenderOpacity")));
	});

	// ---- ListClassBindableFields ----

	It("ListClassBindableFields matches the fixture ViewModel's known fields exactly", [this]()
	{
		FMVVMBindableFieldListResult Result;
		Handler->CaptureErrorsIn([&]()
		{
			Result = UMVVMToolset::ListClassBindableFields(UMVVMTestBindableFieldsViewModel::StaticClass(), nullptr);
		});
		TestTrue(TEXT("List raised no error"), Handler->GetException().IsEmpty());

		auto FindField = [&Result](const TCHAR* FieldName) -> const FMVVMBindableFieldDescription*
		{
			return Result.Fields.FindByPredicate([FieldName](const FMVVMBindableFieldDescription& Field)
			{
				return Field.FieldName == FieldName;
			});
		};

		// UMVVMViewModelBase/UObject may also contribute inherited bindable fields (GetAvailableBindings
		// iterates with IncludeSuper) -- this test only asserts the fixture's own three fields match exactly,
		// rather than asserting Fields.Num() == 3.
		const FMVVMBindableFieldDescription* PlainFloatField = FindField(TEXT("PlainFloat"));
		if (TestNotNull(TEXT("PlainFloat found"), PlainFloatField))
		{
			TestEqual(TEXT("PlainFloat type"), PlainFloatField->FieldType, FString(TEXT("float")));
			TestTrue(TEXT("PlainFloat is readable"), PlainFloatField->bIsReadable);
			TestTrue(TEXT("PlainFloat is writable"), PlainFloatField->bIsWritable);
			TestFalse(TEXT("PlainFloat has no notify"), PlainFloatField->bHasNotify);
			TestFalse(TEXT("PlainFloat is not private"), PlainFloatField->bIsPrivate);
			TestFalse(TEXT("PlainFloat is not protected"), PlainFloatField->bIsProtected);
			TestTrue(TEXT("PlainFloat has no function argument type"), PlainFloatField->FunctionArgumentType.IsEmpty());
			TestTrue(TEXT("PlainFloat has no function return type"), PlainFloatField->FunctionReturnType.IsEmpty());
		}

		const FMVVMBindableFieldDescription* NotifyTextField = FindField(TEXT("NotifyText"));
		if (TestNotNull(TEXT("NotifyText found"), NotifyTextField))
		{
			TestEqual(TEXT("NotifyText type"), NotifyTextField->FieldType, FString(TEXT("FText")));
			TestTrue(TEXT("NotifyText is readable"), NotifyTextField->bIsReadable);
			TestTrue(TEXT("NotifyText is writable"), NotifyTextField->bIsWritable);
			TestTrue(TEXT("NotifyText has notify"), NotifyTextField->bHasNotify);
		}

		const FMVVMBindableFieldDescription* WriteOnlyBoolField = FindField(TEXT("SetWriteOnlyBool"));
		if (TestNotNull(TEXT("SetWriteOnlyBool found"), WriteOnlyBoolField))
		{
			TestEqual(TEXT("SetWriteOnlyBool type"), WriteOnlyBoolField->FieldType, FString(TEXT("bool")));
			TestFalse(TEXT("SetWriteOnlyBool is not readable"), WriteOnlyBoolField->bIsReadable);
			TestTrue(TEXT("SetWriteOnlyBool is writable"), WriteOnlyBoolField->bIsWritable);
			TestFalse(TEXT("SetWriteOnlyBool has no notify"), WriteOnlyBoolField->bHasNotify);
			TestEqual(TEXT("SetWriteOnlyBool function argument type"), WriteOnlyBoolField->FunctionArgumentType, FString(TEXT("bool")));
			TestTrue(TEXT("SetWriteOnlyBool has no function return type"), WriteOnlyBoolField->FunctionReturnType.IsEmpty());
		}

		TestEqual(TEXT("AvailableFieldCount matches Fields.Num()"), Result.AvailableFieldCount, Result.Fields.Num());
	});

	It("ListClassBindableFields does not crash on a non-MVVM-relevant class", [this]()
	{
		FMVVMBindableFieldListResult Result;
		Handler->CaptureErrorsIn([&]()
		{
			Result = UMVVMToolset::ListClassBindableFields(AActor::StaticClass(), nullptr);
		});
		TestTrue(TEXT("List raised no error"), Handler->GetException().IsEmpty());

		for (const FMVVMBindableFieldDescription& Field : Result.Fields)
		{
			TestFalse(FString::Printf(TEXT("%s has no notify (AActor has no INotifyFieldValueChanged)"), *Field.FieldName), Field.bHasNotify);
		}
	});

	It("ListClassBindableFields reports bIsPrivate/bIsProtected on native access-restricted fields visible to a full-access AccessorClass", [this]()
	{
		// Self-accessor grants full access, so the private/protected fields show up here too.
		FMVVMBindableFieldListResult Result;
		Handler->CaptureErrorsIn([&]()
		{
			Result = UMVVMToolset::ListClassBindableFields(UMVVMTestBindableFieldsViewModel::StaticClass(), UMVVMTestBindableFieldsViewModel::StaticClass());
		});
		TestTrue(TEXT("List raised no error"), Handler->GetException().IsEmpty());

		auto FindField = [&Result](const TCHAR* FieldName) -> const FMVVMBindableFieldDescription*
		{
			return Result.Fields.FindByPredicate([FieldName](const FMVVMBindableFieldDescription& Field)
			{
				return Field.FieldName == FieldName;
			});
		};

		const FMVVMBindableFieldDescription* PrivateField = FindField(TEXT("PrivateFloat"));
		if (TestNotNull(TEXT("PrivateFloat found"), PrivateField))
		{
			TestTrue(TEXT("PrivateFloat is private"), PrivateField->bIsPrivate);
			TestFalse(TEXT("PrivateFloat is not protected"), PrivateField->bIsProtected);
		}

		const FMVVMBindableFieldDescription* ProtectedField = FindField(TEXT("ProtectedFloat"));
		if (TestNotNull(TEXT("ProtectedFloat found"), ProtectedField))
		{
			TestFalse(TEXT("ProtectedFloat is not private"), ProtectedField->bIsPrivate);
			TestTrue(TEXT("ProtectedFloat is protected"), ProtectedField->bIsProtected);
		}
	});

	// ---- ListPropertyPathBindableFields ----

	It("ListPropertyPathBindableFields resolves a plain widget property path", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		if (!IsValid(WidgetBlueprint))
		{
			AddInfo(TEXT("Skipped: [Invalid Test Widget Blueprint]"));
			return;
		}

		UWidget* Img = WidgetBlueprint->WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Img"));
		WidgetBlueprint->WidgetTree->RootWidget = Img;

		FMVVMBindableFieldListResult Result;
		Handler->CaptureErrorsIn([&]()
		{
			Result = UMVVMToolset::ListPropertyPathBindableFields(WidgetBlueprint, TEXT("RenderOpacity"), Img);
		});
		TestTrue(TEXT("List raised no error"), Handler->GetException().IsEmpty());

		TestEqual(TEXT("Exactly one field resolved"), Result.Fields.Num(), 1);
		if (Result.Fields.Num() == 1)
		{
			const FMVVMBindableFieldDescription& Field = Result.Fields[0];
			TestEqual(TEXT("Field name"), Field.FieldName, FString(TEXT("RenderOpacity")));
			TestEqual(TEXT("Field type"), Field.FieldType, FString(TEXT("float")));
			TestTrue(TEXT("RenderOpacity is readable"), Field.bIsReadable);
			TestTrue(TEXT("RenderOpacity is writable"), Field.bIsWritable);
			TestFalse(TEXT("RenderOpacity has no notify"), Field.bHasNotify);
			TestFalse(TEXT("RenderOpacity is not private"), Field.bIsPrivate);
			// RenderOpacity really is protected: in Widget.h.
			TestTrue(TEXT("RenderOpacity is protected"), Field.bIsProtected);
			TestTrue(TEXT("RenderOpacity has no function argument type"), Field.FunctionArgumentType.IsEmpty());
			TestTrue(TEXT("RenderOpacity has no function return type"), Field.FunctionReturnType.IsEmpty());
		}
		TestEqual(TEXT("AvailableFieldCount matches Fields.Num()"), Result.AvailableFieldCount, Result.Fields.Num());
	});

	It("ListPropertyPathBindableFields resolves a struct-nested property path and still populates FieldType", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		if (!IsValid(WidgetBlueprint))
		{
			AddInfo(TEXT("Skipped: [Invalid Test Widget Blueprint]"));
			return;
		}

		// "ColorAndOpacity.R" resolves through UImage::ColorAndOpacity (an FLinearColor-typed FStructProperty)
		// into FLinearColor's own reflected "R" float property -- a genuine, reachable multi-segment path into
		// a struct, per UE::MVVM::Private::FindFieldChainFromPath's own struct-descent branch (walks into
		// FStructProperty::Struct for a non-leaf segment). The leaf field's GetOwner() is FLinearColor's
		// UScriptStruct, not a UClass, which is exactly the shape that used to silently lose FieldType.
		UWidget* Img = WidgetBlueprint->WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Img"));
		WidgetBlueprint->WidgetTree->RootWidget = Img;

		FMVVMBindableFieldListResult Result;
		Handler->CaptureErrorsIn([&]()
		{
			Result = UMVVMToolset::ListPropertyPathBindableFields(WidgetBlueprint, TEXT("ColorAndOpacity.R"), Img);
		});
		TestTrue(TEXT("List raised no error"), Handler->GetException().IsEmpty());

		TestEqual(TEXT("Exactly one field resolved"), Result.Fields.Num(), 1);
		if (Result.Fields.Num() == 1)
		{
			const FMVVMBindableFieldDescription& Field = Result.Fields[0];
			TestEqual(TEXT("Field name"), Field.FieldName, FString(TEXT("R")));
			TestEqual(TEXT("Struct-nested leaf's FieldType is populated"), Field.FieldType, FString(TEXT("float")));
			TestTrue(TEXT("R is readable"), Field.bIsReadable);
			TestTrue(TEXT("R is writable"), Field.bIsWritable);
		}
	});

	It("ListPropertyPathBindableFields resolves a function-backed setter field", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		if (!IsValid(WidgetBlueprint))
		{
			AddInfo(TEXT("Skipped: [Invalid Test Widget Blueprint]"));
			return;
		}

		// UWidget::SetVisibility is a genuine setter-only function-backed field (single argument, void
		// return, no matching zero-arg "SetVisibility" property) reachable from the standard widget fixture,
		// without needing Phase 1's UMVVMTestBindableFieldsViewModel class-based fixture.
		UWidget* Img = WidgetBlueprint->WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Img"));
		WidgetBlueprint->WidgetTree->RootWidget = Img;

		FMVVMBindableFieldListResult Result;
		Handler->CaptureErrorsIn([&]()
		{
			Result = UMVVMToolset::ListPropertyPathBindableFields(WidgetBlueprint, TEXT("SetVisibility"), Img);
		});
		TestTrue(TEXT("List raised no error"), Handler->GetException().IsEmpty());

		TestEqual(TEXT("Exactly one field resolved"), Result.Fields.Num(), 1);
		if (Result.Fields.Num() == 1)
		{
			const FMVVMBindableFieldDescription& Field = Result.Fields[0];
			TestEqual(TEXT("Field name"), Field.FieldName, FString(TEXT("SetVisibility")));
			TestFalse(TEXT("SetVisibility is not readable"), Field.bIsReadable);
			TestTrue(TEXT("SetVisibility is writable"), Field.bIsWritable);
			TestFalse(TEXT("SetVisibility has no function argument type"), Field.FunctionArgumentType.IsEmpty());
			TestTrue(TEXT("SetVisibility has no function return type (void setter)"), Field.FunctionReturnType.IsEmpty());
		}
	});

	It("ListPropertyPathBindableFields resolves a Blueprint-generated ViewModel property path", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel))
		{
			AddInfo(TEXT("Skipped: [Invalid Test Widget Blueprint or ViewModel]"));
			return;
		}

		// Regression coverage: FMVVMBlueprintPropertyPath::GetFields(SelfContext) can silently return a
		// null-property leaf field for a Blueprint-generated class member (e.g. this Blueprint ViewModel's
		// "Health" property, added via AddViewModelProperty) on a freshly-resolved, not-yet-stored path --
		// GetCompleteFields(WidgetBlueprint) is the mechanism proven correct for this case (see
		// ListPropertyPathBindableFields's own implementation comment). Context here is the ViewModel's
		// registered UClass, matching CreateViewBinding's own ViewModel-as-UClass context contract.
		FMVVMBindableFieldListResult Result;
		Handler->CaptureErrorsIn([&]()
		{
			Result = UMVVMToolset::ListPropertyPathBindableFields(WidgetBlueprint, TEXT("Health"), ViewModel->SkeletonGeneratedClass);
		});
		TestTrue(TEXT("List raised no error"), Handler->GetException().IsEmpty());

		TestEqual(TEXT("Exactly one field resolved"), Result.Fields.Num(), 1);
		if (Result.Fields.Num() == 1)
		{
			const FMVVMBindableFieldDescription& Field = Result.Fields[0];
			TestEqual(TEXT("Field name"), Field.FieldName, FString(TEXT("Health")));
			TestEqual(TEXT("Field type"), Field.FieldType, FString(TEXT("float")));
			TestTrue(TEXT("Health is readable"), Field.bIsReadable);
			TestTrue(TEXT("Health is writable"), Field.bIsWritable);
			TestTrue(TEXT("Health has notify (AddViewModelProperty always tags FieldNotify)"), Field.bHasNotify);
		}
	});

	It("ListPropertyPathBindableFields returns an empty, non-error result for an unresolvable path", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		if (!IsValid(WidgetBlueprint))
		{
			AddInfo(TEXT("Skipped: [Invalid Test Widget Blueprint]"));
			return;
		}

		FMVVMBindableFieldListResult Result;
		Handler->CaptureErrorsIn([&]()
		{
			Result = UMVVMToolset::ListPropertyPathBindableFields(WidgetBlueprint, TEXT("__NoSuchProperty"), nullptr);
		});
		TestTrue(TEXT("Unresolvable path raises no error"), Handler->GetException().IsEmpty());
		TestEqual(TEXT("No fields for unresolvable path"), Result.Fields.Num(), 0);
		TestEqual(TEXT("AvailableFieldCount is zero for unresolvable path"), Result.AvailableFieldCount, 0);
		TestFalse(TEXT("ErrorMessage carries the resolution failure reason"), Result.ErrorMessage.IsEmpty());
	});

	It("ListPropertyPathBindableFields reports bIsPrivate and bIsProtected for native access-restricted fields", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		if (!IsValid(WidgetBlueprint))
		{
			AddInfo(TEXT("Skipped: [Invalid Test Widget Blueprint]"));
			return;
		}

		// No accessor gating here, so both resolve regardless.
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, UMVVMTestBindableFieldsViewModel::StaticClass());

		FMVVMBindableFieldListResult PrivateResult;
		Handler->CaptureErrorsIn([&]()
		{
			PrivateResult = UMVVMToolset::ListPropertyPathBindableFields(WidgetBlueprint, TEXT("PrivateFloat"), UMVVMTestBindableFieldsViewModel::StaticClass());
		});
		TestTrue(TEXT("List raised no error"), Handler->GetException().IsEmpty());
		TestEqual(TEXT("PrivateFloat resolved"), PrivateResult.Fields.Num(), 1);
		if (PrivateResult.Fields.Num() == 1)
		{
			TestTrue(TEXT("PrivateFloat is private"), PrivateResult.Fields[0].bIsPrivate);
			TestFalse(TEXT("PrivateFloat is not protected"), PrivateResult.Fields[0].bIsProtected);
		}

		FMVVMBindableFieldListResult ProtectedResult;
		Handler->CaptureErrorsIn([&]()
		{
			ProtectedResult = UMVVMToolset::ListPropertyPathBindableFields(WidgetBlueprint, TEXT("ProtectedFloat"), UMVVMTestBindableFieldsViewModel::StaticClass());
		});
		TestTrue(TEXT("List raised no error"), Handler->GetException().IsEmpty());
		TestEqual(TEXT("ProtectedFloat resolved"), ProtectedResult.Fields.Num(), 1);
		if (ProtectedResult.Fields.Num() == 1)
		{
			TestFalse(TEXT("ProtectedFloat is not private"), ProtectedResult.Fields[0].bIsPrivate);
			TestTrue(TEXT("ProtectedFloat is protected"), ProtectedResult.Fields[0].bIsProtected);
		}
	});

	// ---- ListBindingConversionOptions ----

	It("ListBindingConversionOptions finds only type-matching, allowlisted conversion functions", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		if (!IsValid(WidgetBlueprint))
		{
			AddInfo(TEXT("Skipped: [Invalid Test Widget Blueprint]"));
			return;
		}

		// PlainFloat (float) -> NotifyText (FText) requires a real, allowlisted conversion function (e.g.
		// UKismetTextLibrary::Conv_DoubleToText, a BlueprintFunctionLibrary function -- allowlisted per this
		// project's actual DefaultModelViewViewModel.ini ConversionFunctionFilter=AllowedList).
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, UMVVMTestBindableFieldsViewModel::StaticClass());

		FMVVMBindingConversionResult Result;
		Handler->CaptureErrorsIn([&]()
		{
			Result = UMVVMToolset::ListBindingConversionOptions(
				WidgetBlueprint,
				TEXT("PlainFloat"), TEXT("NotifyText"),
				UMVVMTestBindableFieldsViewModel::StaticClass(), UMVVMTestBindableFieldsViewModel::StaticClass());
		});
		TestTrue(TEXT("List raised no error"), Handler->GetException().IsEmpty());
		TestTrue(TEXT("Both paths resolved, so ErrorMessage is empty"), Result.ErrorMessage.IsEmpty());

		TestTrue(TEXT("At least one allowlisted float-to-FText conversion option found"), Result.ConversionOptions.Num() > 0);
		bool bFoundAtLeastOneFunctionBackedOption = false;
		for (const FMVVMConversionOptionDescription& Option : Result.ConversionOptions)
		{
			TestFalse(TEXT("Option has a name"), Option.Name.IsEmpty());
			TestFalse(TEXT("Option has a display name"), Option.DisplayName.IsEmpty());
			if (Option.bIsFunction)
			{
				bFoundAtLeastOneFunctionBackedOption = true;
				// Verifies type-match exclusivity, not just non-emptiness: GetConversionFunctions filters via
				// ArePropertiesCompatible (not exact type equality), so a widening-compatible argument type
				// (e.g. "double" for a "float" source) is a real, valid match -- not exact-type equality --
				// while the return type must still land on the destination's own exact type (FText), since
				// nothing else could serve as this destination's value. A mismatched, non-numeric argument
				// type (e.g. "FText" or "bool") or a non-FText return type leaking through would mean the
				// type filter isn't actually being applied.
				TestTrue(FString::Printf(TEXT("Function-backed option's expected argument type ('%s') is numeric-compatible with the float source"), *Option.ExpectedArgumentType),
					Option.ExpectedArgumentType == TEXT("float") || Option.ExpectedArgumentType == TEXT("double") || Option.ExpectedArgumentType == TEXT("int32") || Option.ExpectedArgumentType == TEXT("int64"));
				TestEqual(TEXT("Function-backed option's expected return type matches the FText destination"), Option.ExpectedReturnType, FString(TEXT("FText")));
			}
		}
		TestTrue(TEXT("At least one function-backed option was found to type-check"), bFoundAtLeastOneFunctionBackedOption);
		TestEqual(TEXT("AvailableConversionOptionCount matches ConversionOptions.Num()"), Result.AvailableConversionOptionCount, Result.ConversionOptions.Num());
	});

	It("ListBindingConversionOptions reports direct compatibility for matching float types", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString VM2Name = FString::Printf(TEXT("VM_ConversionDirect_%d"), TestCounter);
		UBlueprint* ViewModel2 = UMVVMToolset::CreateViewModel(VM2Name, Sandbox->Folder(), nullptr);
		if (!IsValid(ViewModel2) || !IsValid(ViewModel2->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Could not create second ViewModel]"));
			return;
		}
		UMVVMToolset::AddViewModelProperty(ViewModel2, TEXT("Health"), TEXT("float"), TEXT(""));
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModel2->SkeletonGeneratedClass);

		FMVVMBindingConversionResult Result;
		Handler->CaptureErrorsIn([&]()
		{
			Result = UMVVMToolset::ListBindingConversionOptions(
				WidgetBlueprint,
				TEXT("Health"), TEXT("Health"),
				ViewModel->SkeletonGeneratedClass, ViewModel2->SkeletonGeneratedClass);
		});
		TestTrue(TEXT("List raised no error"), Handler->GetException().IsEmpty());

		// bDirectlyCompatible is the dedicated "no conversion needed" signal (FR4) -- distinguishing this case
		// from an unbridgeable pair does not require ConversionOptions to be empty. Per design Decision 5,
		// ConversionOptions is always computed independently regardless of bDirectlyCompatible: float is
		// implicitly convertible with several other numeric/text types, so real, allowlisted conversion
		// functions genuinely exist for a float source/destination even though the pair already binds
		// directly -- verified against this project's actual conversion function registry.
		TestTrue(TEXT("float-to-float is directly compatible"), Result.bDirectlyCompatible);
		TestTrue(TEXT("ConversionOptions is still independently computed, not skipped, when directly compatible"), Result.AvailableConversionOptionCount > 0);
	});

	It("ListBindingConversionOptions explains why a function-backed destination of another type can't be converted", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		// UWidget::SetVisibility is a genuine setter-only function-backed field (see the "ListPropertyPathBindableFields
		// resolves a function-backed setter field" test above), taking an ESlateVisibility. CreateViewBinding's own
		// mutating path (TryAutoConvertBinding) only applies a conversion function when both leaf fields are
		// properties, so this tool must not report options CreateViewBinding could never apply.
		UWidget* Img = WidgetBlueprint->WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Img"));
		WidgetBlueprint->WidgetTree->RootWidget = Img;

		FMVVMBindingConversionResult Result;
		Handler->CaptureErrorsIn([&]()
		{
			Result = UMVVMToolset::ListBindingConversionOptions(
				WidgetBlueprint,
				TEXT("Health"), TEXT("SetVisibility"),
				ViewModel->SkeletonGeneratedClass, Img);
		});
		TestTrue(TEXT("Function-backed leaf raises no error -- this is a normal outcome, not a caller mistake"), Handler->GetException().IsEmpty());
		TestFalse(TEXT("float is not directly compatible with SetVisibility's ESlateVisibility"), Result.bDirectlyCompatible);
		TestEqual(TEXT("No conversion options for a function-backed leaf"), Result.ConversionOptions.Num(), 0);
		TestTrue(TEXT("ErrorMessage names the function-backed destination"), Result.ErrorMessage.Contains(TEXT("DestinationPropertyPath 'SetVisibility' is a function-backed field")));
		TestTrue(TEXT("ErrorMessage names the type SetVisibility takes"), Result.ErrorMessage.Contains(TEXT("ESlateVisibility")));
		TestTrue(TEXT("ErrorMessage says no conversion can be applied"), Result.ErrorMessage.Contains(TEXT("can't apply a conversion function")));
		TestFalse(TEXT("ErrorMessage doesn't blame the property-backed source"), Result.ErrorMessage.Contains(TEXT("SourcePropertyPath")));
	});

	It("ListBindingConversionOptions reports a setter destination with a matching argument type as directly compatible", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		if (!IsValid(WidgetBlueprint))
		{
			return;
		}

		UBlueprint* BoolViewModel = UMVVMToolset::CreateViewModel(FString::Printf(TEXT("VM_SetterDirect_%d"), TestCounter), Sandbox->Folder(), nullptr);
		TestNotNull(TEXT("ViewModel created"), BoolViewModel);
		if (!IsValid(BoolViewModel))
		{
			return;
		}
		UMVVMToolset::AddViewModelProperty(BoolViewModel, TEXT("bChecked"), TEXT("bool"), TEXT(""));
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, BoolViewModel->SkeletonGeneratedClass);

		// UCheckBox::SetIsChecked(bool) -- the case from UE-405363
		UCheckBox* Check = WidgetBlueprint->WidgetTree->ConstructWidget<UCheckBox>(UCheckBox::StaticClass(), TEXT("Check"));
		WidgetBlueprint->WidgetTree->RootWidget = Check;

		FMVVMBindingConversionResult Result;
		Handler->CaptureErrorsIn([&]()
		{
			Result = UMVVMToolset::ListBindingConversionOptions(WidgetBlueprint, TEXT("bChecked"), TEXT("SetIsChecked"), BoolViewModel->SkeletonGeneratedClass, Check);
		});
		TestTrue(TEXT("List raised no error"), Handler->GetException().IsEmpty());
		TestTrue(TEXT("bool is directly compatible with SetIsChecked's bool argument"), Result.bDirectlyCompatible);
		TestEqual(TEXT("No error message"), Result.ErrorMessage, FString());

		// The tool agrees with CreateViewBinding, which creates this binding
		FGuid BindingId;
		Handler->CaptureErrorsIn([&]()
		{
			BindingId = UMVVMToolset::CreateViewBinding(WidgetBlueprint, TEXT("bChecked"), TEXT("SetIsChecked"), BoolViewModel->SkeletonGeneratedClass, Check, NAME_None);
		});
		TestTrue(TEXT("CreateViewBinding creates the binding"), BindingId.IsValid());
	});

	It("ListBindingConversionOptions doesn't report a field the project disallows for MVVM bindings as bindable", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		if (!IsValid(WidgetBlueprint))
		{
			return;
		}

		UBlueprint* BoolViewModel = UMVVMToolset::CreateViewModel(FString::Printf(TEXT("VM_DisallowedSetter_%d"), TestCounter), Sandbox->Folder(), nullptr);
		TestNotNull(TEXT("ViewModel created"), BoolViewModel);
		if (!IsValid(BoolViewModel))
		{
			return;
		}
		UMVVMToolset::AddViewModelProperty(BoolViewModel, TEXT("bChecked"), TEXT("bool"), TEXT(""));
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, BoolViewModel->SkeletonGeneratedClass);
		UCheckBox* Check = WidgetBlueprint->WidgetTree->ConstructWidget<UCheckBox>(UCheckBox::StaticClass(), TEXT("Check"));
		WidgetBlueprint->WidgetTree->RootWidget = Check;

		// Disallow CheckBox.SetIsChecked through the project's MVVM field permissions. The map is private config, so go
		// through reflection, and restore it whatever happens.
		FMapProperty* PermissionsProperty = FindFProperty<FMapProperty>(UMVVMDeveloperProjectSettings::StaticClass(), TEXT("FieldSelectorPermissions"));
		if (PermissionsProperty == nullptr)
		{
			AddError(TEXT("UMVVMDeveloperProjectSettings has no FieldSelectorPermissions property"));
			return;
		}
		TMap<FSoftClassPath, FMVVMDeveloperProjectWidgetSettings>& Permissions =
			*PermissionsProperty->ContainerPtrToValuePtr<TMap<FSoftClassPath, FMVVMDeveloperProjectWidgetSettings>>(GetMutableDefault<UMVVMDeveloperProjectSettings>());
		const TMap<FSoftClassPath, FMVVMDeveloperProjectWidgetSettings> PermissionsBefore = Permissions;
		ON_SCOPE_EXIT
		{
			Permissions = PermissionsBefore;
		};
		Permissions.FindOrAdd(FSoftClassPath(UCheckBox::StaticClass())).DisallowedFieldNames.Add(TEXT("SetIsChecked"));

		FMVVMBindingConversionResult Result;
		Handler->CaptureErrorsIn([&]()
		{
			Result = UMVVMToolset::ListBindingConversionOptions(WidgetBlueprint, TEXT("bChecked"), TEXT("SetIsChecked"), BoolViewModel->SkeletonGeneratedClass, Check);
		});
		TestTrue(TEXT("List raised no error"), Handler->GetException().IsEmpty());
		TestFalse(TEXT("Not reported as directly compatible"), Result.bDirectlyCompatible);
		TestEqual(TEXT("No conversion options"), Result.ConversionOptions.Num(), 0);
		TestTrue(TEXT("ErrorMessage names the disallowed destination"), Result.ErrorMessage.Contains(TEXT("DestinationPropertyPath 'SetIsChecked' can't be used as a binding destination")));

		// The tool agrees with CreateViewBinding, which rejects this binding
		FGuid BindingId;
		Handler->CaptureErrorsIn([&]()
		{
			BindingId = UMVVMToolset::CreateViewBinding(WidgetBlueprint, TEXT("bChecked"), TEXT("SetIsChecked"), BoolViewModel->SkeletonGeneratedClass, Check, NAME_None);
		});
		TestFalse(TEXT("CreateViewBinding rejects the binding"), BindingId.IsValid());
	});

	It("ListBindingConversionOptions names only the mistyped path and passes on the resolver's reason", [this]()
	{
		if (!TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint))
		{
			return;
		}
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, UMVVMTestBindableFieldsViewModel::StaticClass());

		FMVVMBindingConversionResult Result;
		Handler->CaptureErrorsIn([&]()
		{
			Result = UMVVMToolset::ListBindingConversionOptions(
				WidgetBlueprint,
				TEXT("PlainFloat"), TEXT("NotifyTxt"),
				UMVVMTestBindableFieldsViewModel::StaticClass(), UMVVMTestBindableFieldsViewModel::StaticClass());
		});
		TestTrue(TEXT("Mistyped path raises no error"), Handler->GetException().IsEmpty());
		TestEqual(TEXT("No conversion options"), Result.ConversionOptions.Num(), 0);
		TestTrue(TEXT("ErrorMessage names the mistyped destination"), Result.ErrorMessage.Contains(TEXT("DestinationPropertyPath 'NotifyTxt' can't be resolved")));
		TestTrue(TEXT("ErrorMessage includes the resolver's reason"), Result.ErrorMessage.Contains(TEXT("Cannot find field 'NotifyTxt'")));
		TestFalse(TEXT("ErrorMessage doesn't blame the valid source"), Result.ErrorMessage.Contains(TEXT("SourcePropertyPath")));
	});

	It("ListBindingConversionOptions leaves ErrorMessage empty for valid fields that can't be bridged", [this]()
	{
		if (!TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint))
		{
			return;
		}
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, UMVVMTestBindableFieldsViewModel::StaticClass());

		// FText -> float doesn't bind directly. Whether a conversion function exists depends on the project's allowlist,
		// so only the direct compatibility and the empty ErrorMessage are checked.
		FMVVMBindingConversionResult Result;
		Handler->CaptureErrorsIn([&]()
		{
			Result = UMVVMToolset::ListBindingConversionOptions(
				WidgetBlueprint,
				TEXT("NotifyText"), TEXT("PlainFloat"),
				UMVVMTestBindableFieldsViewModel::StaticClass(), UMVVMTestBindableFieldsViewModel::StaticClass());
		});
		TestTrue(TEXT("List raised no error"), Handler->GetException().IsEmpty());
		TestFalse(TEXT("FText-to-float is not directly compatible"), Result.bDirectlyCompatible);
		TestTrue(TEXT("Both paths resolved, so ErrorMessage is empty"), Result.ErrorMessage.IsEmpty());
	});

	// ---- Mutation safety (NFR1) ----

	It("ListClassBindableFields, ListPropertyPathBindableFields, and ListBindingConversionOptions do not mutate the WidgetBlueprint or ViewModel", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		TestNotNull(TEXT("ViewModel valid"), ViewModel);
		if (!IsValid(WidgetBlueprint) || !IsValid(ViewModel) || !IsValid(ViewModel->SkeletonGeneratedClass))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		// FObjectWriter serializes an object's full UPROPERTY graph (the same mechanism the engine's own
		// undo/diffing systems use to detect object mutation) -- a faithful, disk-I/O-free stand-in for
		// "the asset's serialized state" that doesn't require a real package save.
		auto SnapshotSerializedState = [](UObject* Object) -> TArray<uint8>
		{
			TArray<uint8> Bytes;
			FObjectWriter Writer(Object, Bytes);
			return Bytes;
		};

		const TArray<uint8> WidgetBlueprintBefore = SnapshotSerializedState(WidgetBlueprint);
		const TArray<uint8> ViewModelBefore = SnapshotSerializedState(ViewModel);

		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::ListClassBindableFields(ViewModel->SkeletonGeneratedClass, nullptr);
			UMVVMToolset::ListPropertyPathBindableFields(WidgetBlueprint, TEXT("Health"), ViewModel->SkeletonGeneratedClass);
			UMVVMToolset::ListBindingConversionOptions(
				WidgetBlueprint,
				TEXT("Health"), TEXT("Health"),
				ViewModel->SkeletonGeneratedClass, ViewModel->SkeletonGeneratedClass);
		});
		TestTrue(TEXT("All three calls raised no error"), Handler->GetException().IsEmpty());

		const TArray<uint8> WidgetBlueprintAfter = SnapshotSerializedState(WidgetBlueprint);
		const TArray<uint8> ViewModelAfter = SnapshotSerializedState(ViewModel);

		TestEqual(TEXT("WidgetBlueprint serialized byte count unchanged"), WidgetBlueprintAfter.Num(), WidgetBlueprintBefore.Num());
		TestTrue(TEXT("WidgetBlueprint serialized state is byte-identical after all three calls"),
			WidgetBlueprintAfter.Num() == WidgetBlueprintBefore.Num() &&
			FMemory::Memcmp(WidgetBlueprintBefore.GetData(), WidgetBlueprintAfter.GetData(), WidgetBlueprintBefore.Num()) == 0);

		TestEqual(TEXT("ViewModel serialized byte count unchanged"), ViewModelAfter.Num(), ViewModelBefore.Num());
		TestTrue(TEXT("ViewModel serialized state is byte-identical after all three calls"),
			ViewModelAfter.Num() == ViewModelBefore.Num() &&
			FMemory::Memcmp(ViewModelBefore.GetData(), ViewModelAfter.GetData(), ViewModelBefore.Num()) == 0);
	});

	// ---- GetWidgetViewConfig / SetWidgetViewConfig ----

	It("GetWidgetViewConfig returns defaults on a fresh widget", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		if (!IsValid(WidgetBlueprint))
		{
			AddInfo(TEXT("Skipped: [Invalid Test Widget Blueprint]"));
			return;
		}

		FMVVMViewConfig Config;
		Handler->CaptureErrorsIn([&]()
		{
			Config = UMVVMToolset::GetWidgetViewConfig(WidgetBlueprint);
		});
		TestTrue(TEXT("Get raised no error"), Handler->GetException().IsEmpty());
		TestTrue(TEXT("bInitializeSourcesOnConstruct defaults to true"), Config.bInitializeSourcesOnConstruct);
		TestTrue(TEXT("bInitializeBindingsOnConstruct defaults to true"), Config.bInitializeBindingsOnConstruct);
		TestTrue(TEXT("bInitializeEventsOnConstruct defaults to true"), Config.bInitializeEventsOnConstruct);
		TestFalse(TEXT("bCreateViewWithoutBindings defaults to false"), Config.bCreateViewWithoutBindings);
	});

	It("SetWidgetViewConfig returns true on a valid widget", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		if (!IsValid(WidgetBlueprint))
		{
			AddInfo(TEXT("Skipped: [Invalid Test Widget Blueprint]"));
			return;
		}

		FMVVMViewConfig Config;
		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::SetWidgetViewConfig(WidgetBlueprint, Config);
		});
		TestTrue(TEXT("Set raised no error"), Handler->GetException().IsEmpty());
	});

	It("SetWidgetViewConfig round-trips all fields through GetWidgetViewConfig", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		if (!IsValid(WidgetBlueprint))
		{
			AddInfo(TEXT("Skipped: [Invalid Test Widget Blueprint]"));
			return;
		}

		FMVVMViewConfig NewConfig;
		NewConfig.bInitializeSourcesOnConstruct = false;
		NewConfig.bInitializeBindingsOnConstruct = false;
		NewConfig.bInitializeEventsOnConstruct = false;
		NewConfig.bCreateViewWithoutBindings = true;

		FMVVMViewConfig ReadBack;
		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::SetWidgetViewConfig(WidgetBlueprint, NewConfig);
			ReadBack = UMVVMToolset::GetWidgetViewConfig(WidgetBlueprint);
		});
		TestTrue(TEXT("Set/Get raised no error"), Handler->GetException().IsEmpty());
		TestEqual(TEXT("bInitializeSourcesOnConstruct round-trips"), ReadBack.bInitializeSourcesOnConstruct, NewConfig.bInitializeSourcesOnConstruct);
		TestEqual(TEXT("bInitializeBindingsOnConstruct round-trips"), ReadBack.bInitializeBindingsOnConstruct, NewConfig.bInitializeBindingsOnConstruct);
		TestEqual(TEXT("bInitializeEventsOnConstruct round-trips"), ReadBack.bInitializeEventsOnConstruct, NewConfig.bInitializeEventsOnConstruct);
		TestEqual(TEXT("bCreateViewWithoutBindings round-trips"), ReadBack.bCreateViewWithoutBindings, NewConfig.bCreateViewWithoutBindings);
	});

	It("SetWidgetViewConfig can flip a single field independently", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		if (!IsValid(WidgetBlueprint))
		{
			AddInfo(TEXT("Skipped: [Invalid Test Widget Blueprint]"));
			return;
		}

		FMVVMViewConfig Config;
		FMVVMViewConfig ReadBack;
		Handler->CaptureErrorsIn([&]()
		{
			Config = UMVVMToolset::GetWidgetViewConfig(WidgetBlueprint);
			Config.bCreateViewWithoutBindings = true;
			UMVVMToolset::SetWidgetViewConfig(WidgetBlueprint, Config);
			ReadBack = UMVVMToolset::GetWidgetViewConfig(WidgetBlueprint);
		});
		TestTrue(TEXT("Config round-trip raised no error"), Handler->GetException().IsEmpty());
		TestTrue(TEXT("bCreateViewWithoutBindings flipped to true"), ReadBack.bCreateViewWithoutBindings);
		TestTrue(TEXT("Other defaults preserved (Sources)"), ReadBack.bInitializeSourcesOnConstruct);
		TestTrue(TEXT("Other defaults preserved (Bindings)"), ReadBack.bInitializeBindingsOnConstruct);
		TestTrue(TEXT("Other defaults preserved (Events)"), ReadBack.bInitializeEventsOnConstruct);
	});

	It("SetWidgetViewConfig persists across successive GetWidgetViewConfig calls", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		if (!IsValid(WidgetBlueprint))
		{
			AddInfo(TEXT("Skipped: [Invalid Test Widget Blueprint]"));
			return;
		}

		FMVVMViewConfig First;
		First.bInitializeSourcesOnConstruct = false;
		First.bInitializeBindingsOnConstruct = false;
		First.bInitializeEventsOnConstruct = true;
		First.bCreateViewWithoutBindings = true;
		FMVVMViewConfig ReadA;
		FMVVMViewConfig ReadB;
		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::SetWidgetViewConfig(WidgetBlueprint, First);
			ReadA = UMVVMToolset::GetWidgetViewConfig(WidgetBlueprint);
			ReadB = UMVVMToolset::GetWidgetViewConfig(WidgetBlueprint);
		});
		TestTrue(TEXT("Config persistence raised no error"), Handler->GetException().IsEmpty());
		TestEqual(TEXT("Sources stable across reads"), ReadA.bInitializeSourcesOnConstruct, ReadB.bInitializeSourcesOnConstruct);
		TestEqual(TEXT("Bindings stable across reads"), ReadA.bInitializeBindingsOnConstruct, ReadB.bInitializeBindingsOnConstruct);
		TestEqual(TEXT("Events stable across reads"), ReadA.bInitializeEventsOnConstruct, ReadB.bInitializeEventsOnConstruct);
		TestEqual(TEXT("CreateWithoutBindings stable across reads"), ReadA.bCreateViewWithoutBindings, ReadB.bCreateViewWithoutBindings);
	});

	It("SetWidgetViewConfig dirties the WidgetBlueprint package", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		if (!IsValid(WidgetBlueprint))
		{
			AddInfo(TEXT("Skipped: [Invalid Test Widget Blueprint]"));
			return;
		}

		if (UPackage* Package = WidgetBlueprint->GetPackage())
		{
			Package->SetDirtyFlag(false);

			FMVVMViewConfig NewConfig;
			NewConfig.bCreateViewWithoutBindings = true;
			UMVVMToolset::SetWidgetViewConfig(WidgetBlueprint, NewConfig);

			TestTrue(TEXT("Package dirty after Set"), Package->IsDirty());
		}
	});

	It("SetWidgetViewConfig clamps bInitializeBindingsOnConstruct when Sources is false (EditCondition)", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		if (!IsValid(WidgetBlueprint))
		{
			AddInfo(TEXT("Skipped: [Invalid Test Widget Blueprint]"));
			return;
		}

		FMVVMViewConfig Inconsistent;
		Inconsistent.bInitializeSourcesOnConstruct = false;
		Inconsistent.bInitializeBindingsOnConstruct = true;
		FMVVMViewConfig ReadBack;
		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::SetWidgetViewConfig(WidgetBlueprint, Inconsistent);
			ReadBack = UMVVMToolset::GetWidgetViewConfig(WidgetBlueprint);
		});
		TestTrue(TEXT("Config clamp raised no error"), Handler->GetException().IsEmpty());
		TestFalse(TEXT("Sources stays false"), ReadBack.bInitializeSourcesOnConstruct);
		TestFalse(TEXT("Bindings clamped to false because Sources is false"), ReadBack.bInitializeBindingsOnConstruct);
	});

	It("SetWidgetViewConfig is undoable through the transaction system", [this]()
	{
		TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint);
		if (!IsValid(GEditor) || !IsValid(WidgetBlueprint))
		{
			AddInfo(TEXT("Skipped: [No GEditor or invalid Widget Blueprint]"));
			return;
		}

		FMVVMViewConfig Initial = UMVVMToolset::GetWidgetViewConfig(WidgetBlueprint);

		{
			FScopedTransaction Transaction(NSLOCTEXT("MVVMToolsetTest", "SetConfig", "Set MVVM View Config"));
			FMVVMViewConfig NewConfig = Initial;
			NewConfig.bCreateViewWithoutBindings = !Initial.bCreateViewWithoutBindings;
			UMVVMToolset::SetWidgetViewConfig(WidgetBlueprint, NewConfig);
		}

		FMVVMViewConfig AfterSet = UMVVMToolset::GetWidgetViewConfig(WidgetBlueprint);
		TestNotEqual(TEXT("Value changed after Set"), AfterSet.bCreateViewWithoutBindings, Initial.bCreateViewWithoutBindings);

		GEditor->UndoTransaction();

		FMVVMViewConfig AfterUndo = UMVVMToolset::GetWidgetViewConfig(WidgetBlueprint);
		TestEqual(TEXT("Undo restored bCreateViewWithoutBindings"), AfterUndo.bCreateViewWithoutBindings, Initial.bCreateViewWithoutBindings);
	});
}

// ============================================================================
// Error / Negative Path Tests
// ============================================================================

BEGIN_DEFINE_SPEC(FMVVMTest_Errors,
	"AIAssistant.Toolsets.MVVM.Errors", MVVMToolSetTest::Flags)
	TUniquePtr<FTestAssetSandbox> Sandbox;
	int32 TestCounter = 0;
	TUniquePtr<UE::ToolsetRegistry::FToolCallExceptionHandler> Handler;
END_DEFINE_SPEC(FMVVMTest_Errors)

void FMVVMTest_Errors::Define()
{
	// Shared by every test; each creates its assets under names no other test uses
	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FTestAssetSandbox>(TEXT("MVVMToolSetTest"));
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	BeforeEach([this]()
	{
		Handler = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
		// Tool failures raise a script error; the logged text is ignored here and asserted via GetException().
		AddExpectedError(TEXT("Failed to"), EAutomationExpectedErrorFlags::Contains, -1);
	});

	AfterEach([this]()
	{
		Handler.Reset();
	});

	// ---- CreateViewModel errors ----

	It("CreateViewModel with invalid package path returns null", [this]()
	{
		UBlueprint* BadVM = UMVVMToolset::CreateViewModel(TEXT("VM_Bad"), TEXT("not_a_valid/path!"), nullptr);
		TestNull(TEXT("Null on invalid path"), BadVM);
	});

	It("CreateViewModel with non-ViewModel parent class returns null", [this]()
	{
		UBlueprint* BadVM = UMVVMToolset::CreateViewModel(TEXT("VM_BadParent"), Sandbox->Folder(), UObject::StaticClass());
		TestNull(TEXT("Null on incompatible parent"), BadVM);
	});

	// ---- AddViewModelProperty errors ----

	It("AddViewModelProperty with null ViewModel returns false", [this]()
	{
		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::AddViewModelProperty(nullptr, TEXT("Prop"), TEXT("float"), TEXT(""));
		});
		TestFalse(TEXT("Exception on null ViewModel"), Handler->GetException().IsEmpty());
	});

	It("AddViewModelProperty with invalid type string returns false", [this]()
	{
		FString ViewModelName = FString::Printf(TEXT("VM_InvalidType_%d"), TestCounter++);
		UBlueprint* ViewModel = UMVVMToolset::CreateViewModel(ViewModelName, Sandbox->Folder(), nullptr);
		if (!IsValid(ViewModel))
		{
			AddInfo(TEXT("Skipped: [Invalid Test ViewModel Blueprint]"));
			return;
		}

		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::AddViewModelProperty(ViewModel, TEXT("Prop"), TEXT("not_a_valid_type"), TEXT(""));
		});
		TestFalse(TEXT("Exception on invalid type string"), Handler->GetException().IsEmpty());
	});

	It("AddViewModelProperty with duplicate name returns false", [this]()
	{
		FString ViewModelName = FString::Printf(TEXT("VM_Duplicate_Property_%d"), TestCounter++);
		UBlueprint* ViewModel = UMVVMToolset::CreateViewModel(ViewModelName, Sandbox->Folder(), nullptr);
		if (!IsValid(ViewModel))
		{
			AddInfo(TEXT("Skipped: [Invalid Test ViewModel Blueprint]"));
			return;
		}

		UMVVMToolset::AddViewModelProperty(ViewModel, TEXT("Health"), TEXT("float"), TEXT(""));
		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::AddViewModelProperty(ViewModel, TEXT("Health"), TEXT("float"), TEXT(""));
		});
		TestFalse(TEXT("Duplicate property name rejected"), Handler->GetException().IsEmpty());
	});

	// ---- AddViewModelToWidget errors ----

	It("AddViewModelToWidget with null widget does not crash", [this]()
	{
		FString ViewModelName = FString::Printf(TEXT("VM_NullWidget_%d"), TestCounter++);
		UBlueprint* ViewModel = UMVVMToolset::CreateViewModel(ViewModelName, Sandbox->Folder(), nullptr);
		if (!IsValid(ViewModel))
		{
			AddInfo(TEXT("Skipped: [Invalid Test ViewModel Blueprint]"));
			return;
		}

		UMVVMToolset::AddViewModelToWidget(nullptr, ViewModel->SkeletonGeneratedClass);
		// No assert — just verifying no crash. ListWidgetViewModels(nullptr) handled separately.
		TestTrue(TEXT("No crash on null widget"), true);
	});

	It("AddViewModelToWidget with null class does not crash", [this]()
	{
		FString WidgetBlueprintName = FString::Printf(TEXT("WWidgetBlueprint_NullClass_%d"), TestCounter++);
		UWidgetBlueprint* LocalWidgetBlueprint = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), WidgetBlueprintName);
		TestNotNull(TEXT("WidgetBlueprint created"), LocalWidgetBlueprint);
		if (!IsValid(LocalWidgetBlueprint))
		{
			return;
		}

		UMVVMToolset::AddViewModelToWidget(LocalWidgetBlueprint, nullptr);
		TArray<UClass*> ViewModels = UMVVMToolset::ListWidgetViewModels(LocalWidgetBlueprint);
		TestEqual(TEXT("No ViewModel added with null class"), ViewModels.Num(), 0);
	});

	// ---- ListWidgetViewModels errors ----

	It("ListWidgetViewModels with null widget returns empty array", [this]()
	{
		TArray<UClass*> ViewModels = UMVVMToolset::ListWidgetViewModels(nullptr);
		TestEqual(TEXT("Empty on null widget"), ViewModels.Num(), 0);
	});

	// ---- ListWidgetViewBindings errors ----

	It("ListWidgetViewBindings with null widget returns empty array", [this]()
	{
		TArray<FMVVMViewBindingDescription> Bindings = UMVVMToolset::ListWidgetViewBindings(nullptr);
		TestEqual(TEXT("Empty on null widget"), Bindings.Num(), 0);
	});

	// ---- CreateViewBinding errors ----

	It("CreateViewBinding with null widget returns invalid GUID", [this]()
	{
		FGuid BindingId = UMVVMToolset::CreateViewBinding(nullptr, TEXT("Health"), TEXT("Health"), nullptr, nullptr, NAME_None);
		TestFalse(TEXT("Invalid GUID on null widget"), BindingId.IsValid());
	});

	It("CreateViewBinding with unresolvable property path returns invalid GUID", [this]()
	{
		FString WidgetBlueprintName = FString::Printf(TEXT("WWidgetBlueprint_BadPath_%d"), TestCounter++);
		UWidgetBlueprint* LocalWidgetBlueprint = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), WidgetBlueprintName);
		TestNotNull(TEXT("WidgetBlueprint created"), LocalWidgetBlueprint);
		if (!IsValid(LocalWidgetBlueprint))
		{
			return;
		}

		FGuid BindingId = UMVVMToolset::CreateViewBinding(
			LocalWidgetBlueprint,
			TEXT("__NoSuchProperty"), TEXT("__NoSuchProperty"),
			nullptr, nullptr,
			NAME_None);
		TestFalse(TEXT("Invalid GUID on unresolvable path"), BindingId.IsValid());
	});

	It("CreateViewBinding with unknown ConversionName returns invalid GUID and adds no binding", [this]()
	{
		FString WidgetBlueprintName = FString::Printf(TEXT("WWidgetBlueprint_BadConversion_%d"), TestCounter);
		UWidgetBlueprint* LocalWidgetBlueprint = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), WidgetBlueprintName);
		UBlueprint* SourceViewModel = UMVVMToolset::CreateViewModel(FString::Printf(TEXT("VM_BadConversionSrc_%d"), TestCounter), Sandbox->Folder(), nullptr);
		UBlueprint* DestinationViewModel = UMVVMToolset::CreateViewModel(FString::Printf(TEXT("VM_BadConversionDst_%d"), TestCounter++), Sandbox->Folder(), nullptr);
		TestNotNull(TEXT("WidgetBlueprint created"), LocalWidgetBlueprint);
		if (!IsValid(LocalWidgetBlueprint) || !IsValid(SourceViewModel) || !IsValid(DestinationViewModel))
		{
			return;
		}

		// Matching FText types, so a fallback to any of the available FText -> FText conversions would be caught
		UMVVMToolset::AddViewModelProperty(SourceViewModel, TEXT("Label"), TEXT("text"), TEXT(""));
		UMVVMToolset::AddViewModelProperty(DestinationViewModel, TEXT("Label"), TEXT("text"), TEXT(""));
		UMVVMToolset::AddViewModelToWidget(LocalWidgetBlueprint, SourceViewModel->SkeletonGeneratedClass);
		UMVVMToolset::AddViewModelToWidget(LocalWidgetBlueprint, DestinationViewModel->SkeletonGeneratedClass);

		FGuid BindingId;
		Handler->CaptureErrorsIn([&]()
		{
			BindingId = UMVVMToolset::CreateViewBinding(
				LocalWidgetBlueprint,
				TEXT("Label"), TEXT("Label"),
				SourceViewModel->SkeletonGeneratedClass, DestinationViewModel->SkeletonGeneratedClass,
				TEXT("__NoSuchConversion"));
		});
		TestFalse(TEXT("Invalid GUID on unknown conversion"), BindingId.IsValid());
		TestFalse(TEXT("Error raised"), Handler->GetException().IsEmpty());
		TestEqual(TEXT("No binding left behind"), UMVVMToolset::ListWidgetViewBindings(LocalWidgetBlueprint).Num(), 0);

		// The add and the rollback are a single undo step, so undoing it must not bring the rejected binding back
		GEditor->UndoTransaction();
		TestEqual(TEXT("No binding after undo"), UMVVMToolset::ListWidgetViewBindings(LocalWidgetBlueprint).Num(), 0);
	});

	// ---- RemoveWidgetViewBinding errors ----

	It("RemoveWidgetViewBinding with bogus binding ID returns false", [this]()
	{
		FString WidgetBlueprintName = FString::Printf(TEXT("WWidgetBlueprint_RemoveErr_%d"), TestCounter++);
		UWidgetBlueprint* LocalWidgetBlueprint = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), WidgetBlueprintName);
		TestNotNull(TEXT("WidgetBlueprint created"), LocalWidgetBlueprint);
		if (!IsValid(LocalWidgetBlueprint))
		{
			return;
		}

		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::RemoveWidgetViewBinding(LocalWidgetBlueprint, FGuid::NewGuid());
		});
		TestFalse(TEXT("Exception on bogus binding ID"), Handler->GetException().IsEmpty());
	});

	It("RemoveWidgetViewBinding with null widget returns false", [this]()
	{
		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::RemoveWidgetViewBinding(nullptr, FGuid::NewGuid());
		});
		TestFalse(TEXT("Exception on null widget"), Handler->GetException().IsEmpty());
	});

	// ---- SetWidgetViewBindingEnabled errors ----

	It("SetWidgetViewBindingEnabled with bogus binding ID returns false", [this]()
	{
		FString WidgetBlueprintName = FString::Printf(TEXT("WWidgetBlueprint_SetEnabledErr_%d"), TestCounter++);
		UWidgetBlueprint* LocalWidgetBlueprint = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), WidgetBlueprintName);
		TestNotNull(TEXT("WidgetBlueprint created"), LocalWidgetBlueprint);
		if (!IsValid(LocalWidgetBlueprint))
		{
			return;
		}

		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::SetWidgetViewBindingEnabled(LocalWidgetBlueprint, FGuid::NewGuid(), /*bEnabled=*/false, /*bCompile=*/false);
		});
		TestFalse(TEXT("Exception on bogus binding ID"), Handler->GetException().IsEmpty());
	});

	It("SetWidgetViewBindingEnabled with null widget returns false", [this]()
	{
		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::SetWidgetViewBindingEnabled(nullptr, FGuid::NewGuid(), /*bEnabled=*/false, /*bCompile=*/false);
		});
		TestFalse(TEXT("Exception on null widget"), Handler->GetException().IsEmpty());
	});

	// ---- SetBindingMode errors ----

	It("SetBindingMode with bogus binding ID returns false", [this]()
	{
		FString WidgetBlueprintName = FString::Printf(TEXT("WWidgetBlueprint_SetModeErr_%d"), TestCounter++);
		UWidgetBlueprint* LocalWidgetBlueprint = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), WidgetBlueprintName);
		TestNotNull(TEXT("WidgetBlueprint created"), LocalWidgetBlueprint);
		if (!IsValid(LocalWidgetBlueprint))
		{
			return;
		}

		bool bResult = true;
		Handler->CaptureErrorsIn([&]()
		{
			bResult = UMVVMToolset::SetBindingMode(LocalWidgetBlueprint, FGuid::NewGuid(), EMVVMBindingMode::TwoWay);
		});
		TestFalse(TEXT("Exception on bogus binding ID"), Handler->GetException().IsEmpty());
		TestFalse(TEXT("Returns false on bogus binding ID"), bResult);
	});

	It("SetBindingMode with null widget returns false", [this]()
	{
		bool bResult = true;
		Handler->CaptureErrorsIn([&]()
		{
			bResult = UMVVMToolset::SetBindingMode(nullptr, FGuid::NewGuid(), EMVVMBindingMode::TwoWay);
		});
		TestFalse(TEXT("Exception on null widget"), Handler->GetException().IsEmpty());
		TestFalse(TEXT("Returns false on null widget"), bResult);
	});

	// ---- ListBindableWidgetProperties errors ----

	It("ListBindableWidgetProperties with null widget blueprint returns empty array", [this]()
	{
		FString WidgetBlueprintName = FString::Printf(TEXT("WWidgetBlueprint_ListBindablePropsErr_%d"), TestCounter++);
		UWidgetBlueprint* LocalWidgetBlueprint = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), WidgetBlueprintName);
		TestNotNull(TEXT("WidgetBlueprint created"), LocalWidgetBlueprint);
		if (!IsValid(LocalWidgetBlueprint))
		{
			return;
		}

		UWidget* Img = LocalWidgetBlueprint->WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Img"));

		TArray<FString> Properties;
		Handler->CaptureErrorsIn([&]()
		{
			Properties = UMVVMToolset::ListBindableWidgetProperties(nullptr, Img);
		});
		TestFalse(TEXT("Exception on null widget blueprint"), Handler->GetException().IsEmpty());
		TestEqual(TEXT("Empty on null widget blueprint"), Properties.Num(), 0);
	});

	It("ListBindableWidgetProperties with null widget returns empty array", [this]()
	{
		FString WidgetBlueprintName = FString::Printf(TEXT("WWidgetBlueprint_ListBindablePropsErr2_%d"), TestCounter++);
		UWidgetBlueprint* LocalWidgetBlueprint = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), WidgetBlueprintName);
		TestNotNull(TEXT("WidgetBlueprint created"), LocalWidgetBlueprint);
		if (!IsValid(LocalWidgetBlueprint))
		{
			return;
		}

		TArray<FString> Properties;
		Handler->CaptureErrorsIn([&]()
		{
			Properties = UMVVMToolset::ListBindableWidgetProperties(LocalWidgetBlueprint, nullptr);
		});
		TestFalse(TEXT("Exception on null widget"), Handler->GetException().IsEmpty());
		TestEqual(TEXT("Empty on null widget"), Properties.Num(), 0);
	});

	// ---- ListClassBindableFields errors ----

	It("ListClassBindableFields with null TargetClass returns empty result", [this]()
	{
		FMVVMBindableFieldListResult Result;
		Handler->CaptureErrorsIn([&]()
		{
			Result = UMVVMToolset::ListClassBindableFields(nullptr, nullptr);
		});
		TestFalse(TEXT("Exception on null TargetClass"), Handler->GetException().IsEmpty());
		TestEqual(TEXT("Empty on null TargetClass"), Result.Fields.Num(), 0);
	});

	// ---- ListPropertyPathBindableFields errors ----

	It("ListPropertyPathBindableFields with null widget blueprint returns empty result", [this]()
	{
		FMVVMBindableFieldListResult Result;
		Handler->CaptureErrorsIn([&]()
		{
			Result = UMVVMToolset::ListPropertyPathBindableFields(nullptr, TEXT("Health"), nullptr);
		});
		TestFalse(TEXT("Exception on null widget blueprint"), Handler->GetException().IsEmpty());
		TestEqual(TEXT("Empty on null widget blueprint"), Result.Fields.Num(), 0);
		TestTrue(TEXT("ErrorMessage stays empty for a caller-mistake script error, not a normal resolution failure"), Result.ErrorMessage.IsEmpty());
	});

	// ---- ListBindingConversionOptions errors ----

	It("ListBindingConversionOptions with null widget blueprint returns default-constructed result", [this]()
	{
		FMVVMBindingConversionResult Result;
		Handler->CaptureErrorsIn([&]()
		{
			Result = UMVVMToolset::ListBindingConversionOptions(nullptr, TEXT("Health"), TEXT("Health"), nullptr, nullptr);
		});
		TestFalse(TEXT("Exception on null widget blueprint"), Handler->GetException().IsEmpty());
		TestFalse(TEXT("bDirectlyCompatible defaults to false"), Result.bDirectlyCompatible);
		TestEqual(TEXT("No conversion options on null widget blueprint"), Result.ConversionOptions.Num(), 0);
	});

	It("ListBindingConversionOptions with unresolvable property paths explains both without raising an error", [this]()
	{
		FString WidgetBlueprintName = FString::Printf(TEXT("WWidgetBlueprint_ConversionBadPath_%d"), TestCounter++);
		UWidgetBlueprint* LocalWidgetBlueprint = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), WidgetBlueprintName);
		TestNotNull(TEXT("WidgetBlueprint created"), LocalWidgetBlueprint);
		if (!IsValid(LocalWidgetBlueprint))
		{
			return;
		}

		FMVVMBindingConversionResult Result;
		Handler->CaptureErrorsIn([&]()
		{
			Result = UMVVMToolset::ListBindingConversionOptions(
				LocalWidgetBlueprint,
				TEXT("__NoSuchProperty"), TEXT("__NoSuchProperty"),
				nullptr, nullptr);
		});
		TestTrue(TEXT("Unresolvable path raises no error -- this is the fact the tool exists to report"), Handler->GetException().IsEmpty());
		TestFalse(TEXT("bDirectlyCompatible defaults to false"), Result.bDirectlyCompatible);
		TestEqual(TEXT("No conversion options for unresolvable path"), Result.ConversionOptions.Num(), 0);
		TestTrue(TEXT("ErrorMessage names the source path"), Result.ErrorMessage.Contains(TEXT("SourcePropertyPath '__NoSuchProperty' can't be resolved")));
		TestTrue(TEXT("ErrorMessage names the destination path"), Result.ErrorMessage.Contains(TEXT("DestinationPropertyPath '__NoSuchProperty' can't be resolved")));
	});

	// ---- GetWidgetViewConfig / SetWidgetViewConfig errors ----

	It("GetWidgetViewConfig with null widget returns false and leaves out-param untouched", [this]()
	{
		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::GetWidgetViewConfig(nullptr);
		});
		TestFalse(TEXT("Exception on null widget"), Handler->GetException().IsEmpty());
	});

	It("SetWidgetViewConfig with null widget returns false", [this]()
	{
		FMVVMViewConfig Config;
		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::SetWidgetViewConfig(nullptr, Config);
		});
		TestFalse(TEXT("Exception on null widget"), Handler->GetException().IsEmpty());
	});
}

// ============================================================================
// Conversion Function Argument Tests
// ============================================================================

BEGIN_DEFINE_SPEC(FMVVMTest_ConversionFunctionArgument,
	"AIAssistant.Toolsets.MVVM.ConversionFunctionArgument", MVVMToolSetTest::Flags)
	TUniquePtr<FTestAssetSandbox> Sandbox;
	UWidgetBlueprint* WidgetBlueprint = nullptr;
	UClass* ViewModelClass = nullptr;
	FGuid BindingId;
	int32 TestCounter = 0;

	// Calls a tool with a script context and returns the script errors it raised.
	FString CallTool(TFunction<void()> Tool)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler LocalHandler;
		LocalHandler.CaptureErrorsIn([&Tool]()
		{
			Tool();
		});
		return LocalHandler.GetException();
	}

	// The source ListWidgetViewBindings reports for a pin of the binding's source-to-destination conversion, if any.
	TOptional<FMVVMViewBindingSource> FindSource(const FString& ArgumentName)
	{
		for (const FMVVMViewBindingDescription& BindingDescription : UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint))
		{
			if (BindingDescription.BindingId == BindingId)
			{
				for (const FMVVMViewBindingSource& Source : BindingDescription.SourceToDestinationConversion.Sources)
				{
					if (Source.ArgumentName == ArgumentName)
					{
						return Source;
					}
				}
			}
		}
		return {};
	}

	// Tests that ListWidgetViewBindings reports the pin ArgumentName as a path that contains Expected.
	void TestSourcePath(const FString& ArgumentName, const FString& Expected)
	{
		const TOptional<FMVVMViewBindingSource> Source = FindSource(ArgumentName);
		if (TestTrue(FString::Printf(TEXT("ListWidgetViewBindings reports %s"), *ArgumentName), Source.IsSet()))
		{
			TestFalse(FString::Printf(TEXT("%s read-back is a path"), *ArgumentName), Source->bIsLiteralValue);
			TestTrue(FString::Printf(TEXT("%s read-back '%s' contains '%s'"), *ArgumentName, *Source->Path, *Expected), Source->Path.Contains(Expected));
		}
	}

	// Tests that ListWidgetViewBindings reports the pin ArgumentName as the literal Expected.
	void TestSourceLiteral(const FString& ArgumentName, const FString& Expected)
	{
		const TOptional<FMVVMViewBindingSource> Source = FindSource(ArgumentName);
		if (TestTrue(FString::Printf(TEXT("ListWidgetViewBindings reports %s"), *ArgumentName), Source.IsSet()))
		{
			TestTrue(FString::Printf(TEXT("%s read-back is a literal"), *ArgumentName), Source->bIsLiteralValue);
			TestEqual(FString::Printf(TEXT("%s read-back value"), *ArgumentName), Source->Path, Expected);
		}
	}

	// The helpers above read the saved pins. The compile reads the conversion function's wrapper graph instead, which these test.
	const FMVVMBlueprintViewBinding* FindBinding()
	{
		const UMVVMEditorSubsystem* MVVMEditorSubsystem = GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>();
		const UMVVMBlueprintView* View = MVVMEditorSubsystem ? MVVMEditorSubsystem->GetView(WidgetBlueprint) : nullptr;
		return View ? View->GetBinding(BindingId) : nullptr;
	}

	// Tests that the wrapper graph links the pin ArgumentName to a path that contains Expected.
	void TestGraphPath(const FString& ArgumentName, const FString& Expected)
	{
		const FMVVMBlueprintViewBinding* Binding = FindBinding();
		TestNotNull(TEXT("Binding"), Binding);
		if (Binding == nullptr)
		{
			return;
		}

		const FMVVMBlueprintPinId PinId(TArray<FName>{ FName(*ArgumentName) });
		const FMVVMBlueprintPropertyPath Path = GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>()->GetPathForConversionFunctionArgument(WidgetBlueprint, *Binding, PinId, true);
		const FString PathText = Path.ToString(WidgetBlueprint, false, false);
		TestTrue(FString::Printf(TEXT("%s graph path '%s' contains '%s'"), *ArgumentName, *PathText, *Expected), Path.IsValid() && PathText.Contains(Expected));
	}

	// Tests that the wrapper graph leaves the pin ArgumentName unlinked, so the compile uses its literal.
	void TestGraphUnlinked(const FString& ArgumentName)
	{
		const FMVVMBlueprintViewBinding* Binding = FindBinding();
		TestNotNull(TEXT("Binding"), Binding);
		if (Binding == nullptr)
		{
			return;
		}

		const FMVVMBlueprintPinId PinId(TArray<FName>{ FName(*ArgumentName) });
		const UEdGraphPin* Pin = GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>()->GetConversionFunctionArgumentPin(WidgetBlueprint, *Binding, PinId, true);
		TestNotNull(*FString::Printf(TEXT("%s graph pin"), *ArgumentName), Pin);
		if (Pin != nullptr)
		{
			TestEqual(FString::Printf(TEXT("%s graph pin links"), *ArgumentName), Pin->LinkedTo.Num(), 0);
		}
	}

	// Compiles the widget blueprint and tests that the compile reports no error.
	void TestCompiles(const FString& When)
	{
		FKismetEditorUtilities::CompileBlueprint(WidgetBlueprint, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipGarbageCollection);
		TestTrue(FString::Printf(TEXT("Widget blueprint compiles %s"), *When), WidgetBlueprint->Status != BS_Error);
	}

	// Tests that ParameterName holds the literal ExpectedLiteral and Value is bound to Health, in the saved pins and in the
	// wrapper graph, and that the widget blueprint compiles.
	void TestFixturePins(const FString& ExpectedLiteral, const FString& When)
	{
		TestSourceLiteral(TEXT("ParameterName"), ExpectedLiteral);
		TestSourcePath(TEXT("Value"), TEXT("Health"));
		TestGraphUnlinked(TEXT("ParameterName"));
		TestGraphPath(TEXT("Value"), TEXT("Health"));
		TestCompiles(When);
	}

	// The wrapper graph pin of ParameterName.
	UEdGraphPin* FindParameterNameGraphPin()
	{
		const FMVVMBlueprintViewBinding* Binding = FindBinding();
		const UMVVMEditorSubsystem* MVVMEditorSubsystem = GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>();
		if (Binding == nullptr || MVVMEditorSubsystem == nullptr)
		{
			return nullptr;
		}
		return MVVMEditorSubsystem->GetConversionFunctionArgumentPin(WidgetBlueprint, *Binding, FMVVMBlueprintPinId(TArray<FName>{ FName(TEXT("ParameterName")) }), true);
	}

	// Links a MakeLiteralName(Value) node into ParameterName in the wrapper graph, as a nested conversion function would drive it.
	// Only the graph holds it: the saved pins keep ParameterName's literal. Its input is the ArgumentName "ParameterName.Value".
	UK2Node_CallFunction* LinkNestedConversionToParameterName()
	{
		UEdGraphPin* ParameterNamePin = FindParameterNameGraphPin();
		UEdGraph* Graph = ParameterNamePin != nullptr ? ParameterNamePin->GetOwningNode()->GetGraph() : nullptr;
		const UEdGraphSchema* Schema = Graph != nullptr ? Graph->GetSchema() : nullptr;
		const UFunction* MakeLiteralNameFunction = UKismetSystemLibrary::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, MakeLiteralName));
		if (ParameterNamePin == nullptr || Graph == nullptr || Schema == nullptr || MakeLiteralNameFunction == nullptr)
		{
			return nullptr;
		}

		FGraphNodeCreator<UK2Node_CallFunction> NodeCreator(*Graph);
		UK2Node_CallFunction* NestedNode = NodeCreator.CreateNode(false);
		NestedNode->SetFromFunction(MakeLiteralNameFunction);
		NodeCreator.Finalize();

		UEdGraphPin* ReturnPin = NestedNode->GetReturnValuePin();
		if (ReturnPin == nullptr || !Schema->TryCreateConnection(ReturnPin, ParameterNamePin))
		{
			return nullptr;
		}
		return NestedNode;
	}
END_DEFINE_SPEC(FMVVMTest_ConversionFunctionArgument)

void FMVVMTest_ConversionFunctionArgument::Define()
{
	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FTestAssetSandbox>(TEXT("MVVMToolSetTest"));
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	// A ViewModel float bound to an Image's Brush through Conv_SetScalarParameter(Brush, ParameterName, Value): the Value pin
	// is bound to the ViewModel's Health and ParameterName holds a literal. The ViewModel's SlotName and Shield can feed the
	// ParameterName and Value pins.
	BeforeEach([this]()
	{
		UBlueprint* ViewModel = UMVVMToolset::CreateViewModel(FString::Printf(TEXT("VM_ConversionArgument_%d"), TestCounter), Sandbox->Folder(), nullptr);
		WidgetBlueprint = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), FString::Printf(TEXT("WWidgetBlueprint_ConversionArgument_%d"), TestCounter++));
		if (!TestNotNull(TEXT("ViewModel created"), ViewModel) || !TestNotNull(TEXT("WidgetBlueprint created"), WidgetBlueprint))
		{
			return;
		}

		UMVVMToolset::AddViewModelProperty(ViewModel, TEXT("Health"), TEXT("float"), TEXT(""));
		UMVVMToolset::AddViewModelProperty(ViewModel, TEXT("SlotName"), TEXT("name"), TEXT(""));
		UMVVMToolset::AddViewModelProperty(ViewModel, TEXT("Shield"), TEXT("float"), TEXT(""));
		// The widget blueprint compiles in these tests, so it references the ViewModel's compiled class rather than its skeleton class.
		FKismetEditorUtilities::CompileBlueprint(ViewModel, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipGarbageCollection);
		ViewModelClass = ViewModel->GeneratedClass.Get();
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModel->GeneratedClass);

		UImage* Img = WidgetBlueprint->WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Img"));
		Img->bIsVariable = true;
		WidgetBlueprint->WidgetTree->RootWidget = Img;

		BindingId = UMVVMToolset::CreateViewBinding(WidgetBlueprint, TEXT("Health"), TEXT("Brush"), ViewModel->GeneratedClass, Img, TEXT("Conv_SetScalarParameter"));
		TestTrue(TEXT("Conv_SetScalarParameter binding created"), BindingId.IsValid());
	});

	AfterEach([this]()
	{
		WidgetBlueprint = nullptr;
		ViewModelClass = nullptr;
		BindingId.Invalidate();
	});

	It("SetConversionFunctionArgumentLiteral sets a literal that ListWidgetViewBindings reads back and recompiles only on a change", [this]()
	{
		if (!IsValid(WidgetBlueprint) || !BindingId.IsValid())
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		int32 CompileCount = 0;
		const FDelegateHandle CompiledHandle = WidgetBlueprint->OnCompiled().AddLambda([&CompileCount](UBlueprint*) { ++CompileCount; });
		ON_SCOPE_EXIT
		{
			WidgetBlueprint->OnCompiled().Remove(CompiledHandle);
		};

		FString Exception;
		Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentLiteral(WidgetBlueprint, BindingId, TEXT("ParameterName"), TEXT("Anim_StartValue")); });
		TestEqual(TEXT("Set raised no error"), Exception, FString());
		TestEqual(TEXT("Set recompiled the blueprint once"), CompileCount, 1);

		const TOptional<FMVVMViewBindingSource> Source = FindSource(TEXT("ParameterName"));
		if (TestTrue(TEXT("ListWidgetViewBindings reports ParameterName"), Source.IsSet()))
		{
			TestEqual(TEXT("Read-back value"), Source->Path, FString(TEXT("Anim_StartValue")));
			TestTrue(TEXT("Read-back is a literal"), Source->bIsLiteralValue);
		}

		// Same check as UMGToolSet.CompileWidgetBlueprint.
		FKismetEditorUtilities::CompileBlueprint(WidgetBlueprint, EBlueprintCompileOptions::SkipSave);
		TestTrue(TEXT("Widget blueprint compiles after the set"), WidgetBlueprint->Status != BS_Error);

		CompileCount = 0;
		Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentLiteral(WidgetBlueprint, BindingId, TEXT("ParameterName"), TEXT("Anim_StartValue")); });
		TestEqual(TEXT("Second set raised no error"), Exception, FString());
		TestEqual(TEXT("Second set did not recompile"), CompileCount, 0);
	});

	It("SetConversionFunctionArgumentLiteral and ClearConversionFunctionArgumentPath report the refusal reason as a script error", [this]()
	{
		if (!IsValid(WidgetBlueprint) || !BindingId.IsValid())
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		AddExpectedErrorPlain(TEXT("Failed to set conversion function argument"), EAutomationExpectedErrorFlags::Contains, 0);
		AddExpectedErrorPlain(TEXT("Failed to clear the path of conversion function argument"), EAutomationExpectedErrorFlags::Contains, 0);

		FString Exception;
		Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentLiteral(WidgetBlueprint, BindingId, TEXT("NoSuchPin"), TEXT("1")); });
		TestTrue(FString::Printf(TEXT("Set on an unknown pin reports it ('%s')"), *Exception), Exception.Contains(TEXT("has no input pin")));

		Exception = CallTool([this]() { UMVVMToolset::ClearConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("NoSuchPin")); });
		TestTrue(FString::Printf(TEXT("Clear on an unknown pin reports it ('%s')"), *Exception), Exception.Contains(TEXT("no such input pin")));

		Exception = CallTool([this]() { UMVVMToolset::ClearConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("ParameterName")); });
		TestTrue(FString::Printf(TEXT("Clear on a literal pin reports it is not bound ('%s')"), *Exception), Exception.Contains(TEXT("not bound to a property path")));

		const TOptional<FMVVMViewBindingSource> Source = FindSource(TEXT("Value"));
		TestTrue(TEXT("Value is still bound to a path"), Source.IsSet() && !Source->bIsLiteralValue);
	});

	It("ClearConversionFunctionArgumentPath turns a path-bound pin into a literal that can then be set, even when the blueprint fails to compile", [this]()
	{
		UMVVMEditorSubsystem* MVVMEditorSubsystem = GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>();
		if (!IsValid(WidgetBlueprint) || !BindingId.IsValid() || !IsValid(MVVMEditorSubsystem))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		const TOptional<FMVVMViewBindingSource> BoundSource = FindSource(TEXT("Value"));
		if (!TestTrue(TEXT("Value starts bound to a path"), BoundSource.IsSet() && !BoundSource->bIsLiteralValue))
		{
			return;
		}

		// A second binding without paths makes every compile of the blueprint fail; both edits are kept and a warning names the blueprint.
		MVVMEditorSubsystem->AddBinding(WidgetBlueprint);
		AddExpectedErrorPlain(TEXT("A source path is required, but not set."), EAutomationExpectedErrorFlags::Contains, 0);
		AddExpectedMessagePlain(FString::Printf(TEXT("widget blueprint '%s' failed to compile"), *WidgetBlueprint->GetPathName()), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);

		FString Exception;
		Exception = CallTool([this]() { UMVVMToolset::ClearConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("Value")); });
		TestEqual(TEXT("Clear raised no error"), Exception, FString());
		TestTrue(TEXT("The blueprint failed to compile"), WidgetBlueprint->Status == BS_Error);

		const TOptional<FMVVMViewBindingSource> ClearedSource = FindSource(TEXT("Value"));
		TestTrue(TEXT("Value is a literal after the clear"), ClearedSource.IsSet() && ClearedSource->bIsLiteralValue);

		Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentLiteral(WidgetBlueprint, BindingId, TEXT("Value"), TEXT("0.5")); });
		TestEqual(TEXT("Set raised no error"), Exception, FString());

		const TOptional<FMVVMViewBindingSource> SetSource = FindSource(TEXT("Value"));
		if (TestTrue(TEXT("ListWidgetViewBindings reports Value"), SetSource.IsSet()))
		{
			TestEqual(TEXT("Read-back value"), SetSource->Path, FString(TEXT("0.5")));
			TestTrue(TEXT("Read-back is a literal"), SetSource->bIsLiteralValue);
		}
	});

	It("SetConversionFunctionArgumentPath binds a second input to a ViewModel property that ListWidgetViewBindings and GetPathForConversionFunctionArgument read back, and recompiles", [this]()
	{
		UMVVMEditorSubsystem* MVVMEditorSubsystem = GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>();
		if (!IsValid(WidgetBlueprint) || !BindingId.IsValid() || ViewModelClass == nullptr || !IsValid(MVVMEditorSubsystem))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		int32 CompileCount = 0;
		const FDelegateHandle CompiledHandle = WidgetBlueprint->OnCompiled().AddLambda([&CompileCount](UBlueprint*) { ++CompileCount; });
		ON_SCOPE_EXIT
		{
			WidgetBlueprint->OnCompiled().Remove(CompiledHandle);
		};

		const FString Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("ParameterName"), TEXT("SlotName"), ViewModelClass); });
		TestEqual(TEXT("Set raised no error"), Exception, FString());
		TestEqual(TEXT("Set recompiled the blueprint once"), CompileCount, 1);
		TestTrue(TEXT("Widget blueprint compiles after the set"), WidgetBlueprint->Status != BS_Error);

		TestSourcePath(TEXT("ParameterName"), TEXT("SlotName"));
		TestSourcePath(TEXT("Value"), TEXT("Health"));

		const UMVVMBlueprintView* View = MVVMEditorSubsystem->GetView(WidgetBlueprint);
		const FMVVMBlueprintViewBinding* Binding = View ? View->GetBinding(BindingId) : nullptr;
		TestNotNull(TEXT("Binding"), Binding);
		if (Binding != nullptr)
		{
			const FName ParameterName(TEXT("ParameterName"));
			const FMVVMBlueprintPropertyPath Path = MVVMEditorSubsystem->GetPathForConversionFunctionArgument(WidgetBlueprint, *Binding, FMVVMBlueprintPinId(MakeArrayView(&ParameterName, 1)), true);
			const FString PathText = Path.ToString(WidgetBlueprint, false, false);
			TestTrue(FString::Printf(TEXT("GetPathForConversionFunctionArgument reads back '%s', which contains SlotName"), *PathText), Path.IsValid() && PathText.Contains(TEXT("SlotName")));
		}
	});

	It("SetConversionFunctionArgumentPath binds an input to a property of a widget, or of the widget blueprint itself when the context is omitted", [this]()
	{
		UWidget* Img = IsValid(WidgetBlueprint) ? WidgetBlueprint->WidgetTree->FindWidget(TEXT("Img")) : nullptr;
		if (Img == nullptr || !BindingId.IsValid())
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString Exception = CallTool([this, Img]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("Value"), TEXT("RenderOpacity"), Img); });
		TestEqual(TEXT("Widget path raised no error"), Exception, FString());
		TestTrue(TEXT("Widget blueprint compiles after the widget path"), WidgetBlueprint->Status != BS_Error);
		TestSourcePath(TEXT("Value"), TEXT("Img.RenderOpacity"));

		Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("Value"), TEXT("RenderOpacity")); });
		TestEqual(TEXT("Self path raised no error"), Exception, FString());
		TestTrue(TEXT("Widget blueprint compiles after the self path"), WidgetBlueprint->Status != BS_Error);
		// A path of the widget blueprint itself is reported under the widget blueprint's name.
		TestSourcePath(TEXT("Value"), WidgetBlueprint->GetFriendlyName() + TEXT(".RenderOpacity"));
	});

	It("SetConversionFunctionArgumentPath refuses an unknown binding, a direction without a conversion function, a pin that isn't an input, a property whose type doesn't fit and a widget of another widget blueprint, and keeps the pins' literal and path", [this]()
	{
		UWidget* Img = IsValid(WidgetBlueprint) ? WidgetBlueprint->WidgetTree->FindWidget(TEXT("Img")) : nullptr;
		if (Img == nullptr || !BindingId.IsValid() || ViewModelClass == nullptr)
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentLiteral(WidgetBlueprint, BindingId, TEXT("ParameterName"), TEXT("Anim_StartValue")); });
		TestEqual(TEXT("Literal on ParameterName raised no error"), Exception, FString());

		UWidgetBlueprint* OtherWidgetBlueprint = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("WWidgetBlueprint_ConversionArgumentOther")));
		if (!TestNotNull(TEXT("Other widget blueprint created"), OtherWidgetBlueprint))
		{
			return;
		}
		UImage* OtherImg = OtherWidgetBlueprint->WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Img"));
		OtherImg->bIsVariable = true;
		OtherWidgetBlueprint->WidgetTree->RootWidget = OtherImg;

		AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to set the path of conversion function argument")), EAutomationExpectedErrorFlags::Contains, 0);

		Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, FGuid::NewGuid(), TEXT("ParameterName"), TEXT("SlotName"), ViewModelClass); });
		TestTrue(FString::Printf(TEXT("An unknown binding is reported ('%s')"), *Exception), Exception.Contains(TEXT("Invalid BindingId")));

		// The binding is OneWayToDestination, so it has no destination-to-source conversion.
		Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("ParameterName"), TEXT("SlotName"), ViewModelClass, false); });
		TestTrue(FString::Printf(TEXT("A direction without a conversion function is reported ('%s')"), *Exception), Exception.Contains(TEXT("has no destination to source conversion function")));

		Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("NoSuchPin"), TEXT("SlotName"), ViewModelClass); });
		TestTrue(FString::Printf(TEXT("An unknown pin is reported ('%s')"), *Exception), Exception.Contains(TEXT("has no such input pin")));
		Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("ReturnValue"), TEXT("SlotName"), ViewModelClass); });
		TestTrue(FString::Printf(TEXT("The return value is reported as not an input ('%s')"), *Exception), Exception.Contains(TEXT("has no such input pin")));

		// An FSlateBrush can feed neither the FName ParameterName pin nor the float Value pin. Only these refusals edit the pins
		// before they restore them.
		Exception = CallTool([this, Img]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("ParameterName"), TEXT("Brush"), Img); });
		TestTrue(FString::Printf(TEXT("A path on the literal pin reports the type ('%s')"), *Exception), Exception.Contains(TEXT("couldn't connect")));
		TestFixturePins(TEXT("Anim_StartValue"), TEXT("after the refused path on the literal pin"));
		Exception = CallTool([this, Img]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("Value"), TEXT("Brush"), Img); });
		TestTrue(FString::Printf(TEXT("A path on the path-bound pin reports the type ('%s')"), *Exception), Exception.Contains(TEXT("couldn't connect")));
		TestFixturePins(TEXT("Anim_StartValue"), TEXT("after the refused path on the path-bound pin"));

		Exception = CallTool([this, OtherImg]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("Value"), TEXT("RenderOpacity"), OtherImg); });
		TestTrue(FString::Printf(TEXT("A widget of the other blueprint is reported ('%s')"), *Exception), Exception.Contains(TEXT("is not in the widget tree of the widget blueprint")));

		TestFixturePins(TEXT("Anim_StartValue"), TEXT("after all the refusals"));
	});

	It("One undo after SetConversionFunctionArgumentPath refuses a path changes nothing, in the saved pins or in the graph", [this]()
	{
		UWidget* Img = IsValid(WidgetBlueprint) ? WidgetBlueprint->WidgetTree->FindWidget(TEXT("Img")) : nullptr;
		if (Img == nullptr || !BindingId.IsValid())
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentLiteral(WidgetBlueprint, BindingId, TEXT("ParameterName"), TEXT("Anim_StartValue")); });
		TestEqual(TEXT("Literal on ParameterName raised no error"), Exception, FString());

		AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to set the path of conversion function argument")), EAutomationExpectedErrorFlags::Contains, 0);

		// The refused path and its restore are one undo step, so undoing it must not bring the refused path back.
		Exception = CallTool([this, Img]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("Value"), TEXT("Brush"), Img); });
		TestTrue(FString::Printf(TEXT("The refused path on Value reports the type ('%s')"), *Exception), Exception.Contains(TEXT("couldn't connect")));
		TestTrue(TEXT("Undo the refused path on Value"), GEditor->UndoTransaction());
		TestFixturePins(TEXT("Anim_StartValue"), TEXT("after undoing the refused path on Value"));

		Exception = CallTool([this, Img]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("ParameterName"), TEXT("Brush"), Img); });
		TestTrue(FString::Printf(TEXT("The refused path on ParameterName reports the type ('%s')"), *Exception), Exception.Contains(TEXT("couldn't connect")));
		TestTrue(TEXT("Undo the refused path on ParameterName"), GEditor->UndoTransaction());
		TestFixturePins(TEXT("Anim_StartValue"), TEXT("after undoing the refused path on ParameterName"));
	});

	It("SetConversionFunctionArgumentPath refuses an unknown binding or pin without compiling the ViewModel of the path", [this]()
	{
		UBlueprint* ViewModelBlueprint = UBlueprint::GetBlueprintFromClass(ViewModelClass);
		if (!IsValid(WidgetBlueprint) || !BindingId.IsValid() || ViewModelBlueprint == nullptr)
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		// Resolving a path on a ViewModel with uncompiled changes compiles it.
		UMVVMToolset::AddViewModelProperty(ViewModelBlueprint, TEXT("Armor"), TEXT("float"), TEXT(""));
		if (!TestFalse(TEXT("The ViewModel has uncompiled changes"), ViewModelBlueprint->IsUpToDate()))
		{
			return;
		}

		AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to set the path of conversion function argument")), EAutomationExpectedErrorFlags::Contains, 0);

		FString Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, FGuid::NewGuid(), TEXT("Value"), TEXT("Armor"), ViewModelClass); });
		TestTrue(FString::Printf(TEXT("An unknown binding is reported ('%s')"), *Exception), Exception.Contains(TEXT("Invalid BindingId")));
		Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("NoSuchPin"), TEXT("Armor"), ViewModelClass); });
		TestTrue(FString::Printf(TEXT("An unknown pin is reported ('%s')"), *Exception), Exception.Contains(TEXT("has no such input pin")));
		TestFalse(TEXT("The ViewModel wasn't compiled"), ViewModelBlueprint->IsUpToDate());
	});

	It("One undo after SetConversionFunctionArgumentPath restores the pin's previous literal", [this]()
	{
		if (!IsValid(WidgetBlueprint) || !BindingId.IsValid() || ViewModelClass == nullptr)
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentLiteral(WidgetBlueprint, BindingId, TEXT("ParameterName"), TEXT("Anim_StartValue")); });
		TestEqual(TEXT("Literal raised no error"), Exception, FString());
		Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("ParameterName"), TEXT("SlotName"), ViewModelClass); });
		TestEqual(TEXT("Path raised no error"), Exception, FString());
		TestSourcePath(TEXT("ParameterName"), TEXT("SlotName"));

		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestFixturePins(TEXT("Anim_StartValue"), TEXT("after the undo"));
	});

	It("One undo after SetConversionFunctionArgumentPath restores the pin's previous path", [this]()
	{
		if (!IsValid(WidgetBlueprint) || !BindingId.IsValid() || ViewModelClass == nullptr)
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		const FString Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("Value"), TEXT("Shield"), ViewModelClass); });
		TestEqual(TEXT("Path raised no error"), Exception, FString());
		TestSourcePath(TEXT("Value"), TEXT("Shield"));

		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestSourcePath(TEXT("Value"), TEXT("Health"));
		TestGraphPath(TEXT("Value"), TEXT("Health"));
		TestCompiles(TEXT("after the undo"));
	});

	It("ClearConversionFunctionArgumentPath turns a pin bound by SetConversionFunctionArgumentPath back into a literal that SetConversionFunctionArgumentLiteral can set", [this]()
	{
		if (!IsValid(WidgetBlueprint) || !BindingId.IsValid() || ViewModelClass == nullptr)
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("ParameterName"), TEXT("SlotName"), ViewModelClass); });
		TestEqual(TEXT("Path raised no error"), Exception, FString());
		TestSourcePath(TEXT("ParameterName"), TEXT("SlotName"));

		Exception = CallTool([this]() { UMVVMToolset::ClearConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("ParameterName")); });
		TestEqual(TEXT("Clear raised no error"), Exception, FString());
		const TOptional<FMVVMViewBindingSource> ClearedSource = FindSource(TEXT("ParameterName"));
		TestTrue(TEXT("ParameterName is a literal after the clear"), ClearedSource.IsSet() && ClearedSource->bIsLiteralValue);
		TestGraphUnlinked(TEXT("ParameterName"));

		Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentLiteral(WidgetBlueprint, BindingId, TEXT("ParameterName"), TEXT("Anim_StartValue")); });
		TestEqual(TEXT("Literal raised no error"), Exception, FString());
		TestFixturePins(TEXT("Anim_StartValue"), TEXT("after the round trip"));
	});

	It("SetConversionFunctionArgumentPath reads a dotted ArgumentName as a nested pin id, and refuses one that names no input, also under a linked nested node", [this]()
	{
		UMVVMEditorSubsystem* MVVMEditorSubsystem = GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>();
		if (!IsValid(WidgetBlueprint) || !BindingId.IsValid() || ViewModelClass == nullptr || !IsValid(MVVMEditorSubsystem))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to set the path of conversion function argument")), EAutomationExpectedErrorFlags::Contains, 0);

		FString Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("ParameterName.Value"), TEXT("SlotName"), ViewModelClass); });
		TestTrue(FString::Printf(TEXT("A dotted name under an unlinked input is reported ('%s')"), *Exception), Exception.Contains(TEXT("has no such input pin")));

		UK2Node_CallFunction* NestedNode = LinkNestedConversionToParameterName();
		TestNotNull(TEXT("Nested conversion function linked into ParameterName"), NestedNode);
		if (NestedNode == nullptr)
		{
			return;
		}

		Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("ParameterName.NoSuchPin"), TEXT("SlotName"), ViewModelClass); });
		TestTrue(FString::Printf(TEXT("A dotted name the nested node doesn't have is reported ('%s')"), *Exception), Exception.Contains(TEXT("has no such input pin")));
		Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("ParameterName."), TEXT("SlotName"), ViewModelClass); });
		TestTrue(FString::Printf(TEXT("A dotted name with an empty name is reported ('%s')"), *Exception), Exception.Contains(TEXT("has no such input pin")));
	});

	It("SetConversionFunctionArgumentPath refuses, before any change, a pin linked to a nested conversion function the saved pins don't hold, which ClearConversionFunctionArgumentPath then unlinks", [this]()
	{
		UWidget* Img = IsValid(WidgetBlueprint) ? WidgetBlueprint->WidgetTree->FindWidget(TEXT("Img")) : nullptr;
		if (Img == nullptr || !BindingId.IsValid() || ViewModelClass == nullptr)
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentLiteral(WidgetBlueprint, BindingId, TEXT("ParameterName"), TEXT("Anim_StartValue")); });
		TestEqual(TEXT("Literal on ParameterName raised no error"), Exception, FString());

		UK2Node_CallFunction* NestedNode = LinkNestedConversionToParameterName();
		TestNotNull(TEXT("Nested conversion function linked into ParameterName"), NestedNode);
		if (NestedNode == nullptr)
		{
			return;
		}

		AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to set the path of conversion function argument")), EAutomationExpectedErrorFlags::Contains, 0);

		// Setting any path first removes the nested node, so a path that fits is refused as well as one that doesn't.
		const int32 UndoQueueLength = GEditor->Trans->GetQueueLength();
		Exception = CallTool([this, Img]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("ParameterName"), TEXT("Brush"), Img); });
		TestTrue(FString::Printf(TEXT("A path that doesn't fit is refused ('%s')"), *Exception), Exception.Contains(TEXT("linked to something other than a property path")));
		Exception = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("ParameterName"), TEXT("SlotName"), ViewModelClass); });
		TestTrue(FString::Printf(TEXT("A path that fits is refused ('%s')"), *Exception), Exception.Contains(TEXT("linked to something other than a property path")));
		TestEqual(TEXT("The refusals added no undo step"), GEditor->Trans->GetQueueLength(), UndoQueueLength);

		const UEdGraphPin* ParameterNamePin = FindParameterNameGraphPin();
		TestNotNull(TEXT("ParameterName graph pin"), ParameterNamePin);
		if (ParameterNamePin != nullptr)
		{
			TestTrue(TEXT("ParameterName is still linked to the nested conversion function"), ParameterNamePin->LinkedTo.Num() == 1 && ParameterNamePin->LinkedTo[0]->GetOwningNode() == NestedNode);
		}
		TestSourceLiteral(TEXT("ParameterName"), TEXT("Anim_StartValue"));
		TestSourcePath(TEXT("Value"), TEXT("Health"));
		TestGraphPath(TEXT("Value"), TEXT("Health"));

		Exception = CallTool([this]() { UMVVMToolset::ClearConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("ParameterName")); });
		TestEqual(TEXT("Clear raised no error"), Exception, FString());
		TestGraphUnlinked(TEXT("ParameterName"));
	});

	It("SetConversionFunctionArgumentPath refuses, before any change, a pin with saved inputs of a nested conversion function the graph no longer links", [this]()
	{
		UMVVMEditorSubsystem* MVVMEditorSubsystem = GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>();
		UMVVMBlueprintView* View = IsValid(MVVMEditorSubsystem) ? MVVMEditorSubsystem->GetView(WidgetBlueprint) : nullptr;
		FMVVMBlueprintViewBinding* Binding = View != nullptr ? View->GetBinding(BindingId) : nullptr;
		UWidget* Img = IsValid(WidgetBlueprint) ? WidgetBlueprint->WidgetTree->FindWidget(TEXT("Img")) : nullptr;
		UK2Node_CallFunction* NestedNode = Binding != nullptr ? LinkNestedConversionToParameterName() : nullptr;
		UEdGraphPin* NestedReturnPin = NestedNode != nullptr ? NestedNode->GetReturnValuePin() : nullptr;
		if (MVVMEditorSubsystem == nullptr || Binding == nullptr || Img == nullptr || ViewModelClass == nullptr || NestedReturnPin == nullptr)
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		// The nested node's input is saved as ParameterName.Value; then the node is unlinked, as after it failed to rebuild.
		FString PathError;
		const FMVVMBlueprintPropertyPath SlotNamePath = MVVMEditorSubsystem->ResolvePropertyPath(WidgetBlueprint, ViewModelClass, TEXT("SlotName"), PathError);
		MVVMEditorSubsystem->SetPathForConversionFunctionArgument(WidgetBlueprint, *Binding, FMVVMBlueprintPinId(TArray<FName>{ FName(TEXT("ParameterName")), FName(TEXT("Value")) }), SlotNamePath, true);
		NestedReturnPin->BreakAllPinLinks();
		TestSourcePath(TEXT("ParameterName.Value"), TEXT("SlotName"));

		AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to set the path of conversion function argument")), EAutomationExpectedErrorFlags::Contains, 0);
		const FString Exception = CallTool([this, Img]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("ParameterName"), TEXT("Brush"), Img); });
		TestTrue(FString::Printf(TEXT("A pin with saved nested inputs is refused ('%s')"), *Exception), Exception.Contains(TEXT("has saved inputs of one")));
		TestSourcePath(TEXT("ParameterName.Value"), TEXT("SlotName"));
	});

	It("SetConversionFunctionArgumentPath refuses, before any change, a pin holding a saved nested conversion function the graph no longer links, which ClearConversionFunctionArgumentPath then removes", [this]()
	{
		UMVVMEditorSubsystem* MVVMEditorSubsystem = GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>();
		UMVVMBlueprintView* View = IsValid(MVVMEditorSubsystem) ? MVVMEditorSubsystem->GetView(WidgetBlueprint) : nullptr;
		FMVVMBlueprintViewBinding* Binding = View != nullptr ? View->GetBinding(BindingId) : nullptr;
		UMVVMBlueprintViewConversionFunction* ConversionFunction = Binding != nullptr ? Binding->Conversion.GetConversionFunction(true) : nullptr;
		UWidget* Img = IsValid(WidgetBlueprint) ? WidgetBlueprint->WidgetTree->FindWidget(TEXT("Img")) : nullptr;
		UK2Node_CallFunction* NestedNode = ConversionFunction != nullptr ? LinkNestedConversionToParameterName() : nullptr;
		UEdGraphPin* NestedReturnPin = NestedNode != nullptr ? NestedNode->GetReturnValuePin() : nullptr;
		if (ConversionFunction == nullptr || Img == nullptr || NestedReturnPin == nullptr)
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		// Re-saving the pins from the graph saves the nested node on ParameterName as a path without a source, with no inputs saved
		// under it; then the node is unlinked, as after it failed to rebuild.
		ConversionFunction->UpdatePinValues(WidgetBlueprint);
		NestedReturnPin->BreakAllPinLinks();
		const FMVVMBlueprintPinId ParameterNameId(TArray<FName>{ FName(TEXT("ParameterName")) });
		auto HoldsNestedConversion = [ConversionFunction, &ParameterNameId]()
		{
			const FMVVMBlueprintPin* SavedPin = ConversionFunction->GetPins().FindByPredicate([&ParameterNameId](const FMVVMBlueprintPin& Other) { return Other.GetId() == ParameterNameId; });
			return SavedPin != nullptr && SavedPin->GetPath().HasPaths() && !SavedPin->GetPath().IsValid();
		};
		TestTrue(TEXT("ParameterName holds the nested conversion function as a saved path without a source"), HoldsNestedConversion());

		AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to set the path of conversion function argument")), EAutomationExpectedErrorFlags::Contains, 0);
		const FString Exception = CallTool([this, Img]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("ParameterName"), TEXT("Brush"), Img); });
		TestTrue(FString::Printf(TEXT("A pin holding a saved nested conversion function is refused ('%s')"), *Exception), Exception.Contains(TEXT("holds a saved one the graph doesn't link")));
		TestTrue(TEXT("ParameterName still holds the nested conversion function"), HoldsNestedConversion());

		// The fix the refusal names: Clear removes the saved nested conversion function, and a path that fits can then be set.
		const FString ClearException = CallTool([this]() { UMVVMToolset::ClearConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("ParameterName")); });
		TestEqual(TEXT("Clear raised no error"), ClearException, FString());
		TestFalse(TEXT("ParameterName no longer holds the nested conversion function"), HoldsNestedConversion());
		const FString SetException = CallTool([this]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("ParameterName"), TEXT("SlotName"), ViewModelClass); });
		TestEqual(TEXT("A path that fits is then set"), SetException, FString());
		TestSourcePath(TEXT("ParameterName"), TEXT("SlotName"));
	});

	It("CreateViewBinding refuses, for a setter destination, a conversion with an MVVMBindToDestination input, and adds no binding", [this]()
	{
		UWidget* Img = IsValid(WidgetBlueprint) ? WidgetBlueprint->WidgetTree->FindWidget(TEXT("Img")) : nullptr;
		if (Img == nullptr || ViewModelClass == nullptr)
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to create view binding")), EAutomationExpectedErrorFlags::Contains, 0);

		// The editor would bind Brush, the input Conv_SetScalarParameter changes, to SetBrush, which has no value to read.
		const int32 BindingCount = UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint).Num();
		FGuid SetterBindingId;
		const FString Exception = CallTool([this, Img, &SetterBindingId]() { SetterBindingId = UMVVMToolset::CreateViewBinding(WidgetBlueprint, TEXT("Health"), TEXT("SetBrush"), ViewModelClass, Img, TEXT("Conv_SetScalarParameter")); });
		TestFalse(TEXT("No binding created for the setter"), SetterBindingId.IsValid());
		TestTrue(FString::Printf(TEXT("The refusal says the conversion can't convert ('%s')"), *Exception), Exception.Contains(TEXT("can't convert")));
		TestEqual(TEXT("No binding left behind"), UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint).Num(), BindingCount);
	});
}

BEGIN_DEFINE_SPEC(FMVVMTest_SetterDestination,
	"AIAssistant.Toolsets.MVVM.SetterDestination", MVVMToolSetTest::Flags)
	TUniquePtr<FTestAssetSandbox> Sandbox;
	UWidgetBlueprint* WidgetBlueprint = nullptr;
	UTextBlock* Label = nullptr;
	UClass* ViewModelClass = nullptr;
	UClass* OtherViewModelClass = nullptr;

	// Calls a tool with a script context and returns the script errors it raised.
	FString CallTool(TFunction<void()> Tool)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler LocalHandler;
		LocalHandler.CaptureErrorsIn([&Tool]()
		{
			Tool();
		});
		return LocalHandler.GetException();
	}

	// The description ListWidgetViewBindings gives of the binding BindingId, if any.
	TOptional<FMVVMViewBindingDescription> FindBinding(const FGuid& BindingId)
	{
		for (const FMVVMViewBindingDescription& BindingDescription : UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint))
		{
			if (BindingDescription.BindingId == BindingId)
			{
				return BindingDescription;
			}
		}
		return {};
	}

	// Tests that the binding BindingId's source-to-destination conversion function reads, on its input ArgumentName, a path that
	// contains ExpectedPath: in the saved pins ListWidgetViewBindings reads, and in the wrapper graph the compile reads.
	void TestConversionInput(const FGuid& BindingId, const FString& ArgumentName, const FString& ExpectedPath)
	{
		const TOptional<FMVVMViewBindingDescription> FoundBinding = FindBinding(BindingId);
		if (!TestTrue(TEXT("ListWidgetViewBindings reports the binding"), FoundBinding.IsSet()))
		{
			return;
		}

		const FMVVMViewBindingSource* Source = FoundBinding->SourceToDestinationConversion.Sources.FindByPredicate([&ArgumentName](const FMVVMViewBindingSource& Other) { return Other.ArgumentName == ArgumentName; });
		TestNotNull(*FString::Printf(TEXT("ListWidgetViewBindings reports %s"), *ArgumentName), Source);
		if (Source != nullptr)
		{
			TestFalse(FString::Printf(TEXT("%s read-back is a path"), *ArgumentName), Source->bIsLiteralValue);
			TestTrue(FString::Printf(TEXT("%s read-back '%s' contains '%s'"), *ArgumentName, *Source->Path, *ExpectedPath), Source->Path.Contains(ExpectedPath));
		}

		UMVVMEditorSubsystem* MVVMEditorSubsystem = GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>();
		const UMVVMBlueprintView* View = MVVMEditorSubsystem ? MVVMEditorSubsystem->GetView(WidgetBlueprint) : nullptr;
		const FMVVMBlueprintViewBinding* Binding = View ? View->GetBinding(BindingId) : nullptr;
		TestNotNull(TEXT("Binding"), Binding);
		if (Binding != nullptr && MVVMEditorSubsystem != nullptr)
		{
			const FMVVMBlueprintPinId PinId(TArray<FName>{ FName(*ArgumentName) });
			const FMVVMBlueprintPropertyPath Path = MVVMEditorSubsystem->GetPathForConversionFunctionArgument(WidgetBlueprint, *Binding, PinId, true);
			const FString PathText = Path.ToString(WidgetBlueprint, false, false);
			TestTrue(FString::Printf(TEXT("%s graph path '%s' contains '%s'"), *ArgumentName, *PathText, *ExpectedPath), Path.IsValid() && PathText.Contains(ExpectedPath));
		}
	}

	// Compiles the widget blueprint and tests that the compile reports no error.
	void TestCompiles(const FString& When)
	{
		FKismetEditorUtilities::CompileBlueprint(WidgetBlueprint, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipGarbageCollection);
		TestTrue(FString::Printf(TEXT("Widget blueprint compiles %s"), *When), WidgetBlueprint->Status != BS_Error);
	}
END_DEFINE_SPEC(FMVVMTest_SetterDestination)

void FMVVMTest_SetterDestination::Define()
{
	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FTestAssetSandbox>(TEXT("MVVMToolSetTest"));
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	// A TextBlock Label, whose SetText(FText) is the setter destination, a ViewModel with Count (int) and SlotName (name), and
	// another ViewModel with Digits (int), all compiled.
	BeforeEach([this]()
	{
		WidgetBlueprint = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("WWidgetBlueprint_SetterDestination")));
		UBlueprint* ViewModel = UMVVMToolset::CreateViewModel(FTestAssetSandbox::UniqueName(TEXT("VM_SetterDestination")), Sandbox->Folder(), nullptr);
		UBlueprint* OtherViewModel = UMVVMToolset::CreateViewModel(FTestAssetSandbox::UniqueName(TEXT("VM_SetterDestinationOther")), Sandbox->Folder(), nullptr);
		if (!TestNotNull(TEXT("WidgetBlueprint created"), WidgetBlueprint) || !TestNotNull(TEXT("ViewModel created"), ViewModel) || !TestNotNull(TEXT("Other ViewModel created"), OtherViewModel))
		{
			return;
		}

		UMVVMToolset::AddViewModelProperty(ViewModel, TEXT("Count"), TEXT("int"), TEXT(""));
		UMVVMToolset::AddViewModelProperty(ViewModel, TEXT("SlotName"), TEXT("name"), TEXT(""));
		UMVVMToolset::AddViewModelProperty(OtherViewModel, TEXT("Digits"), TEXT("int"), TEXT(""));
		FKismetEditorUtilities::CompileBlueprint(ViewModel, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipGarbageCollection);
		FKismetEditorUtilities::CompileBlueprint(OtherViewModel, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipGarbageCollection);
		ViewModelClass = ViewModel->GeneratedClass.Get();
		OtherViewModelClass = OtherViewModel->GeneratedClass.Get();
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModelClass);
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, OtherViewModelClass);

		Label = WidgetBlueprint->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Label"));
		Label->bIsVariable = true;
		WidgetBlueprint->WidgetTree->RootWidget = Label;
		FKismetEditorUtilities::CompileBlueprint(WidgetBlueprint, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipGarbageCollection);
	});

	AfterEach([this]()
	{
		WidgetBlueprint = nullptr;
		Label = nullptr;
		ViewModelClass = nullptr;
		OtherViewModelClass = nullptr;
	});

	It("CreateViewBinding binds through a named one-input conversion function to a setter destination", [this]()
	{
		if (!IsValid(WidgetBlueprint) || Label == nullptr || ViewModelClass == nullptr)
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FGuid BindingId;
		const FString Exception = CallTool([this, &BindingId]() { BindingId = UMVVMToolset::CreateViewBinding(WidgetBlueprint, TEXT("SlotName"), TEXT("SetText"), ViewModelClass, Label, TEXT("Conv_NameToText")); });
		TestEqual(TEXT("Create raised no error"), Exception, FString());
		if (!TestTrue(TEXT("Binding created"), BindingId.IsValid()))
		{
			return;
		}

		const TOptional<FMVVMViewBindingDescription> Description = FindBinding(BindingId);
		if (TestTrue(TEXT("ListWidgetViewBindings reports the binding"), Description.IsSet()))
		{
			TestEqual(TEXT("Conversion function"), Description->SourceToDestinationConversion.FunctionName, FString(TEXT("Conv_NameToText")));
			TestTrue(FString::Printf(TEXT("Destination '%s' is the setter"), *Description->DestinationPath), Description->DestinationPath.Contains(TEXT("SetText")));
		}
		TestConversionInput(BindingId, TEXT("InName"), TEXT("SlotName"));
		TestCompiles(TEXT("with the binding"));
	});

	It("CreateViewBinding binds through a named conversion function with several inputs to a setter destination, and SetConversionFunctionArgumentPath binds another input to a second ViewModel's property", [this]()
	{
		if (!IsValid(WidgetBlueprint) || Label == nullptr || ViewModelClass == nullptr || OtherViewModelClass == nullptr)
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		// Conv_IntToText(Value, bAlwaysSign, bUseGrouping, MinimumIntegralDigits, MaximumIntegralDigits): the int source feeds Value,
		// its first int input.
		FGuid BindingId;
		FString Exception = CallTool([this, &BindingId]() { BindingId = UMVVMToolset::CreateViewBinding(WidgetBlueprint, TEXT("Count"), TEXT("SetText"), ViewModelClass, Label, TEXT("Conv_IntToText")); });
		TestEqual(TEXT("Create raised no error"), Exception, FString());
		if (!TestTrue(TEXT("Binding created"), BindingId.IsValid()))
		{
			return;
		}

		const TOptional<FMVVMViewBindingDescription> Description = FindBinding(BindingId);
		if (TestTrue(TEXT("ListWidgetViewBindings reports the binding"), Description.IsSet()))
		{
			TestEqual(TEXT("Conversion function"), Description->SourceToDestinationConversion.FunctionName, FString(TEXT("Conv_IntToText")));
		}
		TestConversionInput(BindingId, TEXT("Value"), TEXT("Count"));

		Exception = CallTool([this, BindingId]() { UMVVMToolset::SetConversionFunctionArgumentPath(WidgetBlueprint, BindingId, TEXT("MinimumIntegralDigits"), TEXT("Digits"), OtherViewModelClass); });
		TestEqual(TEXT("Path on MinimumIntegralDigits raised no error"), Exception, FString());
		TestCompiles(TEXT("with both inputs bound"));
		TestConversionInput(BindingId, TEXT("Value"), TEXT("Count"));
		TestConversionInput(BindingId, TEXT("MinimumIntegralDigits"), TEXT("Digits"));
	});

	It("CreateViewBinding refuses a named conversion function whose return type doesn't fit the setter's argument, and adds no binding", [this]()
	{
		if (!IsValid(WidgetBlueprint) || Label == nullptr || ViewModelClass == nullptr)
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to create view binding")), EAutomationExpectedErrorFlags::Contains, 0);

		// Conv_NameToText returns an FText, and SetRenderOpacity takes a float.
		FGuid BindingId;
		const FString Exception = CallTool([this, &BindingId]() { BindingId = UMVVMToolset::CreateViewBinding(WidgetBlueprint, TEXT("SlotName"), TEXT("SetRenderOpacity"), ViewModelClass, Label, TEXT("Conv_NameToText")); });
		TestFalse(TEXT("No binding created"), BindingId.IsValid());
		TestTrue(FString::Printf(TEXT("The refusal says the conversion can't convert ('%s')"), *Exception), Exception.Contains(TEXT("can't convert")));
		TestEqual(TEXT("No binding left behind"), UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint).Num(), 0);
	});

	It("CreateViewBinding binds through a named conversion function whose input takes a base class of the source to a setter destination", [this]()
	{
		if (!IsValid(WidgetBlueprint) || Label == nullptr)
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, UMVVMTestConversionSourcesViewModel::StaticClass());
		FKismetEditorUtilities::CompileBlueprint(WidgetBlueprint, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipGarbageCollection);

		// Conv_ObjectToText takes a UObject, and Icon is a UTexture2D.
		FGuid BindingId;
		const FString Exception = CallTool([this, &BindingId]() { BindingId = UMVVMToolset::CreateViewBinding(WidgetBlueprint, TEXT("Icon"), TEXT("SetText"), UMVVMTestConversionSourcesViewModel::StaticClass(), Label, TEXT("Conv_ObjectToText")); });
		TestEqual(TEXT("Create raised no error"), Exception, FString());
		if (!TestTrue(TEXT("Binding created"), BindingId.IsValid()))
		{
			return;
		}

		const TOptional<FMVVMViewBindingDescription> FoundBinding = FindBinding(BindingId);
		if (TestTrue(TEXT("ListWidgetViewBindings reports the binding"), FoundBinding.IsSet()))
		{
			TestEqual(TEXT("Conversion function"), FoundBinding->SourceToDestinationConversion.FunctionName, FString(TEXT("Conv_ObjectToText")));
		}
		TestConversionInput(BindingId, TEXT("InObj"), TEXT("Icon"));
		TestCompiles(TEXT("with the binding"));
	});

	// Disabled on this branch: the target project's conversion-function list lacks MVVMK2Node_MakeBrushFromSoftTexture
	// (a project config difference, not the port).
	xIt("CreateViewBinding refuses a named conversion node whose input or result fits only the element type of an array, and adds no binding", [this]()
	{
		UWidgetBlueprint* ImageWidgetBlueprint = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("WWidgetBlueprint_SetterDestinationImage")));
		TestNotNull(TEXT("Image widget blueprint created"), ImageWidgetBlueprint);
		if (ImageWidgetBlueprint == nullptr)
		{
			return;
		}

		UImage* Img = ImageWidgetBlueprint->WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Img"));
		Img->bIsVariable = true;
		ImageWidgetBlueprint->WidgetTree->RootWidget = Img;
		ImageWidgetBlueprint->OnVariableAdded(Img->GetFName());
		UMVVMToolset::AddViewModelToWidget(ImageWidgetBlueprint, UMVVMTestConversionSourcesViewModel::StaticClass());
		FKismetEditorUtilities::CompileBlueprint(ImageWidgetBlueprint, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipGarbageCollection);

		// The refusals come from the connection checks only when the project has the nodes, as Fortnite's AllowedList does through
		// K2Node_LoadAsset.
		const TArray<FMVVMViewConversionFunctionDescription> ConversionFunctions = UMVVMToolset::ListConversionFunctions(ImageWidgetBlueprint);
		for (const TCHAR* NodeName : { TEXT("MVVMK2Node_MakeBrushFromSoftTexture"), TEXT("K2Node_LoadAssets") })
		{
			TestTrue(FString::Printf(TEXT("The project has %s as a conversion function"), NodeName), ConversionFunctions.ContainsByPredicate([NodeName](const FMVVMViewConversionFunctionDescription& ConversionFunction)
			{
				const UClass* NodeClass = ConversionFunction.ConversionNode.Get();
				return NodeClass != nullptr && NodeClass->GetFName() == FName(NodeName);
			}));
		}

		AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to create view binding")), EAutomationExpectedErrorFlags::Contains, 0);

		// The editor gives an int array the node's Width input, an int, because it matches a node's inputs ignoring array shape;
		// the graph can't connect the array to it, for a setter or a property destination.
		FGuid BindingId;
		FString Exception = CallTool([ImageWidgetBlueprint, Img, &BindingId]() { BindingId = UMVVMToolset::CreateViewBinding(ImageWidgetBlueprint, TEXT("Numbers"), TEXT("SetBrush"), UMVVMTestConversionSourcesViewModel::StaticClass(), Img, TEXT("MVVMK2Node_MakeBrushFromSoftTexture")); });
		TestFalse(TEXT("No binding created for the setter"), BindingId.IsValid());
		TestTrue(FString::Printf(TEXT("The refusal for the setter says the conversion can't convert ('%s')"), *Exception), Exception.Contains(TEXT("can't convert")));
		Exception = CallTool([ImageWidgetBlueprint, Img, &BindingId]() { BindingId = UMVVMToolset::CreateViewBinding(ImageWidgetBlueprint, TEXT("Numbers"), TEXT("Brush"), UMVVMTestConversionSourcesViewModel::StaticClass(), Img, TEXT("MVVMK2Node_MakeBrushFromSoftTexture")); });
		TestFalse(TEXT("No binding created for the property"), BindingId.IsValid());
		TestTrue(FString::Printf(TEXT("The refusal for the property says the conversion can't convert ('%s')"), *Exception), Exception.Contains(TEXT("can't convert")));

		// The async node's result is an array of objects, which its graph can't connect to the setter's one object.
		Exception = CallTool([ImageWidgetBlueprint, Img, &BindingId]() { BindingId = UMVVMToolset::CreateViewBinding(ImageWidgetBlueprint, TEXT("SoftObjects"), TEXT("SetBrushResourceObject"), UMVVMTestConversionSourcesViewModel::StaticClass(), Img, TEXT("K2Node_LoadAssets")); });
		TestFalse(TEXT("No binding created for an array result"), BindingId.IsValid());
		TestTrue(FString::Printf(TEXT("The refusal for an array result says the conversion can't convert ('%s')"), *Exception), Exception.Contains(TEXT("can't convert")));
		TestEqual(TEXT("No binding left behind"), UMVVMToolset::ListWidgetViewBindings(ImageWidgetBlueprint).Num(), 0);
	});
}

// ============================================================================
// Condition Tests
// ============================================================================

BEGIN_DEFINE_SPEC(FMVVMTest_Conditions,
	"AIAssistant.Toolsets.MVVM.Conditions", MVVMToolSetTest::Flags)
	TUniquePtr<FTestAssetSandbox> Sandbox;
	int32 TestCounter = 0;
	bool bAllowConditionBindingBefore = true;
	TUniquePtr<UE::ToolsetRegistry::FToolCallExceptionHandler> Handler;
	// Img (the root widget) and the variables bFlag (bool) and Label (string), compiled.
	UWidgetBlueprint* WidgetBlueprint = nullptr;
	UWidget* Img = nullptr;

	UMVVMBlueprintViewCondition* AddFlagCondition()
	{
		UMVVMBlueprintViewCondition* Condition = nullptr;
		Handler->CaptureErrorsIn([&]()
		{
			Condition = UMVVMToolset::AddViewCondition(WidgetBlueprint, TEXT("bFlag"), TEXT("SetOpacity"), EMVVMConditionOperation::Equal, 1.0f, nullptr, Img);
		});
		return Condition;
	}
END_DEFINE_SPEC(FMVVMTest_Conditions)

void FMVVMTest_Conditions::Define()
{
	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FTestAssetSandbox>(TEXT("MVVMToolSetTest"));
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	BeforeEach([this]()
	{
		Handler = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
		bAllowConditionBindingBefore = GetDefault<UMVVMDeveloperProjectSettings>()->bAllowConditionBinding;
		GetMutableDefault<UMVVMDeveloperProjectSettings>()->bAllowConditionBinding = true;

		WidgetBlueprint = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), FString::Printf(TEXT("WWidgetBlueprint_Conditions_%d"), TestCounter++));
		if (!IsValid(WidgetBlueprint))
		{
			return;
		}

		Img = WidgetBlueprint->WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Img"));
		WidgetBlueprint->WidgetTree->RootWidget = Img;

		FEdGraphPinType BoolType;
		BoolType.PinCategory = UEdGraphSchema_K2::PC_Boolean;
		FBlueprintEditorUtils::AddMemberVariable(WidgetBlueprint, TEXT("bFlag"), BoolType);
		FEdGraphPinType StringType;
		StringType.PinCategory = UEdGraphSchema_K2::PC_String;
		FBlueprintEditorUtils::AddMemberVariable(WidgetBlueprint, TEXT("Label"), StringType);
		FKismetEditorUtilities::CompileBlueprint(WidgetBlueprint, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipGarbageCollection);
	});

	AfterEach([this]()
	{
		GetMutableDefault<UMVVMDeveloperProjectSettings>()->bAllowConditionBinding = bAllowConditionBindingBefore;
		Handler.Reset();
		WidgetBlueprint = nullptr;
		Img = nullptr;
	});

	It("AddViewCondition adds a condition visible via ListViewConditions, undone in one step", [this]()
	{
		if (!TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint))
		{
			return;
		}

		UMVVMBlueprintViewCondition* Condition = AddFlagCondition();
		TestTrue(TEXT("Add raised no error"), Handler->GetException().IsEmpty());
		TestNotNull(TEXT("Add returns the condition"), Condition);

		const TArray<FMVVMViewConditionDescription> Descriptions = UMVVMToolset::ListViewConditions(WidgetBlueprint);
		if (TestEqual(TEXT("One condition listed"), Descriptions.Num(), 1))
		{
			TestTrue(TEXT("Listed condition"), Descriptions[0].Condition == Condition);
			TestEqual(TEXT("Source path"), Descriptions[0].SourcePath, WidgetBlueprint->GetName() + TEXT(".bFlag"));
			TestEqual(TEXT("Destination path"), Descriptions[0].DestinationPath, FString(TEXT("Img.SetOpacity")));
			TestTrue(TEXT("Operation"), Descriptions[0].Operation == EMVVMConditionOperation::Equal);
			TestEqual(TEXT("Value"), Descriptions[0].Value, 1.0f);
			TestEqual(TEXT("No compile errors"), FString::Join(Descriptions[0].CompileErrors, TEXT(" ")), FString());
		}
		TestTrue(TEXT("Widget blueprint compiles"), WidgetBlueprint->Status != BS_Error);

		GEditor->UndoTransaction();
		TestEqual(TEXT("Undo removed the condition"), UMVVMToolset::ListViewConditions(WidgetBlueprint).Num(), 0);
	});

	It("SetViewConditionOperation changes the comparison of a condition", [this]()
	{
		if (!TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint))
		{
			return;
		}

		UMVVMBlueprintViewCondition* Condition = AddFlagCondition();
		bool bSet = false;
		Handler->CaptureErrorsIn([&]()
		{
			bSet = UMVVMToolset::SetViewConditionOperation(WidgetBlueprint, Condition, EMVVMConditionOperation::BetweenInclusive, 2.0f, 5.0f);
		});
		TestTrue(TEXT("Set raised no error"), Handler->GetException().IsEmpty());
		TestTrue(TEXT("Set returns true"), bSet);
		TestTrue(TEXT("Operation"), Condition->GetOperation() == EMVVMConditionOperation::BetweenInclusive);
		TestEqual(TEXT("Value"), Condition->GetOperationValue(), 2.0f);
		TestEqual(TEXT("MaxValue"), Condition->GetOperationMaxValue(), 5.0f);
	});

	It("RemoveViewCondition removes the condition", [this]()
	{
		if (!TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint))
		{
			return;
		}

		UMVVMBlueprintViewCondition* Condition = AddFlagCondition();
		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::RemoveViewCondition(WidgetBlueprint, Condition);
		});
		TestTrue(TEXT("Remove raised no error"), Handler->GetException().IsEmpty());
		TestEqual(TEXT("No condition listed"), UMVVMToolset::ListViewConditions(WidgetBlueprint).Num(), 0);
	});

	It("AddViewCondition with an unsupported source type returns null and adds no condition", [this]()
	{
		AddExpectedError(TEXT("Failed to add view condition"), EAutomationExpectedErrorFlags::Contains, -1);
		if (!TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint))
		{
			return;
		}

		UMVVMBlueprintViewCondition* Condition = nullptr;
		Handler->CaptureErrorsIn([&]()
		{
			Condition = UMVVMToolset::AddViewCondition(WidgetBlueprint, TEXT("Label"), TEXT("SetOpacity"), EMVVMConditionOperation::Equal, 1.0f, nullptr, Img);
		});
		TestNull(TEXT("Add returns null"), Condition);
		TestTrue(TEXT("Error names the supported types"), Handler->GetException().Contains(TEXT("Supported source types")));
		TestEqual(TEXT("No condition listed"), UMVVMToolset::ListViewConditions(WidgetBlueprint).Num(), 0);
	});

	It("AddViewCondition while condition bindings are disabled returns null", [this]()
	{
		AddExpectedError(TEXT("Failed to add view condition"), EAutomationExpectedErrorFlags::Contains, -1);
		if (!TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint))
		{
			return;
		}

		GetMutableDefault<UMVVMDeveloperProjectSettings>()->bAllowConditionBinding = false;
		TestNull(TEXT("Add returns null"), AddFlagCondition());
		TestTrue(TEXT("Error names the setting"), Handler->GetException().Contains(TEXT("bAllowConditionBinding")));
	});

	It("SetViewConditionOperation and RemoveViewCondition with a removed condition raise an error", [this]()
	{
		AddExpectedError(TEXT("view condition"), EAutomationExpectedErrorFlags::Contains, -1);
		if (!TestNotNull(TEXT("WidgetBlueprint valid"), WidgetBlueprint))
		{
			return;
		}

		UMVVMBlueprintViewCondition* Condition = AddFlagCondition();
		UMVVMToolset::RemoveViewCondition(WidgetBlueprint, Condition);

		bool bSet = true;
		Handler->CaptureErrorsIn([&]()
		{
			bSet = UMVVMToolset::SetViewConditionOperation(WidgetBlueprint, Condition, EMVVMConditionOperation::NotEqual, 0.0f);
		});
		TestFalse(TEXT("Set returns false"), bSet);
		TestTrue(TEXT("Set error"), Handler->GetException().Contains(TEXT("is not in the MVVM View")));

		Handler = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
		Handler->CaptureErrorsIn([&]()
		{
			UMVVMToolset::RemoveViewCondition(WidgetBlueprint, Condition);
		});
		TestTrue(TEXT("Remove error"), Handler->GetException().Contains(TEXT("is not in the MVVM View")));
	});
}

// ============================================================================
// Event Argument Tests
// ============================================================================

BEGIN_DEFINE_SPEC(FMVVMTest_EventArgument,
	"AIAssistant.Toolsets.MVVM.EventArgument", MVVMToolSetTest::Flags)
	TUniquePtr<FTestAssetSandbox> Sandbox;
	UWidgetBlueprint* WidgetBlueprint = nullptr;
	UMVVMBlueprintViewEvent* EventA = nullptr;
	UMVVMBlueprintViewEvent* EventB = nullptr;

	// Calls a tool with a script context and returns the script errors it raised.
	FString CallTool(TFunction<void()> Tool)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler LocalHandler;
		LocalHandler.CaptureErrorsIn([&Tool]()
		{
			Tool();
		});
		return LocalHandler.GetException();
	}

	// Tests that ListWidgetViewEventBindings reports Expected as the Index literal of the event raised by the widget WidgetName.
	void TestIndexLiteral(UWidgetBlueprint* InWidgetBlueprint, FName WidgetName, const FString& Expected)
	{
		for (const FMVVMViewEventBindingDescription& EventDescription : UMVVMToolset::ListWidgetViewEventBindings(InWidgetBlueprint))
		{
			const FMVVMViewBindingSource* Source = EventDescription.Arguments.FindByPredicate([](const FMVVMViewBindingSource& Other) { return Other.ArgumentName == TEXT("Index"); });
			if (EventDescription.EventWidgetName == WidgetName && Source != nullptr)
			{
				TestEqual(FString::Printf(TEXT("%s Index read-back value"), *WidgetName.ToString()), Source->Path, Expected);
				TestTrue(FString::Printf(TEXT("%s Index read-back is a literal"), *WidgetName.ToString()), Source->bIsLiteralValue);
				return;
			}
		}
		AddError(FString::Printf(TEXT("ListWidgetViewEventBindings reports no Index for %s"), *WidgetName.ToString()));
	}

	// Tests that ListWidgetViewEventBindings reports the Index of the event raised by the widget WidgetName as a path that contains Expected.
	void TestIndexPath(FName WidgetName, const FString& Expected)
	{
		for (const FMVVMViewEventBindingDescription& EventDescription : UMVVMToolset::ListWidgetViewEventBindings(WidgetBlueprint))
		{
			const FMVVMViewBindingSource* Source = EventDescription.Arguments.FindByPredicate([](const FMVVMViewBindingSource& Other) { return Other.ArgumentName == TEXT("Index"); });
			if (EventDescription.EventWidgetName == WidgetName && Source != nullptr)
			{
				TestFalse(FString::Printf(TEXT("%s Index read-back is a path"), *WidgetName.ToString()), Source->bIsLiteralValue);
				TestTrue(FString::Printf(TEXT("%s Index read-back '%s' contains '%s'"), *WidgetName.ToString(), *Source->Path, *Expected), Source->Path.Contains(Expected));
				return;
			}
		}
		AddError(FString::Printf(TEXT("ListWidgetViewEventBindings reports no Index for %s"), *WidgetName.ToString()));
	}
END_DEFINE_SPEC(FMVVMTest_EventArgument)

void FMVVMTest_EventArgument::Define()
{
	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FTestAssetSandbox>(TEXT("MVVMToolSetTest"));
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	// BtnA and BtnB inside Switcher, each button's OnClicked bound to Switcher.SetActiveWidgetIndex(Index), compiled.
	BeforeEach([this]()
	{
		// A unique name, so the package the save/reload test writes to disk never collides with one from another run.
		WidgetBlueprint = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("WWidgetBlueprint_EventArgument")));
		if (!TestNotNull(TEXT("WidgetBlueprint created"), WidgetBlueprint))
		{
			return;
		}

		UWidgetSwitcher* Switcher = WidgetBlueprint->WidgetTree->ConstructWidget<UWidgetSwitcher>(UWidgetSwitcher::StaticClass(), TEXT("Switcher"));
		Switcher->bIsVariable = true;
		WidgetBlueprint->WidgetTree->RootWidget = Switcher;
		UButton* BtnA = WidgetBlueprint->WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("BtnA"));
		BtnA->bIsVariable = true;
		Switcher->AddChild(BtnA);
		UButton* BtnB = WidgetBlueprint->WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("BtnB"));
		BtnB->bIsVariable = true;
		Switcher->AddChild(BtnB);
		FKismetEditorUtilities::CompileBlueprint(WidgetBlueprint, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipGarbageCollection);

		EventA = UMVVMToolset::CreateViewEventBinding(WidgetBlueprint, TEXT("OnClicked"), TEXT("SetActiveWidgetIndex"), BtnA, Switcher);
		EventB = UMVVMToolset::CreateViewEventBinding(WidgetBlueprint, TEXT("OnClicked"), TEXT("SetActiveWidgetIndex"), BtnB, Switcher);
		TestNotNull(TEXT("BtnA event binding created"), EventA);
		TestNotNull(TEXT("BtnB event binding created"), EventB);

		// Start up to date, so that only an edit recompiles.
		FKismetEditorUtilities::CompileBlueprint(WidgetBlueprint, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipGarbageCollection);
	});

	AfterEach([this]()
	{
		WidgetBlueprint = nullptr;
		EventA = nullptr;
		EventB = nullptr;
	});

	It("SetEventBindingArgumentLiteral sets a different literal per event that ListWidgetViewEventBindings reads back and recompiles only on a change", [this]()
	{
		if (!IsValid(WidgetBlueprint) || !IsValid(EventA) || !IsValid(EventB))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		int32 CompileCount = 0;
		const FDelegateHandle CompiledHandle = WidgetBlueprint->OnCompiled().AddLambda([&CompileCount](UBlueprint*) { ++CompileCount; });
		ON_SCOPE_EXIT
		{
			WidgetBlueprint->OnCompiled().Remove(CompiledHandle);
		};

		FString Exception;
		Exception = CallTool([this]() { UMVVMToolset::SetEventBindingArgumentLiteral(WidgetBlueprint, EventA, TEXT("Index"), TEXT("1")); });
		TestEqual(TEXT("Set on BtnA raised no error"), Exception, FString());
		Exception = CallTool([this]() { UMVVMToolset::SetEventBindingArgumentLiteral(WidgetBlueprint, EventB, TEXT("Index"), TEXT("2")); });
		TestEqual(TEXT("Set on BtnB raised no error"), Exception, FString());
		TestEqual(TEXT("Each set recompiled the blueprint once"), CompileCount, 2);
		TestTrue(TEXT("Widget blueprint compiles after the sets"), WidgetBlueprint->Status != BS_Error);

		TestIndexLiteral(WidgetBlueprint, TEXT("BtnA"), TEXT("1"));
		TestIndexLiteral(WidgetBlueprint, TEXT("BtnB"), TEXT("2"));

		CompileCount = 0;
		Exception = CallTool([this]() { UMVVMToolset::SetEventBindingArgumentLiteral(WidgetBlueprint, EventA, TEXT("Index"), TEXT("1")); });
		TestEqual(TEXT("Second set on BtnA raised no error"), Exception, FString());
		TestEqual(TEXT("Second set on BtnA did not recompile"), CompileCount, 0);
	});

	It("SetEventBindingArgumentLiteral reports the refusal reason as a script error", [this]()
	{
		if (!IsValid(WidgetBlueprint) || !IsValid(EventA))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		AddExpectedErrorPlain(TEXT("Failed to set event binding argument"), EAutomationExpectedErrorFlags::Contains, 0);

		const FString Exception = CallTool([this]() { UMVVMToolset::SetEventBindingArgumentLiteral(WidgetBlueprint, EventA, TEXT("NoSuchPin"), TEXT("1")); });
		TestTrue(FString::Printf(TEXT("Set on an unknown pin reports it ('%s')"), *Exception), Exception.Contains(TEXT("Failed to set event binding argument 'NoSuchPin'")) && Exception.Contains(TEXT("has no input pin")));
		TestIndexLiteral(WidgetBlueprint, TEXT("BtnA"), TEXT("0"));
	});

	It("A literal set by SetEventBindingArgumentLiteral is still reported after the widget blueprint is saved and reloaded", [this]()
	{
		if (!IsValid(WidgetBlueprint) || !IsValid(EventA) || !IsValid(EventB))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString Exception;
		Exception = CallTool([this]() { UMVVMToolset::SetEventBindingArgumentLiteral(WidgetBlueprint, EventA, TEXT("Index"), TEXT("1")); });
		TestEqual(TEXT("Set on BtnA raised no error"), Exception, FString());
		Exception = CallTool([this]() { UMVVMToolset::SetEventBindingArgumentLiteral(WidgetBlueprint, EventB, TEXT("Index"), TEXT("2")); });
		TestEqual(TEXT("Set on BtnB raised no error"), Exception, FString());

		UPackage* Package = WidgetBlueprint->GetPackage();
		const FString PackageName = Package->GetName();
		const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
		// The sandbox cleans up in-memory packages only, so the saved file is deleted here on every exit path.
		ON_SCOPE_EXIT
		{
			// The reloaded package keeps the file open until its loader is reset.
			if (UPackage* LoadedPackage = FindPackage(nullptr, *PackageName))
			{
				ResetLoaders(LoadedPackage);
			}
			const bool bRequireExists = false;
			const bool bEvenReadOnly = true;
			IFileManager::Get().Delete(*Filename, bRequireExists, bEvenReadOnly);
		};
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		if (!TestTrue(TEXT("Widget blueprint saved"), UPackage::SavePackage(Package, WidgetBlueprint, *Filename, SaveArgs)))
		{
			return;
		}

		// The reload replaces the widget blueprint and its events with new objects.
		const FString ObjectPath = WidgetBlueprint->GetPathName();
		WidgetBlueprint = nullptr;
		EventA = nullptr;
		EventB = nullptr;
		FText ReloadError;
		const bool bReloaded = UPackageTools::ReloadPackages(TArray<UPackage*>{ Package }, ReloadError, EReloadPackagesInteractionMode::AssumePositive);
		if (!TestTrue(FString::Printf(TEXT("Widget blueprint reloaded ('%s')"), *ReloadError.ToString()), bReloaded))
		{
			return;
		}

		UWidgetBlueprint* ReloadedWidgetBlueprint = FindObject<UWidgetBlueprint>(nullptr, *ObjectPath);
		if (!TestNotNull(TEXT("Reloaded widget blueprint"), ReloadedWidgetBlueprint))
		{
			return;
		}

		TestIndexLiteral(ReloadedWidgetBlueprint, TEXT("BtnA"), TEXT("1"));
		TestIndexLiteral(ReloadedWidgetBlueprint, TEXT("BtnB"), TEXT("2"));
	});

	It("SetEventBindingArgumentPath binds a pin to a widget property that ListWidgetViewEventBindings reads back, and recompiles", [this]()
	{
		if (!IsValid(WidgetBlueprint) || !IsValid(EventA))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}
		UWidget* Switcher = WidgetBlueprint->WidgetTree->FindWidget(TEXT("Switcher"));
		if (Switcher == nullptr)
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		int32 CompileCount = 0;
		const FDelegateHandle CompiledHandle = WidgetBlueprint->OnCompiled().AddLambda([&CompileCount](UBlueprint*) { ++CompileCount; });
		ON_SCOPE_EXIT
		{
			WidgetBlueprint->OnCompiled().Remove(CompiledHandle);
		};

		const FString Exception = CallTool([this, Switcher]() { UMVVMToolset::SetEventBindingArgumentPath(WidgetBlueprint, EventA, TEXT("Index"), TEXT("ActiveWidgetIndex"), Switcher); });
		TestEqual(TEXT("Set on BtnA raised no error"), Exception, FString());
		TestEqual(TEXT("The set recompiled the blueprint once"), CompileCount, 1);
		TestTrue(TEXT("Widget blueprint compiles after the set"), WidgetBlueprint->Status != BS_Error);
		TestIndexPath(TEXT("BtnA"), TEXT("ActiveWidgetIndex"));
		TestIndexLiteral(WidgetBlueprint, TEXT("BtnB"), TEXT("0"));
	});

	It("SetEventBindingArgumentPath with the context omitted binds a pin to a property path of the widget blueprint itself", [this]()
	{
		if (!IsValid(WidgetBlueprint) || !IsValid(EventB))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		const FString Exception = CallTool([this]() { UMVVMToolset::SetEventBindingArgumentPath(WidgetBlueprint, EventB, TEXT("Index"), TEXT("Switcher.ActiveWidgetIndex")); });
		TestEqual(TEXT("Set on BtnB raised no error"), Exception, FString());
		TestTrue(TEXT("Widget blueprint compiles after the set"), WidgetBlueprint->Status != BS_Error);
		TestIndexPath(TEXT("BtnB"), TEXT("ActiveWidgetIndex"));
	});

	It("SetEventBindingArgumentPath refuses the destination's self pin, which isn't an argument", [this]()
	{
		if (!IsValid(WidgetBlueprint) || !IsValid(EventA))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}
		UWidget* Switcher = WidgetBlueprint->WidgetTree->FindWidget(TEXT("Switcher"));
		if (Switcher == nullptr)
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to set the path of event binding argument")), EAutomationExpectedErrorFlags::Contains, 0);

		const FString Exception = CallTool([this, Switcher]() { UMVVMToolset::SetEventBindingArgumentPath(WidgetBlueprint, EventA, TEXT("self"), TEXT("ActiveWidgetIndex"), Switcher); });
		TestTrue(FString::Printf(TEXT("Set on the self pin reports it ('%s')"), *Exception), Exception.Contains(TEXT("'self'")) && Exception.Contains(TEXT("has no such input pin")));
		TestIndexLiteral(WidgetBlueprint, TEXT("BtnA"), TEXT("0"));
	});

	It("SetEventBindingArgumentPath refuses a widget that isn't a variable of the widget blueprint", [this]()
	{
		if (!IsValid(WidgetBlueprint) || !IsValid(EventA))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}
		UPanelWidget* Switcher = Cast<UPanelWidget>(WidgetBlueprint->WidgetTree->FindWidget(TEXT("Switcher")));
		if (Switcher == nullptr)
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		UImage* PlainImage = WidgetBlueprint->WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("PlainImage"));
		PlainImage->bIsVariable = false;
		Switcher->AddChild(PlainImage);
		// As the designer does; a compile ensures on a widget added without a GUID.
		WidgetBlueprint->OnVariableAdded(PlainImage->GetFName());
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WidgetBlueprint);

		AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to set the path of event binding argument")), EAutomationExpectedErrorFlags::Contains, 0);

		const FString Exception = CallTool([this, PlainImage]() { UMVVMToolset::SetEventBindingArgumentPath(WidgetBlueprint, EventA, TEXT("Index"), TEXT("RenderOpacity"), PlainImage); });
		TestTrue(FString::Printf(TEXT("Set from a widget that isn't a variable reports it ('%s')"), *Exception), Exception.Contains(TEXT("is not a variable of the widget blueprint")));
		TestIndexLiteral(WidgetBlueprint, TEXT("BtnA"), TEXT("0"));
	});

	It("SetEventBindingArgumentPath refuses a property whose type doesn't fit the pin, and keeps the pin's literal or path", [this]()
	{
		if (!IsValid(WidgetBlueprint) || !IsValid(EventA) || !IsValid(EventB))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}
		UWidget* Switcher = WidgetBlueprint->WidgetTree->FindWidget(TEXT("Switcher"));
		UWidget* BtnA = WidgetBlueprint->WidgetTree->FindWidget(TEXT("BtnA"));
		if (Switcher == nullptr || BtnA == nullptr)
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString Exception = CallTool([this]() { UMVVMToolset::SetEventBindingArgumentLiteral(WidgetBlueprint, EventA, TEXT("Index"), TEXT("1")); });
		TestEqual(TEXT("Literal on BtnA raised no error"), Exception, FString());
		Exception = CallTool([this, Switcher]() { UMVVMToolset::SetEventBindingArgumentPath(WidgetBlueprint, EventB, TEXT("Index"), TEXT("ActiveWidgetIndex"), Switcher); });
		TestEqual(TEXT("Path on BtnB raised no error"), Exception, FString());

		AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to set the path of event binding argument")), EAutomationExpectedErrorFlags::Contains, 0);

		// A FLinearColor can't feed the int32 Index pin.
		Exception = CallTool([this, BtnA]() { UMVVMToolset::SetEventBindingArgumentPath(WidgetBlueprint, EventA, TEXT("Index"), TEXT("ColorAndOpacity"), BtnA); });
		TestTrue(FString::Printf(TEXT("Set on BtnA's literal pin reports the type ('%s')"), *Exception), Exception.Contains(TEXT("couldn't connect")));
		Exception = CallTool([this, BtnA]() { UMVVMToolset::SetEventBindingArgumentPath(WidgetBlueprint, EventB, TEXT("Index"), TEXT("ColorAndOpacity"), BtnA); });
		TestTrue(FString::Printf(TEXT("Set on BtnB's path pin reports the type ('%s')"), *Exception), Exception.Contains(TEXT("couldn't connect")));

		TestIndexLiteral(WidgetBlueprint, TEXT("BtnA"), TEXT("1"));
		TestIndexPath(TEXT("BtnB"), TEXT("ActiveWidgetIndex"));
	});

	It("One undo after SetEventBindingArgumentPath refuses a path keeps the pin's previous path", [this]()
	{
		if (!IsValid(WidgetBlueprint) || !IsValid(EventB))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}
		UWidget* Switcher = WidgetBlueprint->WidgetTree->FindWidget(TEXT("Switcher"));
		UWidget* BtnA = WidgetBlueprint->WidgetTree->FindWidget(TEXT("BtnA"));
		if (Switcher == nullptr || BtnA == nullptr)
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString Exception = CallTool([this, Switcher]() { UMVVMToolset::SetEventBindingArgumentPath(WidgetBlueprint, EventB, TEXT("Index"), TEXT("ActiveWidgetIndex"), Switcher); });
		TestEqual(TEXT("Path on BtnB raised no error"), Exception, FString());

		AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to set the path of event binding argument")), EAutomationExpectedErrorFlags::Contains, 0);
		Exception = CallTool([this, BtnA]() { UMVVMToolset::SetEventBindingArgumentPath(WidgetBlueprint, EventB, TEXT("Index"), TEXT("ColorAndOpacity"), BtnA); });
		TestTrue(FString::Printf(TEXT("The refused path reports the type ('%s')"), *Exception), Exception.Contains(TEXT("couldn't connect")));

		GEditor->UndoTransaction();
		TestIndexPath(TEXT("BtnB"), TEXT("ActiveWidgetIndex"));
	});

	It("SetEventBindingArgumentPath refuses, before any change, a pin whose saved path no longer connects in the graph", [this]()
	{
		UWidget* Switcher = IsValid(WidgetBlueprint) ? WidgetBlueprint->WidgetTree->FindWidget(TEXT("Switcher")) : nullptr;
		UWidget* BtnA = IsValid(WidgetBlueprint) ? WidgetBlueprint->WidgetTree->FindWidget(TEXT("BtnA")) : nullptr;
		if (!IsValid(EventB) || Switcher == nullptr || BtnA == nullptr)
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		FString Exception = CallTool([this, Switcher]() { UMVVMToolset::SetEventBindingArgumentPath(WidgetBlueprint, EventB, TEXT("Index"), TEXT("ActiveWidgetIndex"), Switcher); });
		TestEqual(TEXT("Path on BtnB raised no error"), Exception, FString());

		// Unlinked in the graph, as after the property changed type.
		UEdGraphPin* IndexPin = EventB->GetOrCreateGraphPin(FMVVMBlueprintPinId(TArray<FName>{ FName(TEXT("Index")) }));
		TestNotNull(TEXT("Index graph pin"), IndexPin);
		if (IndexPin == nullptr)
		{
			return;
		}
		IndexPin->BreakAllPinLinks();

		AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to set the path of event binding argument")), EAutomationExpectedErrorFlags::Contains, 0);
		Exception = CallTool([this, BtnA]() { UMVVMToolset::SetEventBindingArgumentPath(WidgetBlueprint, EventB, TEXT("Index"), TEXT("ColorAndOpacity"), BtnA); });
		TestTrue(FString::Printf(TEXT("The pin is refused because its saved path no longer connects ('%s')"), *Exception), Exception.Contains(TEXT("no longer connects")));
		TestIndexPath(TEXT("BtnB"), TEXT("ActiveWidgetIndex"));
	});

	It("SetEventBindingArgumentPath refuses a widget of another widget blueprint, even one with a namesake here", [this]()
	{
		if (!IsValid(WidgetBlueprint) || !IsValid(EventA))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		UWidgetBlueprint* OtherWidgetBlueprint = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("WWidgetBlueprint_EventArgumentOther")));
		if (!TestNotNull(TEXT("Other widget blueprint created"), OtherWidgetBlueprint))
		{
			return;
		}
		UWidgetSwitcher* OtherSwitcher = OtherWidgetBlueprint->WidgetTree->ConstructWidget<UWidgetSwitcher>(UWidgetSwitcher::StaticClass(), TEXT("Switcher"));
		OtherSwitcher->bIsVariable = true;
		OtherWidgetBlueprint->WidgetTree->RootWidget = OtherSwitcher;

		AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to set the path of event binding argument")), EAutomationExpectedErrorFlags::Contains, 0);

		const FString Exception = CallTool([this, OtherSwitcher]() { UMVVMToolset::SetEventBindingArgumentPath(WidgetBlueprint, EventA, TEXT("Index"), TEXT("ActiveWidgetIndex"), OtherSwitcher); });
		TestTrue(FString::Printf(TEXT("Set from the other blueprint's widget reports it ('%s')"), *Exception), Exception.Contains(TEXT("is not in the widget tree of the widget blueprint")));
		TestIndexLiteral(WidgetBlueprint, TEXT("BtnA"), TEXT("0"));
	});

	It("SetEventBindingArgumentPath binds a member of a split struct pin by its 'Pin_Member' ArgumentName", [this]()
	{
		if (!IsValid(WidgetBlueprint))
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}
		UMVVMEditorSubsystem* MVVMEditorSubsystem = GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>();
		UWidget* Switcher = WidgetBlueprint->WidgetTree->FindWidget(TEXT("Switcher"));
		UWidget* BtnA = WidgetBlueprint->WidgetTree->FindWidget(TEXT("BtnA"));
		if (MVVMEditorSubsystem == nullptr || Switcher == nullptr || BtnA == nullptr)
		{
			AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
			return;
		}

		UMVVMBlueprintViewEvent* TranslationEvent = UMVVMToolset::CreateViewEventBinding(WidgetBlueprint, TEXT("OnPressed"), TEXT("SetRenderTranslation"), BtnA, Switcher);
		if (TranslationEvent == nullptr)
		{
			AddError(TEXT("The SetRenderTranslation event binding wasn't created."));
			return;
		}
		const FName TranslationPinName(TEXT("Translation"));
		MVVMEditorSubsystem->SplitPin(WidgetBlueprint, TranslationEvent, FMVVMBlueprintPinId(MakeArrayView(&TranslationPinName, 1)));

		const FString Exception = CallTool([this, TranslationEvent, Switcher]() { UMVVMToolset::SetEventBindingArgumentPath(WidgetBlueprint, TranslationEvent, TEXT("Translation_X"), TEXT("RenderOpacity"), Switcher); });
		TestEqual(TEXT("Set on the split pin's X raised no error"), Exception, FString());
		TestTrue(TEXT("Widget blueprint compiles after the set"), WidgetBlueprint->Status != BS_Error);

		for (const FMVVMViewEventBindingDescription& EventDescription : UMVVMToolset::ListWidgetViewEventBindings(WidgetBlueprint))
		{
			const FMVVMViewBindingSource* Source = EventDescription.Arguments.FindByPredicate([](const FMVVMViewBindingSource& Other) { return Other.ArgumentName == TEXT("Translation_X"); });
			if (Source != nullptr)
			{
				TestFalse(TEXT("Translation_X read-back is a path"), Source->bIsLiteralValue);
				TestTrue(FString::Printf(TEXT("Translation_X read-back '%s' contains RenderOpacity"), *Source->Path), Source->Path.Contains(TEXT("RenderOpacity")));
				return;
			}
		}
		AddError(TEXT("ListWidgetViewEventBindings reports no Translation_X argument"));
	});
}

// ============================================================================
// Viewmodel Extension Tests
// ============================================================================

BEGIN_DEFINE_SPEC(FMVVMTest_ViewModelExtension,
	"AIAssistant.Toolsets.MVVM.ViewModelExtension", MVVMToolSetTest::Flags)
	TUniquePtr<FTestAssetSandbox> Sandbox;
	UWidgetBlueprint* EntryWidgetBlueprint = nullptr;
	UWidgetBlueprint* WidgetBlueprint = nullptr;
	UVerticalBox* Root = nullptr;
	FName EntryViewModelName;

	// Calls a tool with a script context and returns the script errors it raised.
	FString CallTool(TFunction<void()> Tool)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler LocalHandler;
		LocalHandler.CaptureErrorsIn([&Tool]()
		{
			Tool();
		});
		return LocalHandler.GetException();
	}

	// The description ListWidgetViewModelExtensions gives for the widget WidgetName, if it lists one.
	TOptional<FMVVMViewModelExtensionDescription> FindExtension(FName WidgetName)
	{
		for (const FMVVMViewModelExtensionDescription& Extension : UMVVMToolset::ListWidgetViewModelExtensions(WidgetBlueprint))
		{
			if (Extension.WidgetName == WidgetName)
			{
				return Extension;
			}
		}
		return {};
	}

	// Adds a widget as the designer does; a compile ensures on a widget added without a GUID.
	template <typename WidgetType>
	WidgetType* AddWidget(UPanelWidget* Parent, const TCHAR* Name)
	{
		WidgetType* Widget = WidgetBlueprint->WidgetTree->ConstructWidget<WidgetType>(WidgetType::StaticClass(), FName(Name));
		Parent->AddChild(Widget);
		WidgetBlueprint->OnVariableAdded(Widget->GetFName());
		return Widget;
	}
END_DEFINE_SPEC(FMVVMTest_ViewModelExtension)

void FMVVMTest_ViewModelExtension::Define()
{
	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FTestAssetSandbox>(TEXT("MVVMToolSetTest"));
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	// An entry widget blueprint with one ViewModel, and a host whose root holds an empty panel (Panel), a panel with a child
	// (FullPanel) and a text block (Label), both compiled.
	BeforeEach([this]()
	{
		EntryWidgetBlueprint = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("WWidgetBlueprint_ExtensionEntry")));
		WidgetBlueprint = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("WWidgetBlueprint_ExtensionHost")));
		if (EntryWidgetBlueprint == nullptr || WidgetBlueprint == nullptr)
		{
			AddError(TEXT("The entry and host widget blueprints weren't created."));
			return;
		}

		UMVVMToolset::AddViewModelToWidget(EntryWidgetBlueprint, UMVVMTestBaseViewModel::StaticClass());
		FKismetEditorUtilities::CompileBlueprint(EntryWidgetBlueprint, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipGarbageCollection);
		const UMVVMBlueprintView* EntryView = GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>()->GetView(EntryWidgetBlueprint);
		EntryViewModelName = EntryView != nullptr && EntryView->GetViewModels().Num() == 1 ? EntryView->GetViewModels()[0].GetViewModelName() : FName();
		TestFalse(TEXT("The entry widget blueprint has its ViewModel"), EntryViewModelName.IsNone());

		Root = WidgetBlueprint->WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Root"));
		WidgetBlueprint->WidgetTree->RootWidget = Root;
		WidgetBlueprint->OnVariableAdded(Root->GetFName());
		AddWidget<UVerticalBox>(Root, TEXT("Panel"));
		AddWidget<UTextBlock>(AddWidget<UVerticalBox>(Root, TEXT("FullPanel")), TEXT("FullPanelChild"));
		AddWidget<UTextBlock>(Root, TEXT("Label"));
		FKismetEditorUtilities::CompileBlueprint(WidgetBlueprint, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipGarbageCollection);
	});

	AfterEach([this]()
	{
		EntryWidgetBlueprint = nullptr;
		WidgetBlueprint = nullptr;
		Root = nullptr;
	});

	Describe("AddPanelViewModelExtension", [this]()
	{
		It("adds the extension to an empty panel, and ListWidgetViewModelExtensions reads it back", [this]()
		{
			if (!IsValid(WidgetBlueprint) || !IsValid(EntryWidgetBlueprint))
			{
				AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
				return;
			}

			const FString Exception = CallTool([this]() { UMVVMToolset::AddPanelViewModelExtension(WidgetBlueprint, TEXT("Panel"), EntryWidgetBlueprint->GeneratedClass, EntryViewModelName); });
			TestEqual(TEXT("Add raised no error"), Exception, FString());

			const TArray<FMVVMViewModelExtensionDescription> Extensions = UMVVMToolset::ListWidgetViewModelExtensions(WidgetBlueprint);
			if (!TestEqual(TEXT("ListWidgetViewModelExtensions lists one extension"), Extensions.Num(), 1))
			{
				return;
			}
			TestEqual(TEXT("It is on Panel"), Extensions[0].WidgetName, FName(TEXT("Panel")));
			TestTrue(TEXT("Panel is a VerticalBox"), Extensions[0].WidgetClass.Get() == UVerticalBox::StaticClass());
			TestTrue(TEXT("Its entry widget class is the entry widget blueprint's"), Extensions[0].EntryWidgetClass.Get() == EntryWidgetBlueprint->GeneratedClass.Get());
			TestEqual(TEXT("Its entry ViewModel"), Extensions[0].EntryViewModelName, EntryViewModelName);
		});

		It("stores the generated class when given the entry's skeleton class", [this]()
		{
			if (!IsValid(WidgetBlueprint) || !IsValid(EntryWidgetBlueprint))
			{
				AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
				return;
			}

			const FString Exception = CallTool([this]() { UMVVMToolset::AddPanelViewModelExtension(WidgetBlueprint, TEXT("Panel"), EntryWidgetBlueprint->SkeletonGeneratedClass, EntryViewModelName); });
			TestEqual(TEXT("Add raised no error"), Exception, FString());

			const TOptional<FMVVMViewModelExtensionDescription> Extension = FindExtension(TEXT("Panel"));
			TestTrue(TEXT("Its entry widget class is the generated class"), Extension.IsSet() && Extension->EntryWidgetClass.Get() == EntryWidgetBlueprint->GeneratedClass.Get());
		});

		It("compiles without warnings once the items are bound to BP_SetItems", [this]()
		{
			if (!IsValid(WidgetBlueprint) || !IsValid(EntryWidgetBlueprint))
			{
				AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
				return;
			}

			UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, UMVVMTestItemsViewModel::StaticClass());
			FString Exception = CallTool([this]() { UMVVMToolset::AddPanelViewModelExtension(WidgetBlueprint, TEXT("Panel"), EntryWidgetBlueprint->GeneratedClass, EntryViewModelName); });
			TestEqual(TEXT("Add raised no error"), Exception, FString());

			// The extension's runtime property, Panel_Viewmodel_Extension, exists once the widget blueprint compiles.
			AddExpectedMessagePlain(TEXT("No binding found"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
			FKismetEditorUtilities::CompileBlueprint(WidgetBlueprint, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipGarbageCollection);
			TestTrue(TEXT("Without the items binding the widget blueprint compiles with a warning"), WidgetBlueprint->Status == BS_UpToDateWithWarnings);

			FGuid BindingId;
			Exception = CallTool([this, &BindingId]() { BindingId = UMVVMToolset::CreateViewBinding(WidgetBlueprint, TEXT("Items"), TEXT("Panel_Viewmodel_Extension.BP_SetItems"), UMVVMTestItemsViewModel::StaticClass(), nullptr, NAME_None); });
			TestEqual(TEXT("Items binding raised no error"), Exception, FString());
			TestTrue(TEXT("Items binding created"), BindingId.IsValid());

			FKismetEditorUtilities::CompileBlueprint(WidgetBlueprint, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipGarbageCollection);
			TestTrue(TEXT("With the items binding the widget blueprint compiles without warnings"), WidgetBlueprint->Status == BS_UpToDate);
		});

		It("refuses a panel that has children", [this]()
		{
			if (!IsValid(WidgetBlueprint) || !IsValid(EntryWidgetBlueprint))
			{
				AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
				return;
			}

			AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to add a Viewmodel Extension to panel")), EAutomationExpectedErrorFlags::Contains, 0);
			const FString Exception = CallTool([this]() { UMVVMToolset::AddPanelViewModelExtension(WidgetBlueprint, TEXT("FullPanel"), EntryWidgetBlueprint->GeneratedClass, EntryViewModelName); });
			TestTrue(FString::Printf(TEXT("Reports the children ('%s')"), *Exception), Exception.Contains(TEXT("has 1 child widgets")));
			TestFalse(TEXT("FullPanel has no extension"), FindExtension(TEXT("FullPanel")).IsSet());
		});

		It("refuses a second extension on the same panel", [this]()
		{
			if (!IsValid(WidgetBlueprint) || !IsValid(EntryWidgetBlueprint))
			{
				AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
				return;
			}

			FString Exception = CallTool([this]() { UMVVMToolset::AddPanelViewModelExtension(WidgetBlueprint, TEXT("Panel"), EntryWidgetBlueprint->GeneratedClass, EntryViewModelName); });
			TestEqual(TEXT("First add raised no error"), Exception, FString());

			AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to add a Viewmodel Extension to panel")), EAutomationExpectedErrorFlags::Contains, 0);
			Exception = CallTool([this]() { UMVVMToolset::AddPanelViewModelExtension(WidgetBlueprint, TEXT("Panel"), EntryWidgetBlueprint->GeneratedClass, EntryViewModelName); });
			TestTrue(FString::Printf(TEXT("Reports the existing extension ('%s')"), *Exception), Exception.Contains(TEXT("already has a Viewmodel Extension")));
			TestEqual(TEXT("Still one extension"), UMVVMToolset::ListWidgetViewModelExtensions(WidgetBlueprint).Num(), 1);
		});

		It("refuses a widget name the widget blueprint doesn't have, and a widget that isn't a panel", [this]()
		{
			if (!IsValid(WidgetBlueprint) || !IsValid(EntryWidgetBlueprint))
			{
				AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
				return;
			}

			AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to add a Viewmodel Extension to panel")), EAutomationExpectedErrorFlags::Contains, 0);
			FString Exception = CallTool([this]() { UMVVMToolset::AddPanelViewModelExtension(WidgetBlueprint, TEXT("NoSuchWidget"), EntryWidgetBlueprint->GeneratedClass, EntryViewModelName); });
			TestTrue(FString::Printf(TEXT("Reports the unknown widget ('%s')"), *Exception), Exception.Contains(TEXT("has no widget with that name")));
			Exception = CallTool([this]() { UMVVMToolset::AddPanelViewModelExtension(WidgetBlueprint, TEXT("Label"), EntryWidgetBlueprint->GeneratedClass, EntryViewModelName); });
			TestTrue(FString::Printf(TEXT("Reports the text block ('%s')"), *Exception), Exception.Contains(TEXT("needs a panel that can have several children")));
			TestEqual(TEXT("No extension added"), UMVVMToolset::ListWidgetViewModelExtensions(WidgetBlueprint).Num(), 0);
		});

		It("refuses an entry class that isn't a widget blueprint's, and an entry ViewModel the entry doesn't have", [this]()
		{
			if (!IsValid(WidgetBlueprint) || !IsValid(EntryWidgetBlueprint))
			{
				AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
				return;
			}

			AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to add a Viewmodel Extension to panel")), EAutomationExpectedErrorFlags::Contains, 0);
			FString Exception = CallTool([this]() { UMVVMToolset::AddPanelViewModelExtension(WidgetBlueprint, TEXT("Panel"), UUserWidget::StaticClass(), EntryViewModelName); });
			TestTrue(FString::Printf(TEXT("Reports the native entry class ('%s')"), *Exception), Exception.Contains(TEXT("is not the class of a compiled Widget Blueprint")));
			Exception = CallTool([this]() { UMVVMToolset::AddPanelViewModelExtension(WidgetBlueprint, TEXT("Panel"), EntryWidgetBlueprint->GeneratedClass, TEXT("NoSuchViewModel")); });
			TestTrue(FString::Printf(TEXT("Reports the unknown ViewModel and lists the entry's ('%s')"), *Exception), Exception.Contains(TEXT("has no ViewModel 'NoSuchViewModel'")) && Exception.Contains(EntryViewModelName.ToString()));
			TestEqual(TEXT("No extension added"), UMVVMToolset::ListWidgetViewModelExtensions(WidgetBlueprint).Num(), 0);
		});

		It("refuses an entry ViewModel that can't be set at runtime, and accepts it once it has a public setter", [this]()
		{
			if (!IsValid(WidgetBlueprint) || !IsValid(EntryWidgetBlueprint))
			{
				AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
				return;
			}
			UMVVMBlueprintView* EntryView = GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>()->GetView(EntryWidgetBlueprint);
			if (EntryView == nullptr)
			{
				AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
				return;
			}
			const FMVVMBlueprintViewModelContext* FoundViewModel = EntryView->FindViewModel(EntryViewModelName);
			if (FoundViewModel == nullptr)
			{
				AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
				return;
			}
			FMVVMBlueprintViewModelContext* EntryViewModel = EntryView->FindViewModel(FoundViewModel->GetViewModelId());
			if (EntryViewModel == nullptr)
			{
				AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
				return;
			}
			EntryViewModel->CreationType = EMVVMBlueprintViewModelContextCreationType::CreateInstance;
			EntryViewModel->bCreateSetterFunction = false;

			AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to add a Viewmodel Extension to panel")), EAutomationExpectedErrorFlags::Contains, 0);
			FString Exception = CallTool([this]() { UMVVMToolset::AddPanelViewModelExtension(WidgetBlueprint, TEXT("Panel"), EntryWidgetBlueprint->GeneratedClass, EntryViewModelName); });
			TestTrue(FString::Printf(TEXT("Reports the ViewModel that can't be set ('%s')"), *Exception), Exception.Contains(TEXT("can't be set at runtime")));
			TestEqual(TEXT("No extension added"), UMVVMToolset::ListWidgetViewModelExtensions(WidgetBlueprint).Num(), 0);

			EntryViewModel->bCreateSetterFunction = true;
			Exception = CallTool([this]() { UMVVMToolset::AddPanelViewModelExtension(WidgetBlueprint, TEXT("Panel"), EntryWidgetBlueprint->GeneratedClass, EntryViewModelName); });
			TestEqual(TEXT("Add with the public setter raised no error"), Exception, FString());
			TestTrue(TEXT("Panel has the extension"), FindExtension(TEXT("Panel")).IsSet());
		});

		It("refuses an abstract entry class", [this]()
		{
			if (!IsValid(WidgetBlueprint) || !IsValid(EntryWidgetBlueprint))
			{
				AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
				return;
			}
			EntryWidgetBlueprint->bGenerateAbstractClass = true;
			FKismetEditorUtilities::CompileBlueprint(EntryWidgetBlueprint, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipGarbageCollection);

			AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to add a Viewmodel Extension to panel")), EAutomationExpectedErrorFlags::Contains, 0);
			const FString Exception = CallTool([this]() { UMVVMToolset::AddPanelViewModelExtension(WidgetBlueprint, TEXT("Panel"), EntryWidgetBlueprint->GeneratedClass, EntryViewModelName); });
			TestTrue(FString::Printf(TEXT("Reports the abstract class ('%s')"), *Exception), Exception.Contains(TEXT("is abstract or deprecated")));
			TestEqual(TEXT("No extension added"), UMVVMToolset::ListWidgetViewModelExtensions(WidgetBlueprint).Num(), 0);
		});

		It("compiles an entry widget blueprint with uncompiled changes before checking its ViewModel", [this]()
		{
			if (!IsValid(WidgetBlueprint) || !IsValid(EntryWidgetBlueprint))
			{
				AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
				return;
			}
			UMVVMBlueprintView* EntryView = GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>()->GetView(EntryWidgetBlueprint);
			if (EntryView == nullptr)
			{
				AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
				return;
			}
			const FMVVMBlueprintViewModelContext* FoundViewModel = EntryView->FindViewModel(EntryViewModelName);
			if (FoundViewModel == nullptr)
			{
				AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
				return;
			}
			FMVVMBlueprintViewModelContext* EntryViewModel = EntryView->FindViewModel(FoundViewModel->GetViewModelId());
			if (EntryViewModel == nullptr)
			{
				AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
				return;
			}

			// The entry's generated class can't set the ViewModel; the setter is then turned on without a compile.
			EntryViewModel->CreationType = EMVVMBlueprintViewModelContextCreationType::CreateInstance;
			EntryViewModel->bCreateSetterFunction = false;
			FKismetEditorUtilities::CompileBlueprint(EntryWidgetBlueprint, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipGarbageCollection);
			EntryViewModel->bCreateSetterFunction = true;
			FBlueprintEditorUtils::MarkBlueprintAsModified(EntryWidgetBlueprint);
			if (!TestFalse(TEXT("The entry widget blueprint has uncompiled changes"), EntryWidgetBlueprint->IsUpToDate()))
			{
				return;
			}

			const FString Exception = CallTool([this]() { UMVVMToolset::AddPanelViewModelExtension(WidgetBlueprint, TEXT("Panel"), EntryWidgetBlueprint->GeneratedClass, EntryViewModelName); });
			TestEqual(TEXT("Add raised no error"), Exception, FString());
			TestTrue(TEXT("The add compiled the entry widget blueprint"), EntryWidgetBlueprint->IsUpToDate());
			TestTrue(TEXT("Panel has the extension"), FindExtension(TEXT("Panel")).IsSet());
		});
	});

	Describe("AddListViewViewModelExtension", [this]()
	{
		// Two list views, one with the entry widget blueprint as its Entry Widget Class (List) and one without (ListWithoutEntry).
		// The host isn't compiled again: a full compile would also require the entry class to implement IUserObjectListEntry.
		BeforeEach([this]()
		{
			if (!IsValid(WidgetBlueprint) || !IsValid(EntryWidgetBlueprint) || Root == nullptr)
			{
				return;
			}

			UListView* List = AddWidget<UListView>(Root, TEXT("List"));
			AddWidget<UListView>(Root, TEXT("ListWithoutEntry"));

			// The Entry Widget Class has no setter; the Details panel writes the property.
			FClassProperty* EntryWidgetClassProperty = FindFProperty<FClassProperty>(UListViewBase::StaticClass(), TEXT("EntryWidgetClass"));
			if (EntryWidgetClassProperty == nullptr)
			{
				AddError(TEXT("UListViewBase no longer has an EntryWidgetClass property."));
				return;
			}
			EntryWidgetClassProperty->SetObjectPropertyValue_InContainer(List, EntryWidgetBlueprint->GeneratedClass);
			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WidgetBlueprint);
		});

		It("adds the extension to a list view, and ListWidgetViewModelExtensions reads it back", [this]()
		{
			if (!IsValid(WidgetBlueprint) || !IsValid(EntryWidgetBlueprint))
			{
				AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
				return;
			}

			const FString Exception = CallTool([this]() { UMVVMToolset::AddListViewViewModelExtension(WidgetBlueprint, TEXT("List"), EntryViewModelName); });
			TestEqual(TEXT("Add raised no error"), Exception, FString());

			const TOptional<FMVVMViewModelExtensionDescription> Extension = FindExtension(TEXT("List"));
			if (!TestTrue(TEXT("ListWidgetViewModelExtensions lists List"), Extension.IsSet()))
			{
				return;
			}
			TestTrue(TEXT("List is a ListView"), Extension->WidgetClass.Get() == UListView::StaticClass());
			TestTrue(TEXT("Its entry widget class is the list view's"), Extension->EntryWidgetClass.Get() == EntryWidgetBlueprint->GeneratedClass.Get());
			TestEqual(TEXT("Its entry ViewModel"), Extension->EntryViewModelName, EntryViewModelName);
		});

		It("refuses a list view without an Entry Widget Class, a widget that isn't a list view, and a second extension", [this]()
		{
			if (!IsValid(WidgetBlueprint) || !IsValid(EntryWidgetBlueprint))
			{
				AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
				return;
			}

			FString Exception = CallTool([this]() { UMVVMToolset::AddListViewViewModelExtension(WidgetBlueprint, TEXT("List"), EntryViewModelName); });
			TestEqual(TEXT("First add raised no error"), Exception, FString());

			AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to add a Viewmodel Extension to list view")), EAutomationExpectedErrorFlags::Contains, 0);
			Exception = CallTool([this]() { UMVVMToolset::AddListViewViewModelExtension(WidgetBlueprint, TEXT("ListWithoutEntry"), EntryViewModelName); });
			TestTrue(FString::Printf(TEXT("Reports the missing Entry Widget Class ('%s')"), *Exception), Exception.Contains(TEXT("has no Entry Widget Class")));
			Exception = CallTool([this]() { UMVVMToolset::AddListViewViewModelExtension(WidgetBlueprint, TEXT("Panel"), EntryViewModelName); });
			TestTrue(FString::Printf(TEXT("Reports the panel ('%s')"), *Exception), Exception.Contains(TEXT("not a list view")));
			Exception = CallTool([this]() { UMVVMToolset::AddListViewViewModelExtension(WidgetBlueprint, TEXT("List"), EntryViewModelName); });
			TestTrue(FString::Printf(TEXT("Reports the existing extension ('%s')"), *Exception), Exception.Contains(TEXT("already has a Viewmodel Extension")));
			TestEqual(TEXT("Only List has an extension"), UMVVMToolset::ListWidgetViewModelExtensions(WidgetBlueprint).Num(), 1);
		});
	});

	Describe("ListWidgetViewModelExtensions", [this]()
	{
		It("lists nothing for a widget blueprint without extensions, and reports an invalid widget blueprint", [this]()
		{
			if (!IsValid(WidgetBlueprint))
			{
				AddInfo(TEXT("Skipped: [Invalid test fixtures]"));
				return;
			}

			TestEqual(TEXT("No extensions listed"), UMVVMToolset::ListWidgetViewModelExtensions(WidgetBlueprint).Num(), 0);

			AddExpectedError(MVVMToolSetTest::ToolErrorPattern(TEXT("Failed to list Viewmodel Extensions")), EAutomationExpectedErrorFlags::Contains, 0);
			const FString Exception = CallTool([]() { UMVVMToolset::ListWidgetViewModelExtensions(nullptr); });
			TestTrue(FString::Printf(TEXT("Reports the invalid widget blueprint ('%s')"), *Exception), Exception.Contains(TEXT("Invalid widget blueprint")));
		});
	});
}

// ============================================================================
// Omitted contexts, called through the toolset registry like an agent does
// ============================================================================

// A context the C++ API receives as nullptr has to be nullable for the registry too, which takes it from the
// parameter's default value. Calling the C++ functions directly can't catch a missing default, so these tests go
// through UToolsetRegistry::ExecuteTool with JSON.
BEGIN_DEFINE_SPEC(FMVVMTest_OmittedContext,
	"AIAssistant.Toolsets.MVVM.OmittedContext", MVVMToolSetTest::Flags)
	TUniquePtr<FTestAssetSandbox> Sandbox;
	UWidgetBlueprint* WidgetBlueprint = nullptr;
	UBlueprint* ViewModel = nullptr;
	UWidgetSwitcher* Switcher = nullptr;

	// Runs a tool through the registry and returns the JSON result, or an empty string after reporting the error.
	FString ExecuteMVVMTool(const TCHAR* ToolName, const FString& JsonInput)
	{
		UAsyncFunctionResultString* Result = UToolsetRegistry::ExecuteTool(TEXT("MVVMToolset.MVVMToolset"), ToolName, JsonInput);
		if (Result == nullptr)
		{
			AddError(FString::Printf(TEXT("%s returned no result object"), ToolName));
			return FString();
		}
		if (!TestTrue(TEXT("Tool call completed"), Result->bIsComplete))
		{
			return FString();
		}
		if (!TestEqual(FString::Printf(TEXT("%s raised no error"), ToolName), Result->Error, FString()))
		{
			return FString();
		}
		return Result->Value;
	}
END_DEFINE_SPEC(FMVVMTest_OmittedContext)

void FMVVMTest_OmittedContext::Define()
{
	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FTestAssetSandbox>(TEXT("MVVMToolSetTest"));
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	// A Switcher root and a ViewModel with a float Health property, compiled.
	BeforeEach([this]()
	{
		WidgetBlueprint = MVVMToolSetTest::CreateTestWidgetBlueprintWithMVVM(Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("WWidgetBlueprint_OmittedContext")));
		ViewModel = UMVVMToolset::CreateViewModel(FTestAssetSandbox::UniqueName(TEXT("VM_OmittedContext")), Sandbox->Folder(), nullptr);
		if (!TestNotNull(TEXT("WidgetBlueprint created"), WidgetBlueprint) || !TestNotNull(TEXT("ViewModel created"), ViewModel))
		{
			return;
		}

		Switcher = WidgetBlueprint->WidgetTree->ConstructWidget<UWidgetSwitcher>(UWidgetSwitcher::StaticClass(), TEXT("Switcher"));
		Switcher->bIsVariable = true;
		WidgetBlueprint->WidgetTree->RootWidget = Switcher;

		UMVVMToolset::AddViewModelProperty(ViewModel, TEXT("Health"), TEXT("float"), TEXT(""));
		UMVVMToolset::AddViewModelToWidget(WidgetBlueprint, ViewModel->GeneratedClass);
		FKismetEditorUtilities::CompileBlueprint(WidgetBlueprint, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipGarbageCollection);
	});

	AfterEach([this]()
	{
		WidgetBlueprint = nullptr;
		ViewModel = nullptr;
		Switcher = nullptr;
	});

	It("CreateViewEventBinding binds the widget blueprint's own event when eventContext is omitted", [this]()
	{
		if (!WidgetBlueprint || !ViewModel)
		{
			return;
		}

		ExecuteMVVMTool(TEXT("CreateViewEventBinding"), FString::Printf(
			TEXT(R"json({"widgetBlueprint": {"refPath": "%s"}, "eventPropertyPath": "OnVisibilityChanged", "destinationContext": {"refPath": "%s"}, "destinationPropertyPath": "SetActiveWidgetIndex"})json"),
			*WidgetBlueprint->GetPathName(), *Switcher->GetPathName()));
		TestEqual(TEXT("One event binding created"), UMVVMToolset::ListWidgetViewEventBindings(WidgetBlueprint).Num(), 1);
	});

	It("CreateViewEventBinding accepts an empty refPath as eventContext", [this]()
	{
		if (!WidgetBlueprint || !ViewModel)
		{
			return;
		}

		// The payload from the bug report: an empty reference was the only schema-valid way to pass no context.
		ExecuteMVVMTool(TEXT("CreateViewEventBinding"), FString::Printf(
			TEXT(R"json({"widgetBlueprint": {"refPath": "%s"}, "eventContext": {"refPath": ""}, "eventPropertyPath": "OnVisibilityChanged", "destinationContext": {"refPath": "%s"}, "destinationPropertyPath": "SetActiveWidgetIndex"})json"),
			*WidgetBlueprint->GetPathName(), *Switcher->GetPathName()));
		TestEqual(TEXT("One event binding created"), UMVVMToolset::ListWidgetViewEventBindings(WidgetBlueprint).Num(), 1);
	});

	It("CreateViewBinding binds to the widget blueprint's own property when destinationContext is omitted", [this]()
	{
		if (!WidgetBlueprint || !ViewModel)
		{
			return;
		}

		ExecuteMVVMTool(TEXT("CreateViewBinding"), FString::Printf(
			TEXT(R"json({"widgetBlueprint": {"refPath": "%s"}, "sourceContext": {"refPath": "%s"}, "sourcePropertyPath": "Health", "destinationPropertyPath": "RenderOpacity"})json"),
			*WidgetBlueprint->GetPathName(), *ViewModel->GeneratedClass->GetPathName()));
		TestEqual(TEXT("One view binding created"), UMVVMToolset::ListWidgetViewBindings(WidgetBlueprint).Num(), 1);
	});

	It("ListPropertyPathBindableFields resolves the widget blueprint's own field when context is omitted", [this]()
	{
		if (!WidgetBlueprint || !ViewModel)
		{
			return;
		}

		const FString Value = ExecuteMVVMTool(TEXT("ListPropertyPathBindableFields"), FString::Printf(
			TEXT(R"json({"widgetBlueprint": {"refPath": "%s"}, "propertyPath": "RenderOpacity"})json"),
			*WidgetBlueprint->GetPathName()));

		TSharedPtr<FJsonObject> ResultObject;
		const TSharedPtr<FJsonObject>* ReturnValue = nullptr;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Value), ResultObject) || !ResultObject.IsValid()
			|| !ResultObject->TryGetObjectField(TEXT("returnValue"), ReturnValue) || ReturnValue == nullptr || !ReturnValue->IsValid())
		{
			AddError(FString::Printf(TEXT("Result is not a JSON object with a returnValue: %s"), *Value));
			return;
		}
		TestEqual(TEXT("RenderOpacity found"), (*ReturnValue)->GetIntegerField(TEXT("availableFieldCount")), 1);
		TestEqual(TEXT("No error message"), (*ReturnValue)->GetStringField(TEXT("errorMessage")), FString());
	});

	It("CreateViewModel derives from UMVVMViewModelBase when parentClass is omitted", [this]()
	{
		const FString ViewModelName = FTestAssetSandbox::UniqueName(TEXT("VM_OmittedParent"));
		ExecuteMVVMTool(TEXT("CreateViewModel"), FString::Printf(
			TEXT(R"json({"viewModelName": "%s", "packagePath": "%s"})json"), *ViewModelName, *Sandbox->Folder()));

		const FString ObjectPath = FString::Printf(TEXT("%s/%s.%s"), *Sandbox->Folder(), *ViewModelName, *ViewModelName);
		const UBlueprint* CreatedViewModel = FindObject<UBlueprint>(nullptr, *ObjectPath);
		if (CreatedViewModel == nullptr)
		{
			AddError(FString::Printf(TEXT("No ViewModel created at '%s'"), *ObjectPath));
			return;
		}
		TestTrue(TEXT("Parent class is UMVVMViewModelBase"), CreatedViewModel->ParentClass == UMVVMViewModelBase::StaticClass());
	});

	It("ListClassBindableFields lists the same fields as a null accessorClass when it is omitted", [this]()
	{
		const FMVVMBindableFieldListResult Expected = UMVVMToolset::ListClassBindableFields(UMVVMTestBindableFieldsViewModel::StaticClass(), nullptr);

		const FString Value = ExecuteMVVMTool(TEXT("ListClassBindableFields"), FString::Printf(
			TEXT(R"json({"targetClass": {"refPath": "%s"}})json"), *UMVVMTestBindableFieldsViewModel::StaticClass()->GetPathName()));

		TSharedPtr<FJsonObject> ResultObject;
		const TSharedPtr<FJsonObject>* ReturnValue = nullptr;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Value), ResultObject) || !ResultObject.IsValid()
			|| !ResultObject->TryGetObjectField(TEXT("returnValue"), ReturnValue) || ReturnValue == nullptr || !ReturnValue->IsValid())
		{
			AddError(FString::Printf(TEXT("Result is not a JSON object with a returnValue: %s"), *Value));
			return;
		}
		TestTrue(TEXT("Fields found"), Expected.AvailableFieldCount > 0);
		TestEqual(TEXT("Same field count as a direct call with a null accessor"), (*ReturnValue)->GetIntegerField(TEXT("availableFieldCount")), Expected.AvailableFieldCount);
	});
}

// ============================================================================
// Registration Test
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMVVMTest_Registration,
	"AIAssistant.Toolsets.MVVM.Registration.ToolsetRegistered",
	MVVMToolSetTest::Flags)

bool FMVVMTest_Registration::RunTest(const FString&)
{
	FString Schemas = UToolsetRegistry::GetAllToolsetJsonSchemas();
	TestTrue(TEXT("MVVMToolset in registry"), Schemas.Contains(TEXT("MVVMToolset")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
