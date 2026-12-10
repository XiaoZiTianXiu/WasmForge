// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MVVMEditorSubsystem.h"

#include "Bindings/MVVMBindingHelper.h"
#include "Bindings/MVVMConversionFunctionHelper.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Designer/MVVMDesignerPreview.h"
#include "MVVMBlueprintViewBinding.h"
#include "WidgetBlueprintEditor.h"
#include "BlueprintActionDatabase.h"
#include "BlueprintActionFilter.h"
#include "BlueprintNodeSpawner.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Framework/MVVMConversionFunctionLibrary.h"
#include "Framework/MVVMConversionHelper.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "K2Node_BreakStruct.h"
#include "K2Node_CallFunction.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/Kismet2NameValidators.h"
#include "MVVMBlueprintInstancedViewModel.h"
#include "MVVMBlueprintView.h"
#include "MVVMBlueprintViewConversionFunction.h"
#include "MVVMBlueprintViewEvent.h"
#include "MVVMBlueprintViewCondition.h"
#include "MVVMDeveloperProjectSettings.h"
#include "MVVMEditorUserSettings.h"
#include "MVVMSubsystem.h"
#include "MVVMWidgetBlueprintExtension_View.h"
#include "ScopedTransaction.h"
#include "TimerManager.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Misc/MessageDialog.h"
#include "Misc/ScopedSlowTask.h"
#include "Types/MVVMAvailableBinding.h"
#include "Types/MVVMBindingSource.h"
#include "UObject/EnumProperty.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MVVMEditorSubsystem)

#define LOCTEXT_NAMESPACE "MVVMEditorSubsystem"

namespace UE::MVVM::Private
{
	void OnBindingPreEditChange(UMVVMBlueprintView* BlueprintView, FName PropertyName)
	{
		FProperty* ChangedProperty = FMVVMBlueprintViewBinding::StaticStruct()->FindPropertyByName(PropertyName);
		check(ChangedProperty != nullptr);

		FEditPropertyChain EditChain;
		EditChain.AddTail(UMVVMBlueprintView::StaticClass()->FindPropertyByName("Bindings"));
		EditChain.AddTail(ChangedProperty);
		EditChain.SetActivePropertyNode(ChangedProperty);

		BlueprintView->PreEditChange(EditChain);
	}

	void OnBindingPostEditChange(UMVVMBlueprintView* BlueprintView, FName PropertyName)
	{
		FProperty* ChangedProperty = FMVVMBlueprintViewBinding::StaticStruct()->FindPropertyByName(PropertyName);
		check(ChangedProperty != nullptr);

		FEditPropertyChain EditChain;
		EditChain.AddTail(UMVVMBlueprintView::StaticClass()->FindPropertyByName("Bindings"));
		EditChain.AddTail(ChangedProperty);
		EditChain.SetActivePropertyNode(ChangedProperty);

		FPropertyChangedEvent ChangeEvent(ChangedProperty, EPropertyChangeType::ValueSet);
		FPropertyChangedChainEvent ChainEvent(EditChain, ChangeEvent);
		BlueprintView->PostEditChangeChainProperty(ChainEvent);
	}
	
	void OnEventPreEditChange(UMVVMBlueprintViewEvent* Event, FName PropertyName)
	{
		FProperty* ChangedProperty = UMVVMBlueprintViewEvent::StaticClass()->FindPropertyByName(PropertyName);
		check(ChangedProperty != nullptr);

		FEditPropertyChain EditChain;
		EditChain.AddTail(ChangedProperty);
		EditChain.SetActivePropertyNode(ChangedProperty);

		Event->SetFlags(RF_Transactional);
		Event->PreEditChange(EditChain);
	}

	void OnEventPostEditChange(UMVVMBlueprintViewEvent* Event, FName PropertyName)
	{
		FProperty* ChangedProperty = UMVVMBlueprintViewEvent::StaticClass()->FindPropertyByName(PropertyName);
		check(ChangedProperty != nullptr);

		FEditPropertyChain EditChain;
		EditChain.AddTail(ChangedProperty);
		EditChain.SetActivePropertyNode(ChangedProperty);

		FPropertyChangedEvent ChangeEvent(ChangedProperty, EPropertyChangeType::ValueSet);
		FPropertyChangedChainEvent ChainEvent(EditChain, ChangeEvent);
		Event->PostEditChangeChainProperty(ChainEvent);
	}

	void OnConditionPreEditChange(UMVVMBlueprintViewCondition* Condition, FName PropertyName)
	{
		FProperty* ChangedProperty = UMVVMBlueprintViewCondition::StaticClass()->FindPropertyByName(PropertyName);
		check(ChangedProperty != nullptr);

		FEditPropertyChain EditChain;
		EditChain.AddTail(ChangedProperty);
		EditChain.SetActivePropertyNode(ChangedProperty);

		Condition->SetFlags(RF_Transactional);
		Condition->PreEditChange(EditChain);
	}

	void OnConditionPostEditChange(UMVVMBlueprintViewCondition* Condition, FName PropertyName)
	{
		FProperty* ChangedProperty = UMVVMBlueprintViewCondition::StaticClass()->FindPropertyByName(PropertyName);
		check(ChangedProperty != nullptr);

		FEditPropertyChain EditChain;
		EditChain.AddTail(ChangedProperty);
		EditChain.SetActivePropertyNode(ChangedProperty);

		FPropertyChangedEvent ChangeEvent(ChangedProperty, EPropertyChangeType::ValueSet);
		FPropertyChangedChainEvent ChainEvent(EditChain, ChangeEvent);
		Condition->PostEditChangeChainProperty(ChainEvent);
	}

	// Resolves a dotted path into a chain of fields, where each field is either an FProperty or a
	// UFunction. Property lookup is tried first, a UFunction (e.g. a widget setter like UListView::BP_SetListItems) is only
	// accepted as the final segment, because MVVM cannot chain through a function's return value.
	bool FindFieldChainFromPath(UStruct* InStruct, const FString& Path, TArray<UE::MVVM::FMVVMConstFieldVariant>& OutChain, FString& OutError)
	{
		OutChain.Reset();

		TArray<FString> Segments;
		Path.ParseIntoArray(Segments, TEXT("."));

		UStruct* CurrentStruct = InStruct;

		for (int32 SegmentIndex = 0; SegmentIndex < Segments.Num(); ++SegmentIndex)
		{
			const FString& Segment = Segments[SegmentIndex];
			if (!CurrentStruct)
			{
				OutChain.Reset();
				return false;
			}

			// 1) Property first
			if (FProperty* FoundProperty = CurrentStruct->FindPropertyByName(FName(*Segment)))
			{
				OutChain.Emplace(FoundProperty);

				if (FStructProperty* StructProp = CastField<FStructProperty>(FoundProperty))
				{
					CurrentStruct = StructProp->Struct;
				}
				else if (FObjectProperty* ObjProp = CastField<FObjectProperty>(FoundProperty))
				{
					CurrentStruct = ObjProp->PropertyClass;
				}
				else
				{
					CurrentStruct = nullptr; // leaf
				}
				continue;
			}

			// 2) Then a UFunction - only valid on a UClass, and only as the last segment.
			if (UClass* CurrentClass = Cast<UClass>(CurrentStruct))
			{
				if (UFunction* FoundFunction = CurrentClass->FindFunctionByName(FName(*Segment)))
				{
					const bool bIsLastSegment = (SegmentIndex == Segments.Num() - 1);
					if (!bIsLastSegment)
					{
						OutError = FString::Printf(TEXT("Field '%s' is a function, so it must be the last segment of the path '%s'."), *Segment, *Path);
						OutChain.Reset();
						return false;
					}

					OutChain.Emplace(FoundFunction);
					CurrentStruct = nullptr; // leaf
					continue;
				}
			}

			// 3) Not found
			if (Segment.Contains(":"))
			{
				FString LeftStr;
				FString RightStr;
				Segment.Split(":", &LeftStr, &RightStr);
				OutError = FString::Printf(TEXT("Cannot find field '%s'. If %s is meant to be a conversion function, use the ConversionName parameter instead to set it."), *Segment, *RightStr);
			}
			else if (Path.Contains(":"))
			{
				FString LeftStr;
				FString RightStr;
				Path.Split(":", &LeftStr, &RightStr);
				OutError = FString::Printf(TEXT("Cannot parse path '%s'. If %s is meant to be a conversion function, use the ConversionName parameter instead to set it."), *Path, *RightStr);
			}
			else
			{
				TArray<FString> PropertyNames;
				for (TFieldIterator<FProperty> It(CurrentStruct, EFieldIterationFlags::IncludeSuper); It; ++It)
				{
					PropertyNames.Add(It->GetName());
				}

				TArray<FString> FunctionNames;
				if (const UClass* CurrentClass = Cast<UClass>(CurrentStruct))
				{
					for (TFieldIterator<UFunction> It(CurrentClass, EFieldIterationFlags::IncludeSuper); It; ++It)
					{
						if (It->HasAnyFunctionFlags(FUNC_BlueprintCallable | FUNC_BlueprintPure))
						{
							FunctionNames.Add(It->GetName());
						}
					}
				}

				OutError = FString::Printf(TEXT("Cannot find field '%s'. Valid properties: %s. Valid functions: %s"),
					*Segment,
					*FString::Join(PropertyNames, TEXT(", ")),
					FunctionNames.IsEmpty() ? TEXT("(none)") : *FString::Join(FunctionNames, TEXT(", ")));
			}

			OutChain.Reset();
			return false;
		}

		return !OutChain.IsEmpty();
	}

	UK2Node_FunctionResult* FindFunctionResult(UEdGraph* Graph)
	{
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (UK2Node_FunctionResult* FunctionResult = Cast<UK2Node_FunctionResult>(Node))
			{
				return FunctionResult;
			}
		}
		return nullptr;
	}

	UEdGraphNode* FindConversionNode(UEdGraph* Graph)
	{
		UK2Node_FunctionResult* FunctionResult = UE::MVVM::Private::FindFunctionResult(Graph);
		if (!ensureMsgf(FunctionResult != nullptr, TEXT("Function result node not found in conversion function wrapper!")))
		{
			return nullptr;
		}

		if (!ensureMsgf(FunctionResult->UserDefinedPins.Num() == 1, TEXT("Function result should have exactly one return value.")))
		{
			return nullptr;
		}

		UEdGraphPin* ResultPin = FunctionResult->FindPin(FunctionResult->UserDefinedPins[0]->PinName, EGPD_Input);
		if (!ensureMsgf(ResultPin != nullptr, TEXT("Function result pin not found.")))
		{
			return nullptr;
		}

		if (!ensureMsgf(ResultPin->LinkedTo.Num() != 0, TEXT("Result pin not linked to anything")))
		{
			return nullptr;
		}

		// finally found our conversion node
		UEdGraphNode* ConversionNode = ResultPin->LinkedTo[0]->GetOwningNode();
		return ConversionNode;
	}

	bool LoadBlueprintReferencersForViewModelRename(const UBlueprint* Blueprint)
	{
		if (Blueprint)
		{
			FARFilter Filter;
			Filter.bIncludeOnlyOnDiskAssets = true;
			Filter.bRecursiveClasses = true;
			Filter.ClassPaths.Add(UBlueprint::StaticClass()->GetClassPathName());

			IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
			AssetRegistry.GetReferencers(Blueprint->GetPackage()->GetFName(), Filter.PackageNames, UE::AssetRegistry::EDependencyCategory::Package);

			TArray<FAssetData> BlueprintReferencers;
			if (Filter.PackageNames.IsEmpty())
			{
				// Nothing references the blueprint
				return true;
			}
			
			AssetRegistry.GetAssets(Filter, BlueprintReferencers);

			BlueprintReferencers = BlueprintReferencers.FilterByPredicate([](const FAssetData& Asset)
			{
				constexpr bool bLoad = false;
				return Asset.FastGetAsset(bLoad) == nullptr;
			});

			if (!BlueprintReferencers.IsEmpty())
			{
				static const FTextFormat LoadingWarningFormat = LOCTEXT("LoadingBlueprintReferencersWarningFormat", "There {0}|plural(one=is,other=are) {0} unloaded {0}|plural(one=asset,other=assets) that might reference this view model.\nDo you want to load the assets to automatically update them now?");
				const EAppReturnType::Type DialogResult = FMessageDialog::Open(EAppMsgType::YesNoCancel, FText::Format(LoadingWarningFormat, BlueprintReferencers.Num()));
				if (DialogResult == EAppReturnType::Cancel)
				{
					return false;
				}

				if (DialogResult == EAppReturnType::Yes)
				{
					FScopedSlowTask LoadReferencersSlowTask = FScopedSlowTask(BlueprintReferencers.Num(), LOCTEXT("LoadingRenamedViewModelBindings", "Loading Dependent Blueprints"));
				
					constexpr float TimeBeforeDialog = 1.f;
					LoadReferencersSlowTask.MakeDialogDelayed(TimeBeforeDialog);
					for (const FAssetData& Asset : BlueprintReferencers)
					{
						LoadReferencersSlowTask.EnterProgressFrame(1.0f, FText::Format(LOCTEXT("LoadingBlueprintReferencerFormat", "Loading {0}"), FText::FromName(Asset.AssetName)));
					
						constexpr bool bLoad = true;
						Asset.FastGetAsset(bLoad);
					}
				}
			}
		}

		return true;
	}

} //namespace Private


UMVVMBlueprintView* UMVVMEditorSubsystem::RequestView(UWidgetBlueprint* WidgetBlueprint) const
{
	UMVVMWidgetBlueprintExtension_View* Extension = UMVVMWidgetBlueprintExtension_View::RequestExtension<UMVVMWidgetBlueprintExtension_View>(WidgetBlueprint);
	Extension->SetFlags(RF_Transactional);

	if (Extension->GetBlueprintView() == nullptr)
	{
		Extension->CreateBlueprintViewInstance();
	}
	return Extension->GetBlueprintView();
}

UMVVMBlueprintView* UMVVMEditorSubsystem::GetView(const UWidgetBlueprint* WidgetBlueprint) const
{
	if (WidgetBlueprint)
	{
		if (UMVVMWidgetBlueprintExtension_View* ExtensionView = UMVVMWidgetBlueprintExtension_View::GetExtension<UMVVMWidgetBlueprintExtension_View>(WidgetBlueprint))
		{
			return ExtensionView->GetBlueprintView();
		}
	}
	return nullptr;
}

FGuid UMVVMEditorSubsystem::AddViewModel(UWidgetBlueprint* WidgetBlueprint, const UClass* ViewModelClass)
{
	FGuid Result;
	if (ViewModelClass && ViewModelClass->ImplementsInterface(UNotifyFieldValueChanged::StaticClass()))
	{
		if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
		{
			FString DefaultViewModelName = GetDefaultViewModelName(ViewModelClass);
			FString ViewModelName = DefaultViewModelName;
			FKismetNameValidator NameValidator(WidgetBlueprint);

			bool bHasInterfaceOfSameType = false;
			const TArrayView<const FMVVMBlueprintViewModelContext> ViewModels = View->GetViewModels();
			if (const FMVVMBlueprintViewModelContext* ViewModel = ViewModels.FindByPredicate([&ViewModelClass](FMVVMBlueprintViewModelContext ViewModel) { return ViewModel.GetViewModelClass() == ViewModelClass && ViewModel.bUseAsInterface; }))
			{
				bHasInterfaceOfSameType = true;
			}

			int32 Index = 1;
			while (NameValidator.IsValid(ViewModelName) != EValidatorResult::Ok)
			{
				ViewModelName = DefaultViewModelName + "_";
				ViewModelName.AppendInt(Index);

				++Index;
			}
			const bool bHasViewModelWithDefaultName = ViewModelName != DefaultViewModelName;

			bool bSupportUseAsInterfaceSetting = false;
			IConsoleVariable* CVarSupportUseAsInterfaceSetting = IConsoleManager::Get().FindConsoleVariable(TEXT("MVVM.SupportUseAsInterfaceSetting")); ensure(CVarSupportUseAsInterfaceSetting);
			if (CVarSupportUseAsInterfaceSetting)
			{
				bSupportUseAsInterfaceSetting = CVarSupportUseAsInterfaceSetting->GetBool();
			}
			const bool bCanAddAsInterface = bSupportUseAsInterfaceSetting && !bHasInterfaceOfSameType && !bHasViewModelWithDefaultName;

			FMVVMBlueprintViewModelContext Context = FMVVMBlueprintViewModelContext(ViewModelClass, *ViewModelName);
			if (Context.IsValid())
			{
				Context.Resolver = Context.CreateDefaultResolver(WidgetBlueprint);
				Context.bUseAsInterface = bCanAddAsInterface;

				const FScopedTransaction Transaction(LOCTEXT("AddViewModel", "Add viewmodel"));
				View->Modify();
				View->AddViewModel(Context);
				Result = Context.GetViewModelId();
			}
		}
	}
	return Result;
}

FString UMVVMEditorSubsystem::GetDefaultViewModelName(const UClass* ViewModelClass)
{
	if (ViewModelClass == nullptr)
	{
		return "";
	}

	FString ClassName = ViewModelClass->ClassGeneratedBy != nullptr ? ViewModelClass->ClassGeneratedBy->GetName() : ViewModelClass->GetAuthoredName();
	if (Cast<UBlueprintGeneratedClass>(ViewModelClass) && ClassName.EndsWith(TEXT("_C")))
	{
		ClassName.RemoveAt(ClassName.Len() - 2, 2);
	}

	return ClassName;
}

FGuid UMVVMEditorSubsystem::AddInstancedViewModel(UWidgetBlueprint* WidgetBlueprint)
{
	UMVVMWidgetBlueprintExtension_View* ExtensionView = UMVVMWidgetBlueprintExtension_View::GetExtension<UMVVMWidgetBlueprintExtension_View>(WidgetBlueprint);
	UMVVMBlueprintView* View = ExtensionView ? ExtensionView->GetBlueprintView() : nullptr;

	if (!View)
	{
		return FGuid();
	}

	const FScopedTransaction Transaction(LOCTEXT("AddInstancedViewModel", "Add instanced viewmodel"));

	FGuid Result;

	FName UniqueName = MakeUniqueObjectName(View, UMVVMBlueprintInstancedViewModel_PropertyBag::StaticClass(), "InstancedViewmodel");
	UMVVMBlueprintInstancedViewModel_PropertyBag* NewInstancedViewModel = NewObject<UMVVMBlueprintInstancedViewModel_PropertyBag>(View, UniqueName);
	NewInstancedViewModel->GenerateClass(true);
	FMVVMBlueprintViewModelContext Context = FMVVMBlueprintViewModelContext(NewInstancedViewModel->GetGeneratedClass(), UniqueName);
	if (Context.IsValid())
	{
		Context.InstancedViewModel = NewInstancedViewModel;
		Context.CreationType = EMVVMBlueprintViewModelContextCreationType::CreateInstance;
		View->Modify();
		View->AddViewModel(Context);
		Result = Context.GetViewModelId();
	}
	else
	{
		auto RenameToTransient = [](UObject* ObjectToRename)
		{
			FName TrashName = MakeUniqueObjectName(GetTransientPackage(), ObjectToRename->GetClass(), *FString::Printf(TEXT("TRASH_%s"), *ObjectToRename->GetName()));
			ObjectToRename->Rename(*TrashName.ToString(), GetTransientPackage());
		};
		if (NewInstancedViewModel->GetGeneratedClass())
		{
			RenameToTransient(NewInstancedViewModel->GetGeneratedClass());
		}
		RenameToTransient(NewInstancedViewModel);
	}

	return Result;
}

void UMVVMEditorSubsystem::RemoveViewModel(UWidgetBlueprint* WidgetBlueprint, FName ViewModel)
{
	if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
	{
		if (const FMVVMBlueprintViewModelContext* ViewModelContext = View->FindViewModel(ViewModel))
		{
			if (ViewModelContext->bCanRemove)
			{
				View->RemoveViewModel(ViewModelContext->GetViewModelId());
			}
		}
	}
}

bool UMVVMEditorSubsystem::VerifyViewModelRename(UWidgetBlueprint* WidgetBlueprint, FName ViewModel, FName NewViewModel, FText& OutError)
{
	FKismetNameValidator Validator(WidgetBlueprint);
	EValidatorResult ValidatorResult = Validator.IsValid(NewViewModel);
	if (ValidatorResult != EValidatorResult::Ok)
	{
		if (ViewModel == NewViewModel && (ValidatorResult == EValidatorResult::AlreadyInUse || ValidatorResult == EValidatorResult::ExistingName))
		{
			// Continue successfully
		}
		else
		{
			OutError = INameValidatorInterface::GetErrorText(NewViewModel.ToString(), ValidatorResult);
			return false;
		}
	}
	return true;
}

bool UMVVMEditorSubsystem::RenameViewModel(UWidgetBlueprint* WidgetBlueprint, FName ViewModel, FName NewViewModel, FText& OutError)
{
	if (!VerifyViewModelRename(WidgetBlueprint, ViewModel, NewViewModel, OutError))
	{
		return false;
	}

	UMVVMBlueprintView* View = GetView(WidgetBlueprint);
	if (View == nullptr)
	{
		return false;
	}

	const FMVVMBlueprintViewModelContext* ViewModelContext = View->FindViewModel(ViewModel);
	if (ViewModelContext && ViewModelContext->bCanRename)
	{
		// Load any dependent BPs so that they can update any bindings that include the renamed view model
		// This is required because FMVVMBlueprintFieldPath::BindingReference did not always serialize the GUID for the generated view model properties, so it could not resolve the field if it was renamed
		// Do this before starting the transaction so that any changes during load are excluded
		if (UE::MVVM::Private::LoadBlueprintReferencersForViewModelRename(WidgetBlueprint))
		{
			const FScopedTransaction Transaction(LOCTEXT("RenameViewModel", "Rename Viewmodel"));
			View->Modify();
			return View->RenameViewModel(ViewModel, NewViewModel);
		}
	}

	return false;
}

bool UMVVMEditorSubsystem::ReparentViewModel(UWidgetBlueprint* WidgetBlueprint, FName ViewModel, const UClass* ViewModelClass, FText& OutError)
{
	if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
	{
		if (const FMVVMBlueprintViewModelContext* ViewModelContext = View->FindViewModel(ViewModel))
		{
			FScopedTransaction Transaction(LOCTEXT("ReparentViewmodel", "Reparent Viewmodel"));
			return View->ReparentViewModel(ViewModelContext->GetViewModelId(), ViewModelClass);
		}
	}
	return false;
}

FMVVMBlueprintViewBinding& UMVVMEditorSubsystem::AddBinding(UWidgetBlueprint* WidgetBlueprint)
{
	UMVVMBlueprintView* View = RequestView(WidgetBlueprint);

	FScopedTransaction Transaction(LOCTEXT("MVVMAddBinding", "MVVM Add Binding"));
	View->Modify();

	return View->AddDefaultBinding();
}

void UMVVMEditorSubsystem::RemoveBinding(UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintViewBinding& Binding)
{
	if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
	{
		FScopedTransaction Transaction(LOCTEXT("MVVMRemoveBinding", "MVVM Remove Binding"));
		View->Modify();

		View->RemoveBinding(&Binding);
	}
}

UMVVMBlueprintViewEvent* UMVVMEditorSubsystem::AddEvent(UWidgetBlueprint* WidgetBlueprint)
{
	if (GetDefault<UMVVMDeveloperProjectSettings>()->bAllowBindingEvent)
	{
		UMVVMBlueprintView* View = RequestView(WidgetBlueprint);

		FScopedTransaction Transaction(LOCTEXT("MVVMAddEvent", "MVVM Add Event"));
		View->Modify();

		return View->AddDefaultEvent();
	}
	return nullptr;
}

void UMVVMEditorSubsystem::RemoveEvent(UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* Event)
{
	if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
	{
		FScopedTransaction Transaction(LOCTEXT("MVVMRemoveEvent", "MVVM Remove Event"));
		View->Modify();

		View->RemoveEvent(Event);
	}
}

UMVVMBlueprintViewCondition* UMVVMEditorSubsystem::AddCondition(UWidgetBlueprint* WidgetBlueprint)
{
	if (!GetDefault<UMVVMDeveloperProjectSettings>()->bAllowConditionBinding)
	{
		return nullptr;
	}

	UMVVMBlueprintView* View = RequestView(WidgetBlueprint);

	FScopedTransaction Transaction(LOCTEXT("MVVMAddCondition", "MVVM Add Condition"));
	View->Modify();

	return View->AddDefaultCondition();
}

void UMVVMEditorSubsystem::RemoveCondition(UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewCondition* Condition)
{
	if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
	{
		FScopedTransaction Transaction(LOCTEXT("MVVMRemoveCondition", "MVVM Remove Condition"));
		View->Modify();

		View->RemoveCondition(Condition);
	}
}


UFunction* UMVVMEditorSubsystem::GetConversionFunction(const UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintViewBinding& Binding, bool bSourceToDestination) const
{
	if (UMVVMBlueprintViewConversionFunction* ConversionFunction = Binding.Conversion.GetConversionFunction(bSourceToDestination))
	{
		FMVVMBlueprintFunctionReference Result = ConversionFunction->GetConversionFunction();
		if (Result.GetType() == EMVVMBlueprintFunctionReferenceType::Function)
		{
			return const_cast<UFunction*>(Result.GetFunction(WidgetBlueprint));
		}
	}
	return nullptr;
}

UEdGraphPin* UMVVMEditorSubsystem::GetConversionFunctionArgumentPin(const UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintViewBinding& Binding, const FMVVMBlueprintPinId& ParameterId, bool bSourceToDestination) const
{
	if (UMVVMBlueprintViewConversionFunction* ConversionFunction = Binding.Conversion.GetConversionFunction(bSourceToDestination))
	{
		return ConversionFunction->GetOrCreateGraphPin(const_cast<UWidgetBlueprint*>(WidgetBlueprint), ParameterId);
	}
	return nullptr;
}

void UMVVMEditorSubsystem::SetSourceToDestinationConversionFunction(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, const UFunction* NewConversionFunction)
{
	SetSourceToDestinationConversionFunction(WidgetBlueprint, Binding, FMVVMBlueprintFunctionReference(WidgetBlueprint, NewConversionFunction));
}

void UMVVMEditorSubsystem::SetSourceToDestinationConversionFunction(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, FMVVMBlueprintFunctionReference NewConversionFunction)
{
	if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
	{
		if (NewConversionFunction.GetType() == EMVVMBlueprintFunctionReferenceType::Function)
		{
			const UFunction* NewFunction = NewConversionFunction.GetFunction(WidgetBlueprint);

			// The new source path will be the conversion function, only validate whether the conversion's return type matches the destination
			if (!IsValidConversionFunction(WidgetBlueprint, NewFunction, FMVVMBlueprintPropertyPath(), Binding.DestinationPath))
			{
				NewConversionFunction = FMVVMBlueprintFunctionReference();
			}
		}
		else if (NewConversionFunction.GetType() == EMVVMBlueprintFunctionReferenceType::Node)
		{
			if (NewConversionFunction.GetNode().Get() == nullptr)
			{
				NewConversionFunction = FMVVMBlueprintFunctionReference();
			}
		}

		const FMVVMBlueprintFunctionReference PreviousConversionFunction = Binding.Conversion.SourceToDestinationConversion != nullptr ? Binding.Conversion.SourceToDestinationConversion->GetConversionFunction() : FMVVMBlueprintFunctionReference();
		if (PreviousConversionFunction != NewConversionFunction)
		{
			FScopedTransaction Transaction(LOCTEXT("SetConversionFunction", "Set Conversion Function"));

			WidgetBlueprint->Modify();

			UE::MVVM::Private::OnBindingPreEditChange(View, GET_MEMBER_NAME_CHECKED(FMVVMBlueprintViewBinding, Conversion));

			if (Binding.Conversion.SourceToDestinationConversion)
			{
				Binding.Conversion.SourceToDestinationConversion->RemoveWrapperGraph(WidgetBlueprint);
				Binding.Conversion.SourceToDestinationConversion = nullptr;
			}
			Binding.SourcePath = FMVVMBlueprintPropertyPath();

			if (NewConversionFunction.GetType() != EMVVMBlueprintFunctionReferenceType::None)
			{
				Binding.Conversion.SourceToDestinationConversion = NewObject<UMVVMBlueprintViewConversionFunction>(WidgetBlueprint);
				FName GraphName = UE::MVVM::ConversionFunctionHelper::CreateWrapperName(Binding, true);

				// Set Destination Path in case this is an async conversion function which will handle destination update in graph
				Binding.Conversion.SourceToDestinationConversion->SetDestinationPath(Binding.DestinationPath);
				Binding.Conversion.SourceToDestinationConversion->Initialize(WidgetBlueprint, GraphName, NewConversionFunction);
			}

			GenerateBindToDestinationPathsForBinding(WidgetBlueprint, Binding);

			UE::MVVM::Private::OnBindingPostEditChange(View, GET_MEMBER_NAME_CHECKED(FMVVMBlueprintViewBinding, Conversion));
			FBlueprintEditorUtils::MarkBlueprintAsModified(WidgetBlueprint);
		}
	}
}

void UMVVMEditorSubsystem::SetDestinationToSourceConversionFunction(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, const UFunction* NewConversionFunction)
{
	SetDestinationToSourceConversionFunction(WidgetBlueprint, Binding, FMVVMBlueprintFunctionReference(WidgetBlueprint, NewConversionFunction));
}

void UMVVMEditorSubsystem::SetDestinationToSourceConversionFunction(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, FMVVMBlueprintFunctionReference NewConversionFunction)
{
	if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
	{
		if (NewConversionFunction.GetType() == EMVVMBlueprintFunctionReferenceType::Function)
		{
			const UFunction* NewFunction = NewConversionFunction.GetFunction(WidgetBlueprint);
			// The new destination path will be the conversion function, only validate whether the conversion's return type matches the destination
			if (!IsValidConversionFunction(WidgetBlueprint, NewFunction, Binding.SourcePath, FMVVMBlueprintPropertyPath()))
			{
				NewConversionFunction = FMVVMBlueprintFunctionReference();
			}
		}
		else if (NewConversionFunction.GetType() == EMVVMBlueprintFunctionReferenceType::Node)
		{
			if (NewConversionFunction.GetNode().Get() == nullptr)
			{
				NewConversionFunction = FMVVMBlueprintFunctionReference();
			}
		}

		const FMVVMBlueprintFunctionReference PreviousConversionFunction = Binding.Conversion.DestinationToSourceConversion != nullptr ? Binding.Conversion.DestinationToSourceConversion->GetConversionFunction() : FMVVMBlueprintFunctionReference();
		if (PreviousConversionFunction != NewConversionFunction)
		{
			FScopedTransaction Transaction(LOCTEXT("SetConversionFunction", "Set Conversion Function"));

			WidgetBlueprint->Modify();

			UE::MVVM::Private::OnBindingPreEditChange(View, GET_MEMBER_NAME_CHECKED(FMVVMBlueprintViewBinding, Conversion));

			if (Binding.Conversion.DestinationToSourceConversion)
			{
				Binding.Conversion.DestinationToSourceConversion->RemoveWrapperGraph(WidgetBlueprint);
				Binding.Conversion.DestinationToSourceConversion = nullptr;
			}
			Binding.DestinationPath = FMVVMBlueprintPropertyPath();

			if (NewConversionFunction.GetType() != EMVVMBlueprintFunctionReferenceType::None)
			{
				Binding.Conversion.DestinationToSourceConversion = NewObject<UMVVMBlueprintViewConversionFunction>(WidgetBlueprint);
				FName GraphName = UE::MVVM::ConversionFunctionHelper::CreateWrapperName(Binding, true);

				// Set Destination Path in case this is an async conversion function which will handle destination update in graph
				Binding.Conversion.DestinationToSourceConversion->SetDestinationPath(Binding.DestinationPath);
				Binding.Conversion.DestinationToSourceConversion->Initialize(WidgetBlueprint, GraphName, NewConversionFunction);
			}

			UE::MVVM::Private::OnBindingPostEditChange(View, GET_MEMBER_NAME_CHECKED(FMVVMBlueprintViewBinding, Conversion));
			FBlueprintEditorUtils::MarkBlueprintAsModified(WidgetBlueprint);
		}
	}
}

FMVVMBlueprintPropertyPath UMVVMEditorSubsystem::ResolvePropertyPath(UWidgetBlueprint* WidgetBlueprint, UObject* Context, const FString& PropertyPath, FString& OutError) const
{
	if (WidgetBlueprint == nullptr)
	{
		OutError = FString::Printf(TEXT("Null WidgetBlueprint."));
		return FMVVMBlueprintPropertyPath();
	}

	if (Context == nullptr)
	{
		// A freshly created/uncompiled blueprint may not have a GeneratedClass yet.
		UClass* SelfClass = WidgetBlueprint->GeneratedClass ? WidgetBlueprint->GeneratedClass : WidgetBlueprint->SkeletonGeneratedClass;

		TArray<UE::MVVM::FMVVMConstFieldVariant> FieldChain;
		if (!UE::MVVM::Private::FindFieldChainFromPath(SelfClass, PropertyPath, FieldChain, OutError))
		{
			if (OutError.IsEmpty())
			{
				OutError = FString::Printf(TEXT("Invalid property path '%s'. Property does not exist in widget '%s'"), *PropertyPath, *WidgetBlueprint->GetName());
			}
			return FMVVMBlueprintPropertyPath();
		}

		// Get path to Widget Blueprint property
		FMVVMBlueprintPropertyPath BlueprintPropertyPath;
		BlueprintPropertyPath.SetSelfContext();
		for (const UE::MVVM::FMVVMConstFieldVariant& Field : FieldChain)
		{
			BlueprintPropertyPath.AppendPropertyPath(WidgetBlueprint, Field);
		}
		return BlueprintPropertyPath;
	}

	if (UWidget* Widget = Cast<UWidget>(Context))
	{
		TArray<UE::MVVM::FMVVMConstFieldVariant> FieldChain;
		if (!UE::MVVM::Private::FindFieldChainFromPath(Widget->GetClass(), PropertyPath, FieldChain, OutError))
		{
			if (OutError.IsEmpty())
			{
				OutError = FString::Printf(TEXT("Invalid property path '%s'. Property does not exist in '%s'"), *PropertyPath, *Widget->GetName());
			}
			return FMVVMBlueprintPropertyPath();
		}

		// Get path to Widget property
		FMVVMBlueprintPropertyPath BlueprintPropertyPath;
		BlueprintPropertyPath.SetWidgetName(Widget->GetFName());
		for (const UE::MVVM::FMVVMConstFieldVariant& Field : FieldChain)
		{
			BlueprintPropertyPath.AppendPropertyPath(WidgetBlueprint, Field);
		}
		return BlueprintPropertyPath;
	}

	if (UClass* ViewModelClass = Cast<UClass>(Context))
	{
		TArray<UE::MVVM::FMVVMConstFieldVariant> FieldChain;
		if (!UE::MVVM::Private::FindFieldChainFromPath(ViewModelClass, PropertyPath, FieldChain, OutError))
		{
			if (OutError.IsEmpty())
			{
				OutError = FString::Printf(TEXT("Invalid property path '%s'. Property does not exist in '%s'"), *PropertyPath, *ViewModelClass->GetName());
			}
			return FMVVMBlueprintPropertyPath();
		}

		// Get path to Widget View Model property
		UMVVMBlueprintView* View = GetView(WidgetBlueprint);
		if (!IsValid(View))
		{
			OutError = FString::Printf(TEXT("Invalid MVVM View."));
			return FMVVMBlueprintPropertyPath();
		}

		FGuid ViewModelId;
		for (const FMVVMBlueprintViewModelContext& ViewModelContext : View->GetViewModels())
		{
			// A Blueprint ViewModel is also matched by its other classes (e.g. the SKEL_ class, which already contains
			// properties that were added since the last compile), not only by the generated class registered on the widget.
			const UClass* RegisteredClass = ViewModelContext.GetViewModelClass();
			if (Context == RegisteredClass
				|| (RegisteredClass != nullptr && ViewModelClass->ClassGeneratedBy != nullptr && ViewModelClass->ClassGeneratedBy == RegisteredClass->ClassGeneratedBy))
			{
				ViewModelId = ViewModelContext.GetViewModelId();
				break;
			}
		}

		if (!ViewModelId.IsValid())
		{
			OutError = FString::Printf(TEXT("ViewModel class '%s' not on widget blueprint %s."), *ViewModelClass->GetName(), *WidgetBlueprint->GetName());
			return FMVVMBlueprintPropertyPath();
		}

		FMVVMBlueprintPropertyPath BlueprintPropertyPath;
		BlueprintPropertyPath.SetViewModelId(ViewModelId);
		for (const UE::MVVM::FMVVMConstFieldVariant& Field : FieldChain)
		{
			BlueprintPropertyPath.AppendPropertyPath(WidgetBlueprint, Field);
		}
		return BlueprintPropertyPath;
	}

	OutError = FString::Printf(TEXT("Invalid Context '%s'. Must derive UWidget, UClass or be null."), *Context->GetName());
	return FMVVMBlueprintPropertyPath();
}

void UMVVMEditorSubsystem::SetDestinationPathForBinding(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, FMVVMBlueprintPropertyPath PropertyPath, bool bAllowEventConversion)
{
	if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
	{
		bool bHasConversion = Binding.Conversion.DestinationToSourceConversion != nullptr;
		bool bEventSupported = bAllowEventConversion && UMVVMBlueprintViewEvent::Supports(WidgetBlueprint, PropertyPath);

		if (bEventSupported || bHasConversion || Binding.DestinationPath != PropertyPath)
		{
			FScopedTransaction Transaction(LOCTEXT("SetBindingProperty", "Set Binding Property"));

			UE::MVVM::Private::OnBindingPreEditChange(View, GET_MEMBER_NAME_CHECKED(FMVVMBlueprintViewBinding, DestinationPath));

			UMVVMBlueprintViewEvent* Event = nullptr;
			if (bEventSupported)
			{
				Event = AddEvent(WidgetBlueprint);
			}

			if (Event)
			{
				Event->SetEventPath(PropertyPath);
				View->RemoveBinding(&Binding);
			}
			else
			{
				if (Binding.Conversion.DestinationToSourceConversion)
				{
					Binding.Conversion.DestinationToSourceConversion->RemoveWrapperGraph(WidgetBlueprint);
					Binding.Conversion.DestinationToSourceConversion = nullptr;
				}
				Binding.DestinationPath = PropertyPath;
			}

			GenerateBindToDestinationPathsForBinding(WidgetBlueprint, Binding);

			UE::MVVM::Private::OnBindingPostEditChange(View, GET_MEMBER_NAME_CHECKED(FMVVMBlueprintViewBinding, DestinationPath));
			FBlueprintEditorUtils::MarkBlueprintAsModified(WidgetBlueprint);
		}
	}
}

void UMVVMEditorSubsystem::SetSourcePathForBinding(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, FMVVMBlueprintPropertyPath PropertyPath)
{
	if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
	{
		bool bHasConversion = Binding.Conversion.SourceToDestinationConversion != nullptr;
		if (bHasConversion || Binding.SourcePath != PropertyPath)
		{
			FScopedTransaction Transaction(LOCTEXT("SetBindingProperty", "Set Binding Property"));

			UE::MVVM::Private::OnBindingPreEditChange(View, GET_MEMBER_NAME_CHECKED(FMVVMBlueprintViewBinding, SourcePath));

			if (Binding.Conversion.SourceToDestinationConversion)
			{
				Binding.Conversion.SourceToDestinationConversion->RemoveWrapperGraph(WidgetBlueprint);
				Binding.Conversion.SourceToDestinationConversion = nullptr;
			}
			Binding.SourcePath = PropertyPath;

			UE::MVVM::Private::OnBindingPostEditChange(View, GET_MEMBER_NAME_CHECKED(FMVVMBlueprintViewBinding, SourcePath));
			FBlueprintEditorUtils::MarkBlueprintAsModified(WidgetBlueprint);
		}
	}
}

void UMVVMEditorSubsystem::OverrideExecutionModeForBinding(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, EMVVMExecutionMode Mode)
{
	if (!Binding.bOverrideExecutionMode || Binding.OverrideExecutionMode != Mode)
	{
		if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
		{
			FScopedTransaction Transaction(LOCTEXT("SetExecutionMode", "Set Execution Mode"));

			UE::MVVM::Private::OnBindingPreEditChange(View, GET_MEMBER_NAME_CHECKED(FMVVMBlueprintViewBinding, OverrideExecutionMode));

			Binding.bOverrideExecutionMode = true;
			Binding.OverrideExecutionMode = Mode;

			UE::MVVM::Private::OnBindingPostEditChange(View, GET_MEMBER_NAME_CHECKED(FMVVMBlueprintViewBinding, OverrideExecutionMode));
			FBlueprintEditorUtils::MarkBlueprintAsModified(WidgetBlueprint);
		}
	}
}

void UMVVMEditorSubsystem::ResetExecutionModeForBinding(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding)
{
	if (Binding.bOverrideExecutionMode)
	{
		if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
		{
			FScopedTransaction Transaction(LOCTEXT("ResetExecutionMode", "Reset Execution Mode"));

			UE::MVVM::Private::OnBindingPreEditChange(View, GET_MEMBER_NAME_CHECKED(FMVVMBlueprintViewBinding, OverrideExecutionMode));

			Binding.bOverrideExecutionMode = false;

			UE::MVVM::Private::OnBindingPostEditChange(View, GET_MEMBER_NAME_CHECKED(FMVVMBlueprintViewBinding, OverrideExecutionMode));
			FBlueprintEditorUtils::MarkBlueprintAsModified(WidgetBlueprint);
		}
	}
}

void UMVVMEditorSubsystem::SetBindingTypeForBinding(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, EMVVMBindingMode Type)
{
	if (Binding.BindingType != Type)
	{
		if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
		{
			FScopedTransaction Transaction(LOCTEXT("SetBindingType", "Set Binding Type"));

			UE::MVVM::Private::OnBindingPreEditChange(View, GET_MEMBER_NAME_CHECKED(FMVVMBlueprintViewBinding, BindingType));

			Binding.BindingType = Type;

			UE::MVVM::Private::OnBindingPostEditChange(View, GET_MEMBER_NAME_CHECKED(FMVVMBlueprintViewBinding, BindingType));
			FBlueprintEditorUtils::MarkBlueprintAsModified(WidgetBlueprint);
		}
	}
}

void UMVVMEditorSubsystem::SetEnabledForBinding(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, bool bEnabled)
{
	if (Binding.bEnabled != bEnabled)
	{
		if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
		{
			FScopedTransaction Transaction(LOCTEXT("SetBindingEnabled", "Set Binding Enabled"));

			UE::MVVM::Private::OnBindingPreEditChange(View, GET_MEMBER_NAME_CHECKED(FMVVMBlueprintViewBinding, bEnabled));

			Binding.bEnabled = bEnabled;

			UE::MVVM::Private::OnBindingPostEditChange(View, GET_MEMBER_NAME_CHECKED(FMVVMBlueprintViewBinding, bEnabled));
			FBlueprintEditorUtils::MarkBlueprintAsModified(WidgetBlueprint);
		}
	}
}

void UMVVMEditorSubsystem::SetCompileForBinding(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, bool bCompile)
{
	if (Binding.bCompile != bCompile)
	{
		if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
		{
			FScopedTransaction Transaction(LOCTEXT("SetBindingCompiled", "Set Binding Compiled"));

			UE::MVVM::Private::OnBindingPreEditChange(View, GET_MEMBER_NAME_CHECKED(FMVVMBlueprintViewBinding, bCompile));

			Binding.bCompile = bCompile;

			UE::MVVM::Private::OnBindingPostEditChange(View, GET_MEMBER_NAME_CHECKED(FMVVMBlueprintViewBinding, bCompile));
			FBlueprintEditorUtils::MarkBlueprintAsModified(WidgetBlueprint);
		}
	}
}

void UMVVMEditorSubsystem::GenerateBindToDestinationPathsForBinding(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding)
{
	if (UMVVMBlueprintViewConversionFunction* ConversionFunction = Binding.Conversion.GetConversionFunction(UE::MVVM::IsForwardBinding(Binding.BindingType)))
	{
		FString MVVMBindToDestinationString = UE::MVVM::FConversionHelper::GetBindToDestinationStringFromConversionFunction(WidgetBlueprint,ConversionFunction);
		if (!MVVMBindToDestinationString.IsEmpty())
		{
			auto GetPinId = [&](const FString& InParamName)
				{
					for (const FMVVMBlueprintPin& Pin : Binding.Conversion.SourceToDestinationConversion->GetPins())
					{
						if (Pin.GetId().GetNames().Contains(InParamName))
						{
							return Pin.GetId();
						}
					}

					return FMVVMBlueprintPinId();
				};

			FMVVMBlueprintPinId MVVMBindToDestinationPinId = GetPinId(MVVMBindToDestinationString);
			if (MVVMBindToDestinationPinId.IsValid())
			{
				const UMVVMEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>();
				Subsystem->SetPathForConversionFunctionArgument(WidgetBlueprint, Binding, MVVMBindToDestinationPinId, Binding.DestinationPath, true);
			}
		}
	}
}

void UMVVMEditorSubsystem::SetEventPath(UMVVMBlueprintViewEvent* Event, FMVVMBlueprintPropertyPath PropertyPath, bool bRequestBindingConversion)
{
	UMVVMBlueprintView* View = Event ? Event->GetOuterUMVVMBlueprintView() : nullptr;
	if (View)
	{
		UWidgetBlueprint* WidgetBlueprint = Event->GetOuterUMVVMBlueprintView()->GetOuterUMVVMWidgetBlueprintExtension_View()->GetWidgetBlueprint();

		FScopedTransaction Transaction(LOCTEXT("SetEventPath", "Set Event Path"));

		FName EventPath = "EventPath";
		UE::MVVM::Private::OnEventPreEditChange(Event, EventPath);

		bool bSupports = UMVVMBlueprintViewEvent::Supports(WidgetBlueprint, PropertyPath);

		if (bRequestBindingConversion || !bSupports)
		{
			FMVVMBlueprintViewBinding& Binding = AddBinding(WidgetBlueprint);
			SetDestinationPathForBinding(WidgetBlueprint, Binding, PropertyPath, false);
			View->RemoveEvent(Event);
		}
		if (bSupports)
		{
			Event->SetEventPath(PropertyPath);
		}
		else
		{
			Event->SetEventPath(FMVVMBlueprintPropertyPath());
		}

		UE::MVVM::Private::OnEventPostEditChange(Event, EventPath);
	}
}

void UMVVMEditorSubsystem::SetEventDestinationPath(UMVVMBlueprintViewEvent* Event, FMVVMBlueprintPropertyPath PropertyPath)
{
	const UMVVMBlueprintView* View = Event ? Event->GetOuterUMVVMBlueprintView() : nullptr;
	if (View)
	{
		FScopedTransaction Transaction(LOCTEXT("SetEventDestinationPath", "Set Destination Path"));

		FName DestinationPath = "DestinationPath";
		UE::MVVM::Private::OnEventPreEditChange(Event, DestinationPath);

		Event->SetDestinationPath(PropertyPath);

		UE::MVVM::Private::OnEventPostEditChange(Event, DestinationPath);
	}
}

void UMVVMEditorSubsystem::SetEventArgumentPath(UMVVMBlueprintViewEvent* Event,  const FMVVMBlueprintPinId& ParameterId, const FMVVMBlueprintPropertyPath& Path) const
{
	const UMVVMBlueprintView* View = Event ? Event->GetOuterUMVVMBlueprintView() : nullptr;
	if (View)
	{
		FScopedTransaction Transaction(LOCTEXT("SetEventPath", "Set Event Path"));

		UE::MVVM::Private::OnEventPreEditChange(Event, "SavedPins");
	
		Event->SetPinPath(ParameterId, Path);

		UE::MVVM::Private::OnEventPostEditChange(Event, "SavedPins");
	}
}

void UMVVMEditorSubsystem::SetEnabledForEvent(UMVVMBlueprintViewEvent* Event, bool bEnabled)
{
	if (Event->bEnabled != bEnabled)
	{
		const UMVVMBlueprintView* View = Event ? Event->GetOuterUMVVMBlueprintView() : nullptr;
		if (View)
		{
			FScopedTransaction Transaction(LOCTEXT("SetBindingEnabled", "Set Binding Enabled"));

			UE::MVVM::Private::OnEventPreEditChange(Event, GET_MEMBER_NAME_CHECKED(UMVVMBlueprintViewEvent, bEnabled));

			Event->bEnabled = bEnabled;

			UE::MVVM::Private::OnEventPostEditChange(Event, GET_MEMBER_NAME_CHECKED(UMVVMBlueprintViewEvent, bEnabled));
		}
	}
}

void UMVVMEditorSubsystem::SetCompileForEvent(UMVVMBlueprintViewEvent* Event, bool bCompile)
{
	if (Event->bCompile != bCompile)
	{
		const UMVVMBlueprintView* View = Event ? Event->GetOuterUMVVMBlueprintView() : nullptr;
		if (View)
		{
			FScopedTransaction Transaction(LOCTEXT("SetBindingCompiled", "Set Binding Compiled"));

			UE::MVVM::Private::OnEventPreEditChange(Event, GET_MEMBER_NAME_CHECKED(UMVVMBlueprintViewEvent, bCompile));

			Event->bCompile = bCompile;

			UE::MVVM::Private::OnEventPostEditChange(Event, GET_MEMBER_NAME_CHECKED(UMVVMBlueprintViewEvent, bCompile));
		}
	}
}

void UMVVMEditorSubsystem::SetConditionPath(UMVVMBlueprintViewCondition* Condition, FMVVMBlueprintPropertyPath PropertyPath, bool bRequestBindingConversion)
{
	const UMVVMBlueprintView* View = Condition ? Condition->GetOuterUMVVMBlueprintView() : nullptr;
	if (View)
	{
		FScopedTransaction Transaction(LOCTEXT("SetConditionPath", "Set Condition Path"));

		FName ConditionPath = "ConditionPath";
		UE::MVVM::Private::OnConditionPreEditChange(Condition, ConditionPath);

		Condition->SetConditionPath(PropertyPath);

		UE::MVVM::Private::OnConditionPostEditChange(Condition, ConditionPath);
	}
}

void UMVVMEditorSubsystem::SetConditionDestinationPath(UMVVMBlueprintViewCondition* Condition, FMVVMBlueprintPropertyPath PropertyPath)
{
	const UMVVMBlueprintView* View = Condition ? Condition->GetOuterUMVVMBlueprintView() : nullptr;
	if (View)
	{
		FScopedTransaction Transaction(LOCTEXT("SetConditionDestinationPath", "Set Condition Destination Path"));

		FName DestinationPath = "DestinationPath";
		UE::MVVM::Private::OnConditionPreEditChange(Condition, DestinationPath);

		Condition->SetDestinationPath(PropertyPath);

		UE::MVVM::Private::OnConditionPostEditChange(Condition, DestinationPath);
	}
}

void UMVVMEditorSubsystem::SetConditionArgumentPath(UMVVMBlueprintViewCondition* Condition, const FMVVMBlueprintPinId& PinId, const FMVVMBlueprintPropertyPath& PropertyPath) const
{
	const UMVVMBlueprintView* View = Condition ? Condition->GetOuterUMVVMBlueprintView() : nullptr;
	if (View)
	{
		FScopedTransaction Transaction(LOCTEXT("SetConditionParameterPath", "Set Condition Parameter Path"));

		UE::MVVM::Private::OnConditionPreEditChange(Condition, "SavedPins");

		Condition->SetPinPath(PinId, PropertyPath);

		UE::MVVM::Private::OnConditionPostEditChange(Condition, "SavedPins");
	}

}

void UMVVMEditorSubsystem::SetEnabledForCondition(UMVVMBlueprintViewCondition* Condition, bool bEnabled)
{
	if (Condition->bEnabled != bEnabled)
	{
		const UMVVMBlueprintView* View = Condition ? Condition->GetOuterUMVVMBlueprintView() : nullptr;
		if (View)
		{
			FScopedTransaction Transaction(LOCTEXT("SetBindingEnabled", "Set Binding Enabled"));

			UE::MVVM::Private::OnConditionPreEditChange(Condition, GET_MEMBER_NAME_CHECKED(UMVVMBlueprintViewCondition, bEnabled));

			Condition->bEnabled = bEnabled;

			UE::MVVM::Private::OnConditionPostEditChange(Condition, GET_MEMBER_NAME_CHECKED(UMVVMBlueprintViewCondition, bEnabled));
		}
	}
}

void UMVVMEditorSubsystem::SetCompileForCondition(UMVVMBlueprintViewCondition* Condition, bool bCompile)
{
	if (Condition->bCompile != bCompile)
	{
		const UMVVMBlueprintView* View = Condition ? Condition->GetOuterUMVVMBlueprintView() : nullptr;
		if (View)
		{
			FScopedTransaction Transaction(LOCTEXT("SetBindingCompiled", "Set Binding Compiled"));

			UE::MVVM::Private::OnConditionPreEditChange(Condition, GET_MEMBER_NAME_CHECKED(UMVVMBlueprintViewCondition, bCompile));

			Condition->bCompile = bCompile;

			UE::MVVM::Private::OnConditionPostEditChange(Condition, GET_MEMBER_NAME_CHECKED(UMVVMBlueprintViewCondition, bCompile));
		}
	}
}

void UMVVMEditorSubsystem::SetConditionOperation(UMVVMBlueprintViewCondition* Condition, EMVVMConditionOperation Operation)
{
	const UMVVMBlueprintView* View = Condition ? Condition->GetOuterUMVVMBlueprintView() : nullptr;
	if (View)
	{
		FScopedTransaction Transaction(LOCTEXT("SetConditionOperation", "Set Condition Operation"));

		FName ConditionOperation = "ConditionOperation";
		UE::MVVM::Private::OnConditionPreEditChange(Condition, ConditionOperation);

		Condition->SetOperation(Operation);

		UE::MVVM::Private::OnConditionPostEditChange(Condition, ConditionOperation);
	}

}

void UMVVMEditorSubsystem::SetConditionOperationValue(UMVVMBlueprintViewCondition* Condition, float Value)
{
	const UMVVMBlueprintView* View = Condition ? Condition->GetOuterUMVVMBlueprintView() : nullptr;
	if (View)
	{
		FScopedTransaction Transaction(LOCTEXT("SetConditionOperationValue", "Set Condition Operation Value"));

		FName ValueName = "Value";
		UE::MVVM::Private::OnConditionPreEditChange(Condition, ValueName);

		Condition->SetOperationValue(Value);

		UE::MVVM::Private::OnConditionPostEditChange(Condition, ValueName);
	}
}

void UMVVMEditorSubsystem::SetConditionOperationMaxValue(UMVVMBlueprintViewCondition* Condition, float MaxValue)
{
	const UMVVMBlueprintView* View = Condition ? Condition->GetOuterUMVVMBlueprintView() : nullptr;
	if (View)
	{
		FScopedTransaction Transaction(LOCTEXT("SetConditionOperationMaxValue", "Set Condition Operation Maximum Value"));

		FName ValueName = "MaxValue";
		UE::MVVM::Private::OnConditionPreEditChange(Condition, ValueName);

		Condition->SetOperationMaxValue(MaxValue);

		UE::MVVM::Private::OnConditionPostEditChange(Condition, ValueName);
	}
}


namespace UE::MVVM::Private
{
UClass* GetCallingContext(const UWidgetBlueprint* WidgetBlueprint)
{
	return WidgetBlueprint->GeneratedClass ? WidgetBlueprint->GeneratedClass :
		WidgetBlueprint->SkeletonGeneratedClass ? WidgetBlueprint->SkeletonGeneratedClass : WidgetBlueprint->ParentClass;
}
}

bool UMVVMEditorSubsystem::IsValidConversionFunction(const UWidgetBlueprint* WidgetBlueprint, const UFunction* Function, const FMVVMBlueprintPropertyPath& Source, const FMVVMBlueprintPropertyPath& Destination) const
{
	if (WidgetBlueprint == nullptr || Function == nullptr)
	{
		return false;
	}

	UClass* CallingContext = UE::MVVM::Private::GetCallingContext(WidgetBlueprint);

	const FProperty* SourceProperty = nullptr;
	TArray<UE::MVVM::FMVVMConstFieldVariant> SourceFields = Source.GetFields(CallingContext);
	if (SourceFields.Num() > 0)
	{
		SourceProperty = SourceFields.Last().IsProperty() ? SourceFields.Last().GetProperty() : UE::MVVM::BindingHelper::GetReturnProperty(SourceFields.Last().GetFunction());
	}

	const FProperty* DestinationProperty = nullptr;
	TArray<UE::MVVM::FMVVMConstFieldVariant> DestFields = Destination.GetFields(CallingContext);
	if (DestFields.Num() > 0)
	{
		if (!DestFields.Last().IsEmpty())
		{
			DestinationProperty = DestFields.Last().IsProperty() ? DestFields.Last().GetProperty() : UE::MVVM::BindingHelper::GetFirstArgumentProperty(DestFields.Last().GetFunction());
		}
	}

	return IsValidConversionFunction(WidgetBlueprint, Function, SourceProperty, DestinationProperty);
}

bool UMVVMEditorSubsystem::IsValidConversionFunction(const UWidgetBlueprint* WidgetBlueprint, const UFunction* Function, const FProperty* ExpectedArgumentType, const FProperty* ExptectedReturnType) const
{
	if (WidgetBlueprint == nullptr || Function == nullptr)
	{
		return false;
	}

	if (!UMVVMBlueprintViewConversionFunction::IsValidConversionFunction(WidgetBlueprint, Function))
	{
		return false;
	}


	// check that at least one source -> argument binding is compatible
	if (ExpectedArgumentType)
	{
		TValueOrError<TArray<const FProperty*>, FText> ArgumentsResult = UE::MVVM::BindingHelper::TryGetArgumentsForConversionFunction(Function);
		check(ArgumentsResult.HasValue());

		bool bAnyCompatible = false;

		const TArray<const FProperty*>& ConversionArgProperties = ArgumentsResult.GetValue();
		for (const FProperty* ArgumentProperty : ConversionArgProperties)
		{
			if (UE::MVVM::BindingHelper::ArePropertiesCompatible(ExpectedArgumentType, ArgumentProperty))
			{
				bAnyCompatible = true;
				break;
			}
		}
		if (!bAnyCompatible)
		{
			return false;
		}
	}

	if (ExptectedReturnType)
	{
		TValueOrError<const FProperty*, FText> ReturnResult = UE::MVVM::BindingHelper::TryGetReturnTypeForConversionFunction(Function);
		check(ReturnResult.HasValue());

		// check that the return -> dest is valid
		if (!UE::MVVM::BindingHelper::ArePropertiesCompatible(ReturnResult.GetValue(), ExptectedReturnType))
		{
			return false;
		}
	}

	return true;
}

bool UMVVMEditorSubsystem::IsValidConversionNode(const UWidgetBlueprint* WidgetBlueprint, const TSubclassOf<UK2Node> Function, const FMVVMBlueprintPropertyPath& Source, const FMVVMBlueprintPropertyPath& Destination) const
{
	if (WidgetBlueprint == nullptr || Function.Get() == nullptr)
	{
		return false;
	}

	UClass* CallingContext = UE::MVVM::Private::GetCallingContext(WidgetBlueprint);

	const FProperty* SourceProperty = nullptr;
	TArray<UE::MVVM::FMVVMConstFieldVariant> SourceFields = Source.GetFields(CallingContext);
	if (SourceFields.Num() > 0)
	{
		SourceProperty = SourceFields.Last().IsProperty() ? SourceFields.Last().GetProperty() : UE::MVVM::BindingHelper::GetReturnProperty(SourceFields.Last().GetFunction());
	}

	const FProperty* DestinationProperty = nullptr;
	TArray<UE::MVVM::FMVVMConstFieldVariant> DestFields = Destination.GetFields(CallingContext);
	if (DestFields.Num() > 0)
	{
		if (!DestFields.Last().IsEmpty())
		{
			DestinationProperty = DestFields.Last().IsProperty() ? DestFields.Last().GetProperty() : UE::MVVM::BindingHelper::GetFirstArgumentProperty(DestFields.Last().GetFunction());
		}
	}

	return IsValidConversionNode(WidgetBlueprint, Function, SourceProperty, DestinationProperty);
}

bool UMVVMEditorSubsystem::IsValidConversionNode(const UWidgetBlueprint* WidgetBlueprint, const TSubclassOf<UK2Node> Function, const FProperty* ExpectedArgumentType, const FProperty* ExptectedReturnType) const
{
	if (WidgetBlueprint == nullptr || Function.Get() == nullptr)
	{
		return false;
	}

	if (!UMVVMBlueprintViewConversionFunction::IsValidConversionNode(WidgetBlueprint, Function))
	{
		return false;
	}

	UClass* CallingContext = UE::MVVM::Private::GetCallingContext(WidgetBlueprint);

	// check that at least one source -> argument binding is compatible
	if (ExpectedArgumentType)
	{
		FEdGraphPinType SourcePinType;
		if (!GetDefault<UEdGraphSchema_K2>()->ConvertPropertyToPinType(ExpectedArgumentType, SourcePinType))
		{
			return false;
		}

		TArray<UEdGraphPin*> InputPins = UE::MVVM::ConversionFunctionHelper::FindInputPins(Function.GetDefaultObject());
		if (InputPins.Num() == 0)
		{
			return false;
		}

		bool bAnyCompatible = false;
		for (const UEdGraphPin* ArgumentPin : InputPins)
		{
			bool bIgnoreArray = true;
			const bool bTypesMatch = GetDefault<UEdGraphSchema_K2>()->ArePinTypesCompatible(SourcePinType, ArgumentPin->PinType, CallingContext, bIgnoreArray);
			if (bTypesMatch)
			{
				bAnyCompatible = true;
				break;
			}
		}
		if (!bAnyCompatible)
		{
			return false;
		}
	}

	if (ExptectedReturnType)
	{
		FEdGraphPinType DestinationPinType;
		if (!GetDefault<UEdGraphSchema_K2>()->ConvertPropertyToPinType(ExptectedReturnType, DestinationPinType))
		{
			return false;
		}

		UEdGraphPin* ReturnPin = UE::MVVM::ConversionFunctionHelper::FindOutputPin(Function.GetDefaultObject());
		if (ReturnPin == nullptr)
		{
			return false;
		}

		// check that the return -> dest is valid
		bool bIgnoreArray = true;
		const bool bTypesMatch = GetDefault<UEdGraphSchema_K2>()->ArePinTypesCompatible(ReturnPin->PinType, DestinationPinType, CallingContext, bIgnoreArray);
		if (!bTypesMatch)
		{
			return false;
		}
	}

	return true;
}

bool UMVVMEditorSubsystem::IsValidConversionFunction(const UWidgetBlueprint* WidgetBlueprint, UE::MVVM::FConversionFunctionValue Function, const FProperty* ExpectedArgumentType, const FProperty* ExptectedReturnType) const
{
	if (Function.IsFunction())
	{
		return IsValidConversionFunction(WidgetBlueprint, Function.GetFunction(), ExpectedArgumentType, ExptectedReturnType);
	}
	else if (Function.IsNode())
	{
		return IsValidConversionNode(WidgetBlueprint, Function.GetNode(), ExpectedArgumentType, ExptectedReturnType);
	}
	return false;
}

bool UMVVMEditorSubsystem::IsSimpleConversionFunction(const UFunction* Function) const
{
	TValueOrError<const FProperty*, FText> ReturnResult = UE::MVVM::BindingHelper::TryGetReturnTypeForConversionFunction(Function);
	if (ReturnResult.HasError())
	{
		return false;
	}

	const FProperty* ReturnProperty = ReturnResult.GetValue();
	if (ReturnProperty == nullptr)
	{
		return false;
	}

	TValueOrError<TArray<const FProperty*>, FText> ArgumentsResult = UE::MVVM::BindingHelper::TryGetArgumentsForConversionFunction(Function);
	if (ArgumentsResult.HasError())
	{
		return false;
	}

	return ArgumentsResult.GetValue().Num() == 1;
}

UEdGraph* UMVVMEditorSubsystem::GetConversionFunctionGraph(const UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintViewBinding& Binding, bool bSourceToDestination) const
{
	if (const UMVVMBlueprintViewConversionFunction* Found = Binding.Conversion.GetConversionFunction(bSourceToDestination))
	{
		return Found->GetWrapperGraph();
	}
	return nullptr;
}

UK2Node_CallFunction* UMVVMEditorSubsystem::GetConversionFunctionNode(const UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintViewBinding& Binding, bool bSourceToDestination) const
{
	return nullptr;
}

TArray<UFunction*> UMVVMEditorSubsystem::GetAvailableConversionFunctions(const UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintPropertyPath& Source, const FMVVMBlueprintPropertyPath& Destination) const
{
	if (WidgetBlueprint == nullptr)
	{
		return TArray<UFunction*>();
	}

	UClass* CallingContext = UE::MVVM::Private::GetCallingContext(WidgetBlueprint);

	const FProperty* SourceProperty = nullptr;
	TArray<UE::MVVM::FMVVMConstFieldVariant> SourceFields = Source.GetFields(CallingContext);
	if (SourceFields.Num() > 0)
	{
		SourceProperty = SourceFields.Last().IsProperty() ? SourceFields.Last().GetProperty() : UE::MVVM::BindingHelper::GetReturnProperty(SourceFields.Last().GetFunction());
	}

	const FProperty* DestinationProperty = nullptr;
	TArray<UE::MVVM::FMVVMConstFieldVariant> DestFields = Destination.GetFields(CallingContext);
	if (DestFields.Num() > 0)
	{
		if (!DestFields.Last().IsEmpty())
		{
			DestinationProperty = DestFields.Last().IsProperty() ? DestFields.Last().GetProperty() : UE::MVVM::BindingHelper::GetFirstArgumentProperty(DestFields.Last().GetFunction());
		}
	}

	TArray<UE::MVVM::FConversionFunctionValue> NewResult = GetConversionFunctions(WidgetBlueprint, SourceProperty, DestinationProperty);
	TArray<UFunction*> ConversionFunctions;
	ConversionFunctions.Reserve(NewResult.Num());

	Algo::TransformIf(NewResult, ConversionFunctions
		, [](const UE::MVVM::FConversionFunctionValue& Other)->bool{ return Other.IsFunction(); }
		, [](const UE::MVVM::FConversionFunctionValue& Other)->UFunction*{ return const_cast<UFunction*>(Other.GetFunction()); });

	ConversionFunctions.Sort([](const UFunction& A, const UFunction& B) -> bool
		{
			return A.GetFName().LexicalLess(B.GetFName());
		});
	return ConversionFunctions;
}

TArray<UE::MVVM::FConversionFunctionValue> UMVVMEditorSubsystem::GetConversionFunctions(const UWidgetBlueprint* WidgetBlueprint, const FProperty* ExpectedArgumentType, const FProperty* ExptectedReturnType) const
{
	EMVVMDeveloperConversionFunctionFilterType FilterType = GetDefault<UMVVMDeveloperProjectSettings>()->GetConversionFunctionFilter();
	if (FilterType == EMVVMDeveloperConversionFunctionFilterType::BlueprintActionRegistry)
	{
		TArray<UE::MVVM::FConversionFunctionValue> ConversionFunctions;

		auto AddFunction = [this, &ExptectedReturnType, &ExpectedArgumentType, WidgetBlueprint, &ConversionFunctions](const UFunction* Function)
		{
			if (IsValidConversionFunction(WidgetBlueprint, UE::MVVM::FConversionFunctionValue(Function), ExpectedArgumentType, ExptectedReturnType))
			{
				ConversionFunctions.Add(UE::MVVM::FConversionFunctionValue(Function));
			}
		};

		const FBlueprintActionDatabase::FActionRegistry& ActionRegistry = FBlueprintActionDatabase::Get().GetAllActions();
		for (auto It = ActionRegistry.CreateConstIterator(); It; ++It)
		{
			if (UObject* ActionObject = It->Key.ResolveObjectPtr())
			{
				for (const UBlueprintNodeSpawner* NodeSpawner : It->Value)
				{
					FBlueprintActionInfo BlueprintAction(ActionObject, NodeSpawner);
					const UFunction* Function = BlueprintAction.GetAssociatedFunction();
					if (Function != nullptr)
					{
						AddFunction(Function);
					}
				}
			}
		}
		return ConversionFunctions;
	}
	else if (FilterType == EMVVMDeveloperConversionFunctionFilterType::AllowedList)
	{
		if (!ConversionFunctionCollection.IsValid())
		{
			ConversionFunctionCollection = MakeUnique<UE::MVVM::ConversionFunctionLibrary::FCollection>();
		}
		return ConversionFunctionCollection->GetFunctions(WidgetBlueprint, ExpectedArgumentType, ExptectedReturnType);
	}

	return TArray<UE::MVVM::FConversionFunctionValue>();
}

TArray<FMVVMBlueprintPinId> UMVVMEditorSubsystem::GetConversionFunctionPins(const UWidgetBlueprint* WidgetBlueprint, const UE::MVVM::FConversionFunctionValue& Function, const FProperty* ExpectedArgumentType) const
{
	TArray<FMVVMBlueprintPinId> OutPins;
	if (Function.IsFunction())
	{
		TValueOrError<TArray<const FProperty*>, FText> ArgumentsResult = UE::MVVM::BindingHelper::TryGetArgumentsForConversionFunction(Function.GetFunction());
		if (ArgumentsResult.HasError())
		{
			return OutPins;
		}
		for (const FProperty* ArgumentProperty : ArgumentsResult.GetValue())
		{
			if (UE::MVVM::BindingHelper::ArePropertiesCompatible(ExpectedArgumentType, ArgumentProperty))
			{
				TArray<FName> Names = { ArgumentProperty->GetFName() };
				OutPins.Add(FMVVMBlueprintPinId(MoveTemp(Names)));
			}
		}

		return OutPins;
	}
	else if (Function.IsNode())
	{
		FEdGraphPinType SourcePinType;
		if (!GetDefault<UEdGraphSchema_K2>()->ConvertPropertyToPinType(ExpectedArgumentType, SourcePinType))
		{
			return OutPins;
		}

		UEdGraph* TempGraph = NewObject<UEdGraph>(GetTransientPackage(), UEdGraph::StaticClass());
		TempGraph->Schema = UEdGraphSchema_K2::StaticClass();

		// Setup input pins
		UK2Node* Node = NewObject<UK2Node>(TempGraph, Function.GetNode());
		Node->CreateNewGuid();
		Node->PostPlacedNewNode();
		Node->AllocateDefaultPins();

		TArray<UEdGraphPin*> InputPins = UE::MVVM::ConversionFunctionHelper::FindInputPins(Node);
		if (InputPins.Num() == 0)
		{
			return OutPins;
		}

		UClass* CallingContext = UE::MVVM::Private::GetCallingContext(WidgetBlueprint);

		bool bAnyCompatible = false;
		for (const UEdGraphPin* ArgumentPin : InputPins)
		{
			bool bIgnoreArray = true;
			if (GetDefault<UEdGraphSchema_K2>()->ArePinTypesCompatible(SourcePinType, ArgumentPin->PinType, CallingContext, bIgnoreArray))
			{
				TArray<FName> Names = { ArgumentPin->GetFName() };
				OutPins.Add(FMVVMBlueprintPinId(Names));
			}
		}
	}
	return OutPins;
}

FMVVMBlueprintPropertyPath UMVVMEditorSubsystem::GetPathForConversionFunctionArgument(const UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintViewBinding& Binding,  const FMVVMBlueprintPinId& ParameterId, bool bSourceToDestination) const
{
	UMVVMBlueprintViewConversionFunction* ConversionFunction = Binding.Conversion.GetConversionFunction(bSourceToDestination);
	if (ConversionFunction == nullptr)
	{
		return FMVVMBlueprintPropertyPath();
	}

	UEdGraphPin* GraphPin = ConversionFunction->GetOrCreateGraphPin(const_cast<UWidgetBlueprint*>(WidgetBlueprint), ParameterId);
	if (GraphPin == nullptr)
	{
		return FMVVMBlueprintPropertyPath();
	}

	return UE::MVVM::ConversionFunctionHelper::GetPropertyPathForPin(WidgetBlueprint, GraphPin, false);
}

void UMVVMEditorSubsystem::SetPathForConversionFunctionArgument(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding,  const FMVVMBlueprintPinId& ParameterId, const FMVVMBlueprintPropertyPath& Path, bool bSourceToDestination) const
{
	if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
	{
		const FText ParameterName = (!ParameterId.GetNames().IsEmpty()) ? FText::FromName(ParameterId.GetNames().Last()) : LOCTEXT("InvalidPin", "<Invalid Pin>");
		const FScopedTransaction Transaction(FText::Format(LOCTEXT("SetConversionFunctionParameter", "Changed conversion function parameter {0}"), ParameterName));

		FName NAME_Conversion = GET_MEMBER_NAME_CHECKED(FMVVMBlueprintViewBinding, Conversion);
		UE::MVVM::Private::OnBindingPreEditChange(View, NAME_Conversion);

		UMVVMBlueprintViewConversionFunction* ConversionFunction = Binding.Conversion.GetConversionFunction(bSourceToDestination);
		if (ConversionFunction)
		{
			ConversionFunction->SetGraphPin(WidgetBlueprint, ParameterId, Path);
		}
		FBlueprintEditorUtils::MarkBlueprintAsModified(WidgetBlueprint);

		UE::MVVM::Private::OnBindingPostEditChange(View, NAME_Conversion);
	}
}

void UMVVMEditorSubsystem::SetConversionFunctionForConversionFunctionArgument(UWidgetBlueprint* WidgetBlueprint, FGuid BindingId, const TArray<FName>& ArgumentPath, const UFunction* Function, bool bSourceToDestination) const
{
	UMVVMBlueprintView* View = WidgetBlueprint ? GetView(WidgetBlueprint) : nullptr;
	FMVVMBlueprintViewBinding* Binding = View ? View->GetBinding(BindingId) : nullptr;
	if (Binding == nullptr)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("SetConversionFunctionForConversionFunctionArgument: No binding with id '%s' in the view."), *BindingId.ToString()));
		return;
	}

	UMVVMBlueprintViewConversionFunction* ConversionFunction = Binding->Conversion.GetConversionFunction(bSourceToDestination);
	if (ConversionFunction == nullptr)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetConversionFunctionForConversionFunctionArgument: The binding has no conversion function in that direction."));
		return;
	}
	if (ConversionFunction->IsUbergraphPage())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetConversionFunctionForConversionFunctionArgument: Async conversion functions can't take nested conversion functions."));
		return;
	}

	if (Function == nullptr || !UMVVMBlueprintViewConversionFunction::IsValidConversionFunction(WidgetBlueprint, Function))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("SetConversionFunctionForConversionFunctionArgument: '%s' is not a valid conversion function."), Function ? *Function->GetName() : TEXT("None")));
		return;
	}

	const FMVVMBlueprintPinId ParameterId(ArgumentPath);
	const FString ArgumentName = ParameterId.ToString();
	const int32 MaxChainLength = GetDefault<UMVVMDeveloperProjectSettings>()->MaxConversionFunctionChainLength;
	if (ArgumentPath.Num() >= MaxChainLength)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("SetConversionFunctionForConversionFunctionArgument: Pin '%s' would chain %d conversion functions; the project allows %d."), *ArgumentName, ArgumentPath.Num() + 1, MaxChainLength));
		return;
	}
	const UEdGraphPin* ArgumentPin = !ArgumentPath.IsEmpty() ? GetConversionFunctionArgumentPin(WidgetBlueprint, *Binding, ParameterId, bSourceToDestination) : nullptr;
	if (ArgumentPin == nullptr || ArgumentPin->bOrphanedPin || !UE::MVVM::ConversionFunctionHelper::IsInputPin(ArgumentPin))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("SetConversionFunctionForConversionFunctionArgument: The conversion function has no input pin '%s'."), *ArgumentName));
		return;
	}

	const FMVVMBlueprintPin* ExistingPin = ConversionFunction->GetPins().FindByPredicate([&ParameterId](const FMVVMBlueprintPin& Pin) { return Pin.GetId() == ParameterId; });
	if (ExistingPin && ExistingPin->UsedConversionFunctionAsValue() && ExistingPin->GetStatus() != EMVVMBlueprintPinStatus::Orphaned
		&& ExistingPin->GetConversionFunction().GetFunction(WidgetBlueprint) == Function)
	{
		return;
	}

	const bool bOwnsTransaction = GUndo == nullptr;
	FScopedTransaction Transaction(FText::Format(LOCTEXT("SetConversionFunctionParameterConversion", "Changed conversion function parameter {0} to a conversion function"), FText::FromName(ArgumentPath.Last())));

	// Edit notifications dirty the asset, so they only follow a pick that connected; the conversion function records its own undo.
	if (!ConversionFunction->SetGraphPinConversionFunction(WidgetBlueprint, ParameterId, FMVVMBlueprintFunctionReference(WidgetBlueprint, Function)))
	{
		// The pin was restored, so leave no empty undo entry. Cancelling a nested transaction would cancel the outer one.
		if (bOwnsTransaction)
		{
			Transaction.Cancel();
		}
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("SetConversionFunctionForConversionFunctionArgument: The return value of '%s' can't connect to pin '%s'."), *Function->GetName(), *ArgumentName));
		return;
	}

	FName NAME_Conversion = GET_MEMBER_NAME_CHECKED(FMVVMBlueprintViewBinding, Conversion);
	UE::MVVM::Private::OnBindingPreEditChange(View, NAME_Conversion);
	FBlueprintEditorUtils::MarkBlueprintAsModified(WidgetBlueprint);
	UE::MVVM::Private::OnBindingPostEditChange(View, NAME_Conversion);
}

bool UMVVMEditorSubsystem::TryAutoConvertBinding(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, FName ConversionName)
{
	const FMVVMBlueprintPropertyPath SourcePath = Binding.SourcePath;
	const FMVVMBlueprintPropertyPath DestinationPath = Binding.DestinationPath;

	if (!SourcePath.IsValid() || !DestinationPath.IsValid())
	{
		return false;
	}

	const FProperty* SourceProperty = nullptr;
	const FProperty* DestinationProperty = nullptr;

	const TArray<UE::MVVM::FMVVMConstFieldVariant> SourceFields = SourcePath.GetCompleteFields(WidgetBlueprint);
	if (SourceFields.Num() > 0 && SourceFields.Last().IsProperty())
	{
		SourceProperty = SourceFields.Last().GetProperty();
	}

	const TArray<UE::MVVM::FMVVMConstFieldVariant> DestinationFields = DestinationPath.GetCompleteFields(WidgetBlueprint);
	if (DestinationFields.Num() > 0 && DestinationFields.Last().IsProperty())
	{
		DestinationProperty = DestinationFields.Last().GetProperty();
	}

	if (SourceProperty == nullptr || DestinationProperty == nullptr)
	{
		// One binding is null, can not convert
		return false;
	}

	if (ConversionName.IsNone() && UE::MVVM::BindingHelper::ArePropertiesCompatible(SourceProperty, DestinationProperty))
	{
		// if properties are compatible and no conversion was explicitly requested, no work to do
		return false;
	}

	UE::MVVM::FConversionFunctionValue SourceConversionFunction;
	FMVVMBlueprintPinId SourceArgumentPin;

	const TArray<UE::MVVM::FConversionFunctionValue> ConversionFunctions = GetConversionFunctions(WidgetBlueprint, SourceProperty, DestinationProperty);
	if (!ConversionName.IsNone())
	{
		for (const UE::MVVM::FConversionFunctionValue& ConversionFunction : ConversionFunctions)
		{
			if (ConversionName == ConversionFunction.GetFName())
			{
				const TArray<FMVVMBlueprintPinId> ArgumentPins = GetConversionFunctionPins(WidgetBlueprint, ConversionFunction, SourceProperty);
				if (!ArgumentPins.IsEmpty())
				{
					SourceArgumentPin = ArgumentPins[0];
					SourceConversionFunction = ConversionFunction;
				}
				break;
			}
		}
	}
	else
	{
		// Only a function whose one input without a default takes the source, or a node with one input that takes it: the
		// other inputs of a function like TextFromStringTable or Multiply_IntFloat would be left empty. The candidates come
		// in no particular order, so prefer a function to a node, then the Conv_ type conversions (Conv_DoubleToText over
		// AsCurrency_Float for a float), then an input of the source's own type (an input can take the source through a
		// narrowing implicit conversion, an int as a byte), then a result of the destination's own type (Conv_StringToInt64
		// over Conv_StringToInt for an int64), then the lowest name, then the lowest owner path (the same name in two
		// libraries).
		struct FCandidate
		{
			FName Name;
			const UObject* Owner = nullptr;
			bool bIsFunction = false;
			bool bIsConv = false;
			bool bIsSameType = false;
			bool bIsSameReturnType = false;
		};
		auto IsPreferred = [](const FCandidate& Candidate, const FCandidate& Other)
		{
			if (Candidate.bIsFunction != Other.bIsFunction)
			{
				return Candidate.bIsFunction;
			}
			if (Candidate.bIsConv != Other.bIsConv)
			{
				return Candidate.bIsConv;
			}
			if (Candidate.bIsSameType != Other.bIsSameType)
			{
				return Candidate.bIsSameType;
			}
			if (Candidate.bIsSameReturnType != Other.bIsSameReturnType)
			{
				return Candidate.bIsSameReturnType;
			}
			if (Candidate.Name != Other.Name)
			{
				return Candidate.Name.LexicalLess(Other.Name);
			}
			return Candidate.Owner->GetPathName() < Other.Owner->GetPathName();
		};

		FCandidate SourceCandidate;
		for (const UE::MVVM::FConversionFunctionValue& ConversionFunction : ConversionFunctions)
		{
			FCandidate Candidate;
			FMVVMBlueprintPinId ArgumentPin;
			if (ConversionFunction.IsFunction())
			{
				const UFunction* Function = ConversionFunction.GetFunction();
				TValueOrError<TArray<const FProperty*>, FText> ArgumentsResult = UE::MVVM::BindingHelper::TryGetArgumentsForConversionFunction(Function);
				if (ArgumentsResult.HasError())
				{
					continue;
				}

				const FProperty* RequiredArgument = nullptr;
				int32 NumRequiredArguments = 0;
				for (const FProperty* Argument : ArgumentsResult.GetValue())
				{
					// An unconnected enum pin takes the enum's first value (Conv_DoubleToText's RoundingMode), unless it is what takes the source.
					const FByteProperty* ByteArgument = CastField<FByteProperty>(Argument);
					const bool bIsEnum = Argument->IsA<FEnumProperty>() || (ByteArgument && ByteArgument->Enum);
					FString DefaultValue;
					if ((!bIsEnum || Argument->SameType(SourceProperty)) && !UEdGraphSchema_K2::FindFunctionParameterDefaultValue(Function, Argument, DefaultValue))
					{
						RequiredArgument = Argument;
						++NumRequiredArguments;
					}
				}
				if (NumRequiredArguments != 1 || !UE::MVVM::BindingHelper::ArePropertiesCompatible(SourceProperty, RequiredArgument))
				{
					continue;
				}

				ArgumentPin = FMVVMBlueprintPinId(TArray<FName>{ RequiredArgument->GetFName() });
				Candidate.Owner = Function->GetOuterUClass();
				Candidate.bIsFunction = true;
				Candidate.bIsSameType = RequiredArgument->SameType(SourceProperty);
				const FProperty* ReturnProperty = Function->GetReturnProperty();
				Candidate.bIsSameReturnType = ReturnProperty && ReturnProperty->SameType(DestinationProperty);
			}
			else
			{
				// A node's pins carry no defaults to tell its optional inputs apart.
				const TArray<FMVVMBlueprintPinId> ArgumentPins = GetConversionFunctionPins(WidgetBlueprint, ConversionFunction, SourceProperty);
				if (ArgumentPins.Num() != 1)
				{
					continue;
				}
				ArgumentPin = ArgumentPins[0];
				Candidate.Owner = ConversionFunction.GetNode().Get();
			}

			Candidate.Name = ConversionFunction.GetFName();
			Candidate.bIsConv = FNameBuilder(Candidate.Name).ToView().StartsWith(TEXT("Conv_"));
			if (!SourceConversionFunction.IsValid() || IsPreferred(Candidate, SourceCandidate))
			{
				SourceConversionFunction = ConversionFunction;
				SourceArgumentPin = MoveTemp(ArgumentPin);
				SourceCandidate = Candidate;
			}
		}
	}

	if (!SourceConversionFunction.IsValid())
	{
		// No usable conversion function found; leave the binding untouched.
		return false;
	}

	// Bind conversion function argument to the source path
	FMVVMBlueprintFunctionReference FunctionReference = SourceConversionFunction.IsFunction()
		? FMVVMBlueprintFunctionReference(WidgetBlueprint, SourceConversionFunction.GetFunction())
		: FMVVMBlueprintFunctionReference(SourceConversionFunction.GetNode());

	SetSourceToDestinationConversionFunction(WidgetBlueprint, Binding, FunctionReference);

	// SetSourceToDestinationConversionFunction validates the function against the destination path again and silently
	// assigns nothing if it is rejected, so check what was actually assigned.
	const UMVVMBlueprintViewConversionFunction* AssignedConversionFunction = Binding.Conversion.GetConversionFunction(true);
	if (AssignedConversionFunction == nullptr || AssignedConversionFunction->GetConversionFunction() != FunctionReference)
	{
		return false;
	}

	SetPathForConversionFunctionArgument(WidgetBlueprint, Binding, SourceArgumentPin, SourcePath, true);
	return true;
}

namespace Private
{
	UEdGraphPin* GetGraphPin(const UMVVMEditorSubsystem* Subsystem, const UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintViewBinding& ViewBinding, const FMVVMBlueprintPinId& ParameterId, bool bSourceToDestination)
	{
		if (WidgetBlueprint == nullptr)
		{
			return nullptr;
		}
		return Subsystem->GetConversionFunctionArgumentPin(WidgetBlueprint, ViewBinding, ParameterId, bSourceToDestination);
	}

	UEdGraphPin* GetGraphPin(const UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* ViewEvent,  const FMVVMBlueprintPinId& ParameterId)
	{
		if (WidgetBlueprint == nullptr || ViewEvent == nullptr)
		{
			return nullptr;
		}

		return ViewEvent->GetOrCreateGraphPin(ParameterId);
	}

	void DoAction(const UMVVMEditorSubsystem* Subsystem, UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* ViewEvent, FMVVMBlueprintViewBinding* Binding,  const FMVVMBlueprintPinId& ParameterId, bool bSourceToDestination
		, FText TransactionName
		, TFunctionRef<bool(const UEdGraphSchema_K2*, UEdGraphPin*)> Test, TFunctionRef<void(const UEdGraphSchema_K2*, UEdGraphPin*)> Action)
	{
		UEdGraphPin* GraphPin;
		if (ViewEvent)
		{
			GraphPin = Private::GetGraphPin(WidgetBlueprint, ViewEvent, ParameterId);
		}
		else if (Binding)
		{
			GraphPin = Private::GetGraphPin(Subsystem, WidgetBlueprint, *Binding, ParameterId, bSourceToDestination);
		}
		else
		{
			return;
		}

		const UEdGraphSchema_K2* K2Schema = GetDefault<UEdGraphSchema_K2>();
		if (!Test(K2Schema, GraphPin))
		{
			return;
		}

		FScopedTransaction Transaction(TransactionName);
		if (ViewEvent)
		{
			FName NAME_SavedPin = "SavedPins";
			UE::MVVM::Private::OnEventPreEditChange(ViewEvent, NAME_SavedPin);
			Action(K2Schema, GraphPin);
			ViewEvent->SavePinValues();
			UE::MVVM::Private::OnEventPostEditChange(ViewEvent, NAME_SavedPin);
		}
		else if (Binding)
		{
			FName NAME_Conversion = GET_MEMBER_NAME_CHECKED(FMVVMBlueprintViewBinding, Conversion);
			UMVVMBlueprintView* View = Subsystem->GetView(WidgetBlueprint);
			UMVVMBlueprintViewConversionFunction* ConversionFunction = Binding->Conversion.GetConversionFunction(bSourceToDestination);
			check(View);
			check(ConversionFunction);

			UE::MVVM::Private::OnBindingPreEditChange(View, NAME_Conversion);
			Action(K2Schema, GraphPin);
			ConversionFunction->SavePinValues(WidgetBlueprint);
			UE::MVVM::Private::OnBindingPostEditChange(View, NAME_Conversion);
		}
	}

	void SplitPin(const UMVVMEditorSubsystem* Subsystem, UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* ViewEvent, FMVVMBlueprintViewBinding* Binding,  const FMVVMBlueprintPinId& ParameterId, bool bSourceToDestination)
	{
		DoAction(Subsystem, WidgetBlueprint, ViewEvent, Binding, ParameterId, bSourceToDestination, LOCTEXT("BreakPin", "Split Struct Pin")
			, [](const UEdGraphSchema_K2* K2Schema, UEdGraphPin* GraphPin)->bool
			{
				return GraphPin != nullptr && K2Schema->CanSplitStructPin(*GraphPin);
			}
			, [](const UEdGraphSchema_K2* K2Schema, UEdGraphPin* GraphPin)
			{
				K2Schema->SplitPin(GraphPin);
			});
	}

	bool CanSplitPin(UEdGraphPin* GraphPin)
	{
		const UEdGraphSchema_K2* K2Schema = GetDefault<UEdGraphSchema_K2>();
		return GraphPin ? K2Schema->CanSplitStructPin(*GraphPin) && !GraphPin->bOrphanedPin : false;
	}
	
	void RecombinePin(const UMVVMEditorSubsystem* Subsystem, UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* ViewEvent, FMVVMBlueprintViewBinding* Binding,  const FMVVMBlueprintPinId& ParameterId, bool bSourceToDestination)
	{
		DoAction(Subsystem, WidgetBlueprint, ViewEvent, Binding, ParameterId, bSourceToDestination, LOCTEXT("BreakPin", "Split Struct Pin")
			, [](const UEdGraphSchema_K2* K2Schema, UEdGraphPin* GraphPin)->bool
			{
				return GraphPin != nullptr && K2Schema->CanRecombineStructPin(*GraphPin);
			}
			, [](const UEdGraphSchema_K2* K2Schema, UEdGraphPin* GraphPin)
			{
				K2Schema->RecombinePin(GraphPin);
			});
	}

	bool CanRecombinePin(UEdGraphPin* GraphPin)
	{
		const UEdGraphSchema_K2* K2Schema = GetDefault<UEdGraphSchema_K2>();
		return GraphPin ? K2Schema->CanRecombineStructPin(*GraphPin) && !GraphPin->bOrphanedPin : false;
	}
	
	void ResetPinToDefaultValue(const UMVVMEditorSubsystem* Subsystem, UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* ViewEvent, FMVVMBlueprintViewBinding* Binding,  const FMVVMBlueprintPinId& ParameterId, bool bSourceToDestination)
	{
		DoAction(Subsystem, WidgetBlueprint, ViewEvent, Binding, ParameterId, bSourceToDestination, LOCTEXT("BreakPin", "Split Struct Pin")
			, [](const UEdGraphSchema_K2* K2Schema, UEdGraphPin* GraphPin)->bool
			{
				return GraphPin != nullptr && !K2Schema->DoesDefaultValueMatchAutogenerated(*GraphPin);
			}
			, [](const UEdGraphSchema_K2* K2Schema, UEdGraphPin* GraphPin)
			{
				K2Schema->ResetPinToAutogeneratedDefaultValue(GraphPin);
			});
	}

	bool CanResetPinToDefaultValue(UEdGraphPin* GraphPin)
	{
		const UEdGraphSchema_K2* K2Schema = GetDefault<UEdGraphSchema_K2>();
		return GraphPin ? !K2Schema->DoesDefaultValueMatchAutogenerated(*GraphPin) && !GraphPin->bOrphanedPin : false;
	}

	void ResetOrphanedPin(const UMVVMEditorSubsystem* Subsystem, UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* ViewEvent, FMVVMBlueprintViewBinding* Binding,  const FMVVMBlueprintPinId& ParameterId, bool bSourceToDestination)
	{
		DoAction(Subsystem, WidgetBlueprint, ViewEvent, Binding, ParameterId, bSourceToDestination, LOCTEXT("BreakPin", "Split Struct Pin")
			, [](const UEdGraphSchema_K2* K2Schema, UEdGraphPin* GraphPin)->bool
			{
				return GraphPin == nullptr || GraphPin->bOrphanedPin;
			}
			, [](const UEdGraphSchema_K2* K2Schema, UEdGraphPin* GraphPin)
				{
					if (GraphPin)
					{
						K2Schema->ResetPinToAutogeneratedDefaultValue(GraphPin);
					}
				});
	}
	
	bool CanResetOrphanedPin(UEdGraphPin* GraphPin)
	{
		return GraphPin ? GraphPin->bOrphanedPin : true;
	}
} //namespace

void UMVVMEditorSubsystem::SplitPin(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, const FMVVMBlueprintPinId& ParameterId, bool bSourceToDestination) const
{
	Private::SplitPin(this, WidgetBlueprint, nullptr, &Binding, ParameterId, bSourceToDestination);
}

bool UMVVMEditorSubsystem::CanSplitPin(const UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintViewBinding& Binding, const FMVVMBlueprintPinId& ParameterId, bool bSourceToDestination) const
{
	UEdGraphPin* GraphPin = Private::GetGraphPin(this, WidgetBlueprint, Binding, ParameterId, bSourceToDestination);
	return Private::CanSplitPin(GraphPin);
}

void UMVVMEditorSubsystem::SplitPin(UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* ViewEvent, const FMVVMBlueprintPinId& ParameterId) const
{
	Private::SplitPin(this, WidgetBlueprint, ViewEvent, nullptr, ParameterId, true);
}

bool UMVVMEditorSubsystem::CanSplitPin(const UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* Event, const FMVVMBlueprintPinId& ParameterId) const
{
	UEdGraphPin* GraphPin = Private::GetGraphPin(WidgetBlueprint, Event, ParameterId);
	return Private::CanSplitPin(GraphPin);
}

void UMVVMEditorSubsystem::RecombinePin(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, const FMVVMBlueprintPinId& ParameterId, bool bSourceToDestination) const
{
	Private::RecombinePin(this, WidgetBlueprint, nullptr, &Binding, ParameterId, bSourceToDestination);
}

bool UMVVMEditorSubsystem::CanRecombinePin(const UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintViewBinding& Binding, const FMVVMBlueprintPinId& ParameterId, bool bSourceToDestination) const
{
	UEdGraphPin* GraphPin = Private::GetGraphPin(this, WidgetBlueprint, Binding, ParameterId, bSourceToDestination);
	return Private::CanRecombinePin(GraphPin);
}

void UMVVMEditorSubsystem::RecombinePin(UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* ViewEvent, const FMVVMBlueprintPinId& ParameterId) const
{
	Private::RecombinePin(this, WidgetBlueprint, ViewEvent, nullptr, ParameterId, true);
}

bool UMVVMEditorSubsystem::CanRecombinePin(const UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* Event, const FMVVMBlueprintPinId& ParameterId) const
{
	UEdGraphPin* GraphPin = Private::GetGraphPin(WidgetBlueprint, Event, ParameterId);
	return Private::CanRecombinePin(GraphPin);
}

void UMVVMEditorSubsystem::ResetPinToDefaultValue(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, const FMVVMBlueprintPinId& ParameterId, bool bSourceToDestination) const
{
	Private::ResetPinToDefaultValue(this, WidgetBlueprint, nullptr, &Binding, ParameterId, bSourceToDestination);
}

bool UMVVMEditorSubsystem::CanResetPinToDefaultValue(const UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintViewBinding& Binding, const FMVVMBlueprintPinId& ParameterId, bool bSourceToDestination) const
{
	UEdGraphPin* GraphPin = Private::GetGraphPin(this, WidgetBlueprint, Binding, ParameterId, bSourceToDestination);
	return Private::CanResetPinToDefaultValue(GraphPin);
}

void UMVVMEditorSubsystem::ResetPinToDefaultValue(UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* ViewEvent, const FMVVMBlueprintPinId& ParameterId) const
{
	Private::ResetPinToDefaultValue(this, WidgetBlueprint, ViewEvent, nullptr, ParameterId, true);
}

bool UMVVMEditorSubsystem::CanResetPinToDefaultValue(const UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* Event, const FMVVMBlueprintPinId& ParameterId) const
{
	UEdGraphPin* GraphPin = Private::GetGraphPin(WidgetBlueprint, Event, ParameterId);
	return Private::CanResetPinToDefaultValue(GraphPin);
}

void UMVVMEditorSubsystem::ResetOrphanedPin(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, const FMVVMBlueprintPinId& ParameterId, bool bSourceToDestination) const
{
	Private::ResetOrphanedPin(this, WidgetBlueprint, nullptr, &Binding, ParameterId, bSourceToDestination);
}

bool UMVVMEditorSubsystem::CanResetOrphanedPin(const UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintViewBinding& Binding, const FMVVMBlueprintPinId& ParameterId, bool bSourceToDestination) const
{
	UEdGraphPin* GraphPin = Private::GetGraphPin(this, WidgetBlueprint, Binding, ParameterId, bSourceToDestination);
	return Private::CanResetOrphanedPin(GraphPin);
}

void UMVVMEditorSubsystem::ResetOrphanedPin(UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* ViewEvent, const FMVVMBlueprintPinId& ParameterId) const
{
	Private::ResetOrphanedPin(this, WidgetBlueprint, ViewEvent, nullptr, ParameterId, true);
}

bool UMVVMEditorSubsystem::CanResetOrphanedPin(const UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* Event, const FMVVMBlueprintPinId& ParameterId) const
{
	UEdGraphPin* GraphPin = Private::GetGraphPin(WidgetBlueprint, Event, ParameterId);
	return Private::CanResetOrphanedPin(GraphPin);
}

bool UMVVMEditorSubsystem::SetConversionFunctionArgumentLiteral(UWidgetBlueprint* WidgetBlueprint, FGuid BindingId, const FString& PinName, const FString& Value, bool bSourceToDestination, FText& OutError) const
{
	UMVVMBlueprintView* View = GetView(WidgetBlueprint);
	FMVVMBlueprintViewBinding* Binding = View ? View->GetBinding(BindingId) : nullptr;
	if (Binding == nullptr)
	{
		OutError = FText::Format(LOCTEXT("ConversionArgumentUnknownBinding", "No binding with id '{0}' in the view."), FText::FromString(BindingId.ToString()));
		return false;
	}

	const UMVVMBlueprintViewConversionFunction* ConversionFunction = Binding->Conversion.GetConversionFunction(bSourceToDestination);
	if (ConversionFunction == nullptr || ConversionFunction->GetConversionFunction().GetType() != EMVVMBlueprintFunctionReferenceType::Function)
	{
		OutError = LOCTEXT("ConversionArgumentNoFunctionConversion", "The binding has no function conversion in that direction. Arguments of node-based conversions cannot be set.");
		return false;
	}

	const FName Name(*PinName);
	const FMVVMBlueprintPinId PinId(MakeArrayView(&Name, 1));
	UEdGraphPin* Pin = GetConversionFunctionArgumentPin(WidgetBlueprint, *Binding, PinId, bSourceToDestination);
	if (Pin == nullptr || Pin->bOrphanedPin || !UE::MVVM::ConversionFunctionHelper::IsInputPin(Pin))
	{
		OutError = FText::Format(LOCTEXT("ConversionArgumentUnknownPin", "The conversion function has no input pin '{0}'."), FText::FromString(PinName));
		return false;
	}

	if (Pin->LinkedTo.Num() > 0)
	{
		OutError = FText::Format(LOCTEXT("ConversionArgumentPinBoundToPath", "Pin '{0}' is bound to a property path. Clear the path before setting a literal value."), FText::FromString(PinName));
		return false;
	}

	const FName Category = Pin->PinType.PinCategory;
	const bool bSupportedType = !Pin->PinType.IsContainer()
		&& (Category == UEdGraphSchema_K2::PC_Boolean
			|| Category == UEdGraphSchema_K2::PC_Int
			|| Category == UEdGraphSchema_K2::PC_Int64
			|| Category == UEdGraphSchema_K2::PC_Real
			|| Category == UEdGraphSchema_K2::PC_Name
			|| Category == UEdGraphSchema_K2::PC_String);
	if (!bSupportedType)
	{
		OutError = FText::Format(LOCTEXT("ConversionArgumentUnsupportedPinType", "Pin '{0}' has type '{1}'. Only bool, int, int64, float, name and string pins can be set to a literal."), FText::FromString(PinName), UEdGraphSchema_K2::TypeToText(Pin->PinType));
		return false;
	}

	const UEdGraphSchema_K2* K2Schema = GetDefault<UEdGraphSchema_K2>();
	FString UseDefaultValue;
	TObjectPtr<UObject> UseDefaultObject = nullptr;
	FText UseDefaultText;
	const bool bPreserveTextIdentity = false;
	K2Schema->GetPinDefaultValuesFromString(Pin->PinType, Pin->GetOwningNodeUnchecked(), Value, UseDefaultValue, UseDefaultObject, UseDefaultText, bPreserveTextIdentity);
	const FString SchemaError = K2Schema->IsPinDefaultValid(Pin, UseDefaultValue, UseDefaultObject, UseDefaultText);
	if (!SchemaError.IsEmpty())
	{
		OutError = FText::Format(LOCTEXT("ConversionArgumentInvalidValue", "'{0}' is not a valid value for pin '{1}': {2}"), FText::FromString(Value), FText::FromString(PinName), FText::FromString(SchemaError));
		return false;
	}

	// An empty value resets the pin: FMVVMBlueprintPin::CopyTo skips an empty saved value, so the autogenerated default is what a rebuild would give anyway.
	const FText TransactionName = FText::Format(LOCTEXT("SetConversionFunctionArgumentLiteral", "Set conversion function argument {0}"), FText::FromString(PinName));
	Private::DoAction(this, WidgetBlueprint, nullptr, Binding, PinId, bSourceToDestination, TransactionName
		, [&Value](const UEdGraphSchema_K2* K2Schema, UEdGraphPin* GraphPin)->bool
		{
			return GraphPin != nullptr
				&& (Value.IsEmpty() ? !K2Schema->DoesDefaultValueMatchAutogenerated(*GraphPin) : !GraphPin->DefaultValue.Equals(Value, ESearchCase::CaseSensitive));
		}
		, [WidgetBlueprint, Binding, bSourceToDestination, &Value](const UEdGraphSchema_K2* K2Schema, UEdGraphPin* GraphPin)
		{
			// The conversion function is not transactional by default; without that, undo would not restore its SavedPins.
			UMVVMBlueprintViewConversionFunction* EditedConversionFunction = Binding->Conversion.GetConversionFunction(bSourceToDestination);
			EditedConversionFunction->SetFlags(RF_Transactional);
			EditedConversionFunction->Modify();
			GraphPin->Modify();
			if (Value.IsEmpty())
			{
				K2Schema->ResetPinToAutogeneratedDefaultValue(GraphPin);
			}
			else
			{
				const bool bMarkAsModified = false;
				K2Schema->TrySetDefaultValue(*GraphPin, Value, bMarkAsModified);
			}
			FBlueprintEditorUtils::MarkBlueprintAsModified(WidgetBlueprint);
		});

	return true;
}

bool UMVVMEditorSubsystem::SetEventArgumentLiteral(UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* Event, const FString& PinName, const FString& Value, FText& OutError) const
{
	const UMVVMBlueprintView* View = GetView(WidgetBlueprint);
	if (View == nullptr || Event == nullptr || !View->GetEvents().Contains(Event))
	{
		OutError = LOCTEXT("EventArgumentUnknownEvent", "The event is not in the view.");
		return false;
	}

	const FName Name(*PinName);
	const FMVVMBlueprintPinId PinId(MakeArrayView(&Name, 1));
	UEdGraphPin* Pin = Event->GetOrCreateGraphPin(PinId);
	if (Pin == nullptr || Pin->bOrphanedPin || !UE::MVVM::ConversionFunctionHelper::IsInputPin(Pin))
	{
		OutError = FText::Format(LOCTEXT("EventArgumentUnknownPin", "The event has no input pin '{0}'."), FText::FromString(PinName));
		return false;
	}

	if (Pin->LinkedTo.Num() > 0)
	{
		OutError = FText::Format(LOCTEXT("EventArgumentPinBoundToPath", "Pin '{0}' is bound to a property path. Clear the path before setting a literal value."), FText::FromString(PinName));
		return false;
	}

	const FName Category = Pin->PinType.PinCategory;
	const bool bSupportedType = !Pin->PinType.IsContainer()
		&& (Category == UEdGraphSchema_K2::PC_Boolean
			|| Category == UEdGraphSchema_K2::PC_Int
			|| Category == UEdGraphSchema_K2::PC_Int64
			|| Category == UEdGraphSchema_K2::PC_Real
			|| Category == UEdGraphSchema_K2::PC_Name
			|| Category == UEdGraphSchema_K2::PC_String);
	if (!bSupportedType)
	{
		OutError = FText::Format(LOCTEXT("EventArgumentUnsupportedPinType", "Pin '{0}' has type '{1}'. Only bool, int, int64, float, name and string pins can be set to a literal."), FText::FromString(PinName), UEdGraphSchema_K2::TypeToText(Pin->PinType));
		return false;
	}

	const UEdGraphSchema_K2* K2Schema = GetDefault<UEdGraphSchema_K2>();
	FString UseDefaultValue;
	TObjectPtr<UObject> UseDefaultObject = nullptr;
	FText UseDefaultText;
	const bool bPreserveTextIdentity = false;
	K2Schema->GetPinDefaultValuesFromString(Pin->PinType, Pin->GetOwningNodeUnchecked(), Value, UseDefaultValue, UseDefaultObject, UseDefaultText, bPreserveTextIdentity);
	const FString SchemaError = K2Schema->IsPinDefaultValid(Pin, UseDefaultValue, UseDefaultObject, UseDefaultText);
	if (!SchemaError.IsEmpty())
	{
		OutError = FText::Format(LOCTEXT("EventArgumentInvalidValue", "'{0}' is not a valid value for pin '{1}': {2}"), FText::FromString(Value), FText::FromString(PinName), FText::FromString(SchemaError));
		return false;
	}

	// An empty value resets the pin: FMVVMBlueprintPin::CopyTo skips an empty saved value, so the autogenerated default is what a rebuild would give anyway.
	const FText TransactionName = FText::Format(LOCTEXT("SetEventArgumentLiteral", "Set event argument {0}"), FText::FromString(PinName));
	Private::DoAction(this, WidgetBlueprint, Event, nullptr, PinId, true, TransactionName
		, [&Value](const UEdGraphSchema_K2* K2Schema, UEdGraphPin* GraphPin)->bool
		{
			return GraphPin != nullptr
				&& (Value.IsEmpty() ? !K2Schema->DoesDefaultValueMatchAutogenerated(*GraphPin) : !GraphPin->DefaultValue.Equals(Value, ESearchCase::CaseSensitive));
		}
		, [WidgetBlueprint, Event, &Value](const UEdGraphSchema_K2* K2Schema, UEdGraphPin* GraphPin)
		{
			// The event may not be transactional; without that, undo would not restore its SavedPins.
			Event->SetFlags(RF_Transactional);
			Event->Modify();
			GraphPin->Modify();
			if (Value.IsEmpty())
			{
				K2Schema->ResetPinToAutogeneratedDefaultValue(GraphPin);
			}
			else
			{
				const bool bMarkAsModified = false;
				K2Schema->TrySetDefaultValue(*GraphPin, Value, bMarkAsModified);
			}
			FBlueprintEditorUtils::MarkBlueprintAsModified(WidgetBlueprint);
		});

	return true;
}

TArray<UE::MVVM::FBindingSource> UMVVMEditorSubsystem::GetBindableWidgets(const UWidgetBlueprint* WidgetBlueprint) const
{
	TArray<UE::MVVM::FBindingSource> Sources;

	const UWidgetTree* WidgetTree = WidgetBlueprint->WidgetTree;
	if (WidgetTree == nullptr)
	{
		return Sources;
	}

	TArray<UWidget*> AllWidgets;
	WidgetTree->GetAllWidgets(AllWidgets);

	Sources.Reserve(AllWidgets.Num() + 1);

	// Add current widget as a possible binding source
	if (UClass* BPClass = WidgetBlueprint->GeneratedClass)
	{
		TArray<FMVVMAvailableBinding> Bindings = UMVVMSubsystem::GetAvailableBindings(BPClass, WidgetBlueprint->GeneratedClass);
		if (Bindings.Num() > 0)
		{
			// at least one valid property, add it to our list
			Sources.Add(UE::MVVM::FBindingSource::CreateForBlueprint(WidgetBlueprint));
		}
	}

	for (const UWidget* Widget : AllWidgets)
	{
		TArray<FMVVMAvailableBinding> Bindings = UMVVMSubsystem::GetAvailableBindings(Widget->GetClass(), WidgetBlueprint->GeneratedClass);
		if (Bindings.Num() > 0)
		{
			// at least one valid property, add it to our list
			Sources.Add(UE::MVVM::FBindingSource::CreateForWidget(WidgetBlueprint, Widget));
		}
	}

	return Sources;
}

TArray<UE::MVVM::FBindingSource> UMVVMEditorSubsystem::GetAllViewModels(const UWidgetBlueprint* WidgetBlueprint) const
{
	TArray<UE::MVVM::FBindingSource> Sources;

	if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
	{
		const TArrayView<const FMVVMBlueprintViewModelContext> ViewModels = View->GetViewModels();
		Sources.Reserve(ViewModels.Num());

		for (const FMVVMBlueprintViewModelContext& ViewModelContext : ViewModels)
		{
			Sources.Add(UE::MVVM::FBindingSource::CreateForViewModel(WidgetBlueprint, ViewModelContext));
		}

		TArray<FMVVMBlueprintViewModelContext> InheritedViewModels = View->GetInheritedViewModels();
		for (const FMVVMBlueprintViewModelContext& ViewModelContext : InheritedViewModels)
		{
			Sources.Add(UE::MVVM::FBindingSource::CreateForViewModel(WidgetBlueprint, ViewModelContext));
		}
	}

	return Sources;
}

UMVVMBlueprintView* UMVVMEditorSubsystem::GetViewInHierarchy(const UWidgetBlueprint* WidgetBlueprint, FGuid ViewModelId) const
{
	if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
	{
		return View->GetOwnerViewInHierarchy(ViewModelId);
	}
	return nullptr;
}

TArray<FMVVMBlueprintViewModelContext> UMVVMEditorSubsystem::GetInheritedViewModels(const UWidgetBlueprint* WidgetBlueprint) const
{
	if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
	{
		return View->GetInheritedViewModels();
	}
	return TArray<FMVVMBlueprintViewModelContext>();
}

TArray<FMVVMAvailableBinding> UMVVMEditorSubsystem::GetChildViewModels(TSubclassOf<UObject> Class, TSubclassOf<UObject> Accessor)
{
	if (Class.Get() == nullptr)
	{
		return TArray<FMVVMAvailableBinding>();
	}

	TArray<FMVVMAvailableBinding> ViewModelAvailableBindingsList = UMVVMSubsystem::GetAvailableBindings(Class, Accessor);
	ViewModelAvailableBindingsList.RemoveAllSwap([Class](const FMVVMAvailableBinding& Value)
		{
			UE::MVVM::FMVVMFieldVariant Variant = UE::MVVM::BindingHelper::FindFieldByName(Class.Get(), Value.GetBindingName());
			const FProperty* Property = nullptr;
			if (Variant.IsProperty())
			{
				Property = Variant.GetProperty();
			}
			else if (Variant.IsFunction() && Variant.GetFunction())
			{
				Property = UE::MVVM::BindingHelper::GetReturnProperty(Variant.GetFunction());
			}

			if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Property))
			{
				return !ObjectProperty->PropertyClass->ImplementsInterface(UNotifyFieldValueChanged::StaticClass());
			}
			return true;
		});

	return ViewModelAvailableBindingsList;
}

FGuid UMVVMEditorSubsystem::GetFirstBindingThatUsesViewModel(const UWidgetBlueprint* WidgetBlueprint, FGuid ViewModelId) const
{
	if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
	{
		for (const FMVVMBlueprintViewBinding& Binding : View->GetBindings())
		{
			if (Binding.SourcePath.GetViewModelId() == ViewModelId)
			{
				return Binding.BindingId;
			}
			if (Binding.DestinationPath.GetViewModelId() == ViewModelId)
			{
				return Binding.BindingId;
			}

			auto TestConversionFunction = [&](bool bForward)
			{
				UMVVMBlueprintViewConversionFunction* ConversionFunction = Binding.Conversion.GetConversionFunction(true);
				if (ConversionFunction)
				{
					for (const FMVVMBlueprintPin& Pin : ConversionFunction->GetPins())
					{
						if (Pin.UsedPathAsValue() && Pin.GetPath().GetSource(WidgetBlueprint) == EMVVMBlueprintFieldPathSource::ViewModel)
						{
							if (Pin.GetPath().GetViewModelId() == ViewModelId)
							{
								return Binding.BindingId;
							}
						}
					}
				}
				return FGuid();
			};

			if (UE::MVVM::IsForwardBinding(Binding.BindingType))
			{
				FGuid Forward = TestConversionFunction(true);
				if (Forward.IsValid())
				{
					return Forward;
				}
			}

			if (UE::MVVM::IsBackwardBinding(Binding.BindingType))
			{
				FGuid Backward = TestConversionFunction(false);
				if (Backward.IsValid())
				{
					return Backward;
				}
			}
		}
	}
	return FGuid();
}

// ----- Designer-time binding preview --------------------------------------------------

bool UMVVMEditorSubsystem::IsBlueprintPreviewActive(const UWidgetBlueprint* WidgetBlueprint) const
{
	if (!GetDefault<UMVVMEditorUserSettings>()->bEnableDesignTimeViewModelPreview)
	{
		return false;
	}
	if (!WidgetBlueprint)
	{
		return false;
	}
	if (const bool* Found = PreviewActiveByBlueprint.Find(WidgetBlueprint))
	{
		return *Found;
	}
	return GetDefault<UMVVMDeveloperProjectSettings>()->bDesignerPreviewActiveByDefault;
}

void UMVVMEditorSubsystem::SetBlueprintPreviewActive(const UWidgetBlueprint* WidgetBlueprint, bool bActive)
{
	if (!GetDefault<UMVVMEditorUserSettings>()->bEnableDesignTimeViewModelPreview)
	{
		return;
	}
	if (!WidgetBlueprint)
	{
		return;
	}

	// Only an effective state change records a per-WBP override; a no-op call must not detach
	// the WBP from mid-session changes to the project-level default.
	const bool bWasActive = IsBlueprintPreviewActive(WidgetBlueprint);
	if (bWasActive == bActive)
	{
		return;
	}
	PreviewActiveByBlueprint.Add(WidgetBlueprint, bActive);

	if (UUserWidget* DesignTimeWidget = GetDesignTimePreviewWidget(WidgetBlueprint))
	{
		if (bActive)
		{
			// A WBP never compiled with a view returns false and the rows show "compile to preview".
			UE::MVVM::FMVVMDesignerPreview::EditorDriveCompiledView(WidgetBlueprint, DesignTimeWidget);
		}
		else
		{
			// Stop listening to the transient view-models before the rebuild, then restore the
			// authored canvas: setter-based writes can't be cleanly inverted, so rebuild the
			// preview from archetype. RefreshPreview synchronously destroys + recreates;
			// OnWidgetPreviewReady then re-fires the apply path, which the module handler gates
			// on IsBlueprintPreviewActive (now false).
			UE::MVVM::FMVVMDesignerPreview::EditorReleaseCompiledView(DesignTimeWidget);
			if (TSharedPtr<FWidgetBlueprintEditor> Editor = GetWidgetBlueprintEditor(WidgetBlueprint))
			{
				Editor->RefreshPreview();
			}
		}
	}

	OnBlueprintPreviewActiveChanged.Broadcast(WidgetBlueprint);
}

void UMVVMEditorSubsystem::NotifyDesignerPreviewUserSettingChanged()
{
	const bool bUserEnabled = GetDefault<UMVVMEditorUserSettings>()->bEnableDesignTimeViewModelPreview;
	for (const TPair<TWeakObjectPtr<const UWidgetBlueprint>, TWeakPtr<FWidgetBlueprintEditor>>& Pair : RegisteredBlueprintEditors)
	{
		const UWidgetBlueprint* WidgetBlueprint = Pair.Key.Get();
		if (!WidgetBlueprint)
		{
			continue;
		}

		// Only WBPs whose local toggle (or the project default) is on flip effective state with the
		// user setting; IsBlueprintPreviewActive can't answer this since it already folds in the gate.
		const bool* Found = PreviewActiveByBlueprint.Find(WidgetBlueprint);
		const bool bLocallyActive = Found ? *Found : GetDefault<UMVVMDeveloperProjectSettings>()->bDesignerPreviewActiveByDefault;
		if (!bLocallyActive)
		{
			continue;
		}

		if (bUserEnabled)
		{
			if (UUserWidget* DesignTimeWidget = GetDesignTimePreviewWidget(WidgetBlueprint))
			{
				UE::MVVM::FMVVMDesignerPreview::EditorDriveCompiledView(WidgetBlueprint, DesignTimeWidget);
			}
		}
		else
		{
			// Same clean-off path as SetBlueprintPreviewActive: stop the compiled view, then rebuild
			// the preview from archetype so no written values linger; the re-apply on
			// OnWidgetPreviewReady no-ops while gated off.
			UE::MVVM::FMVVMDesignerPreview::EditorReleaseCompiledView(GetDesignTimePreviewWidget(WidgetBlueprint));
			if (TSharedPtr<FWidgetBlueprintEditor> Editor = Pair.Value.Pin())
			{
				Editor->RefreshPreview();
			}
		}
		OnBlueprintPreviewActiveChanged.Broadcast(WidgetBlueprint);
	}

	// Reinstancing is ignored while the opt-in is off, so nothing cached may outlive it.
	if (!bUserEnabled)
	{
		InvalidatePreviewViewModels(nullptr);
	}
}

UObject* UMVVMEditorSubsystem::GetOrCreatePreviewViewModel(const UWidgetBlueprint* WidgetBlueprint, FGuid ViewModelGuid, UClass* ViewModelClass, UUserWidget* DesignTimeWidget)
{
	if (!WidgetBlueprint || !ViewModelGuid.IsValid() || !ViewModelClass || !DesignTimeWidget)
	{
		return nullptr;
	}
	if (ViewModelClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
	{
		return nullptr;
	}

	const FPreviewViewModelKey Key{ WidgetBlueprint, ViewModelGuid };
	if (TStrongObjectPtr<UObject>* Found = PreviewViewModelCache.Find(Key))
	{
		UObject* Cached = Found->Get();
		// Reparenting a view-model context keeps its guid but changes its class; a cached
		// instance of the old class is a miss, not a hit.
		if (Cached && Cached->GetClass() == ViewModelClass)
		{
			return Cached;
		}
		PreviewViewModelCache.Remove(Key);
	}

	// Outered to the subsystem, not the design-time widget: the instance must outlive preview
	// rebuilds (values persist across widget-property edits) and its lifetime is exactly this
	// cache's - a strong handle plus explicit invalidation on recompile and editor close.
	UObject* NewInstance = NewObject<UObject>(this, ViewModelClass, NAME_None, RF_Transient);
	if (NewInstance)
	{
		PreviewViewModelCache.Add(Key, TStrongObjectPtr<UObject>(NewInstance));
	}
	return NewInstance;
}

void UMVVMEditorSubsystem::InvalidatePreviewViewModels(const UWidgetBlueprint* WidgetBlueprint)
{
	if (WidgetBlueprint == nullptr)
	{
		PreviewViewModelCache.Reset();
	}
	else
	{
		for (TMap<FPreviewViewModelKey, TStrongObjectPtr<UObject>>::TIterator It(PreviewViewModelCache); It; ++It)
		{
			if (It.Key().WidgetBlueprint == WidgetBlueprint)
			{
				It.RemoveCurrent();
			}
		}
	}

	// The strong cache handles are the only intended owners of the transient view-models and the
	// per-WBP bookkeeping uses weak keys; sweep entries whose WBP is gone so long editor sessions
	// don't accumulate dead entries.
	for (TMap<FPreviewViewModelKey, TStrongObjectPtr<UObject>>::TIterator It(PreviewViewModelCache); It; ++It)
	{
		if (!It.Key().WidgetBlueprint.IsValid())
		{
			It.RemoveCurrent();
		}
	}
	for (TMap<TWeakObjectPtr<const UWidgetBlueprint>, bool>::TIterator It(PreviewActiveByBlueprint); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}
	for (TMap<TWeakObjectPtr<const UWidgetBlueprint>, TWeakObjectPtr<UUserWidget>>::TIterator It(DesignTimePreviewWidgets); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}
	for (TMap<TWeakObjectPtr<const UWidgetBlueprint>, TWeakPtr<FWidgetBlueprintEditor>>::TIterator It(RegisteredBlueprintEditors); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}
	for (TSet<TWeakObjectPtr<const UWidgetBlueprint>>::TIterator It(StalePreviewBlueprints); It; ++It)
	{
		if (!It->IsValid())
		{
			It.RemoveCurrent();
		}
	}
}

void UMVVMEditorSubsystem::SetDesignTimePreviewWidget(const UWidgetBlueprint* WidgetBlueprint, UUserWidget* DesignTimeWidget)
{
	if (!WidgetBlueprint)
	{
		return;
	}

	if (DesignTimeWidget)
	{
		DesignTimePreviewWidgets.Add(WidgetBlueprint, DesignTimeWidget);
	}
	else
	{
		DesignTimePreviewWidgets.Remove(WidgetBlueprint);
	}
}

UUserWidget* UMVVMEditorSubsystem::GetDesignTimePreviewWidget(const UWidgetBlueprint* WidgetBlueprint) const
{
	if (const TWeakObjectPtr<UUserWidget>* Found = DesignTimePreviewWidgets.Find(WidgetBlueprint))
	{
		return Found->Get();
	}
	return nullptr;
}

void UMVVMEditorSubsystem::SetWidgetBlueprintEditor(const UWidgetBlueprint* WidgetBlueprint, TSharedPtr<FWidgetBlueprintEditor> BlueprintEditor)
{
	if (!WidgetBlueprint)
	{
		return;
	}
	if (BlueprintEditor.IsValid())
	{
		RegisteredBlueprintEditors.Add(WidgetBlueprint, BlueprintEditor);
		BindPreviewStaleTracking(WidgetBlueprint);
	}
	else
	{
		UnbindPreviewStaleTracking(WidgetBlueprint);
		RegisteredBlueprintEditors.Remove(WidgetBlueprint);
	}
}

bool UMVVMEditorSubsystem::IsPreviewStale(const UWidgetBlueprint* WidgetBlueprint) const
{
	return WidgetBlueprint && StalePreviewBlueprints.Contains(WidgetBlueprint);
}

void UMVVMEditorSubsystem::RefreshActivePreviews()
{
	// Coalesce and defer to the next tick: this is called from OnObjectsReplaced, in the middle
	// of Blueprint reinstancing, when the object graph isn't safe to execute bindings against.
	if (bRefreshActivePreviewsPending || !GEditor)
	{
		return;
	}
	bRefreshActivePreviewsPending = true;

	GEditor->GetTimerManager()->SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		bRefreshActivePreviewsPending = false;
		// Enumerate every registered WBP editor, not the explicit-toggle map: a WBP whose preview
		// is active purely through the project default has no map entry but still needs re-driving.
		for (const TPair<TWeakObjectPtr<const UWidgetBlueprint>, TWeakPtr<FWidgetBlueprintEditor>>& Pair : RegisteredBlueprintEditors)
		{
			const UWidgetBlueprint* WidgetBlueprint = Pair.Key.Get();
			if (!WidgetBlueprint || !IsBlueprintPreviewActive(WidgetBlueprint))
			{
				continue;
			}
			if (UUserWidget* DesignTimeWidget = GetDesignTimePreviewWidget(WidgetBlueprint))
			{
				UE::MVVM::FMVVMDesignerPreview::EditorReleaseCompiledView(DesignTimeWidget);
				UE::MVVM::FMVVMDesignerPreview::EditorDriveCompiledView(WidgetBlueprint, DesignTimeWidget);
			}
		}
	}));
}

void UMVVMEditorSubsystem::HandleObjectsReplaced(const TMap<UObject*, UObject*>& ReplacementMap)
{
	if (!GetDefault<UMVVMEditorUserSettings>()->bEnableDesignTimeViewModelPreview)
	{
		return;
	}

	bool bPreviewAffected = false;
	for (TMap<FPreviewViewModelKey, TStrongObjectPtr<UObject>>::TIterator It(PreviewViewModelCache); It; ++It)
	{
		UObject* Cached = It.Value().Get();
		if (!Cached || ReplacementMap.Contains(Cached) || ReplacementMap.Contains(Cached->GetClass()))
		{
			It.RemoveCurrent();
			bPreviewAffected = true;
		}
	}

	// A replaced widget class can be a nested child WBP anywhere in a preview hierarchy.
	if (!bPreviewAffected)
	{
		for (const TPair<UObject*, UObject*>& Pair : ReplacementMap)
		{
			const UClass* ReplacedClass = Cast<UClass>(Pair.Key);
			if (ReplacedClass && ReplacedClass->IsChildOf<UUserWidget>())
			{
				bPreviewAffected = true;
				break;
			}
		}
	}

	if (bPreviewAffected)
	{
		RefreshActivePreviews();
	}
}

void UMVVMEditorSubsystem::HandleBlueprintViewAuthoringChanged(TWeakObjectPtr<const UWidgetBlueprint> WeakWidgetBlueprint)
{
	if (WeakWidgetBlueprint.IsValid())
	{
		StalePreviewBlueprints.Add(WeakWidgetBlueprint);
	}
}

void UMVVMEditorSubsystem::HandleWidgetBlueprintCompiled(UBlueprint* Blueprint)
{
	// A successful compile makes the compiled view current again; OnCompiled also fires for
	// failed compiles, which leave the generated class at its old contents, so those must keep
	// the stale flag. The compiled event also fires when a view was created for the first time
	// (the delegates below may not have existed at bind time), so re-bind to pick those up.
	if (const UWidgetBlueprint* WidgetBlueprint = Cast<UWidgetBlueprint>(Blueprint))
	{
		if (Blueprint->Status == BS_UpToDate || Blueprint->Status == BS_UpToDateWithWarnings)
		{
			StalePreviewBlueprints.Remove(WidgetBlueprint);
		}
		if (RegisteredBlueprintEditors.Contains(WidgetBlueprint))
		{
			BindPreviewStaleTracking(WidgetBlueprint);
		}
	}
}

void UMVVMEditorSubsystem::BindPreviewStaleTracking(const UWidgetBlueprint* WidgetBlueprint)
{
	UWidgetBlueprint* MutableWidgetBlueprint = const_cast<UWidgetBlueprint*>(WidgetBlueprint);
	MutableWidgetBlueprint->OnCompiled().RemoveAll(this);
	MutableWidgetBlueprint->OnCompiled().AddUObject(this, &UMVVMEditorSubsystem::HandleWidgetBlueprintCompiled);

	// Binding, viewmodel, and condition edits make the compiled preview stale until the next
	// compile. Widget or view-model property VALUE edits don't route through these, so live value
	// updates never trip the flag. Events don't run at design time, so their edits are ignored.
	if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
	{
		TWeakObjectPtr<const UWidgetBlueprint> WeakWidgetBlueprint = WidgetBlueprint;
		View->OnBindingsUpdated.RemoveAll(this);
		View->OnBindingsAdded.RemoveAll(this);
		View->OnViewModelsUpdated.RemoveAll(this);
		View->OnConditionsUpdated.RemoveAll(this);
		View->OnBindingsUpdated.AddUObject(this, &UMVVMEditorSubsystem::HandleBlueprintViewAuthoringChanged, WeakWidgetBlueprint);
		View->OnBindingsAdded.AddUObject(this, &UMVVMEditorSubsystem::HandleBlueprintViewAuthoringChanged, WeakWidgetBlueprint);
		View->OnViewModelsUpdated.AddUObject(this, &UMVVMEditorSubsystem::HandleBlueprintViewAuthoringChanged, WeakWidgetBlueprint);
		View->OnConditionsUpdated.AddUObject(this, &UMVVMEditorSubsystem::HandleBlueprintViewAuthoringChanged, WeakWidgetBlueprint);
	}
}

void UMVVMEditorSubsystem::UnbindPreviewStaleTracking(const UWidgetBlueprint* WidgetBlueprint)
{
	UWidgetBlueprint* MutableWidgetBlueprint = const_cast<UWidgetBlueprint*>(WidgetBlueprint);
	MutableWidgetBlueprint->OnCompiled().RemoveAll(this);
	if (UMVVMBlueprintView* View = GetView(WidgetBlueprint))
	{
		View->OnBindingsUpdated.RemoveAll(this);
		View->OnBindingsAdded.RemoveAll(this);
		View->OnViewModelsUpdated.RemoveAll(this);
		View->OnConditionsUpdated.RemoveAll(this);
	}
	// The stale flag deliberately survives unbind: the authored-vs-compiled mismatch outlives the
	// editor tab, so a close-and-reopen in the same session keeps showing "compile to preview".
	// The weak-keyed set sweeps entries whose WBP actually goes away.
}

TSharedPtr<FWidgetBlueprintEditor> UMVVMEditorSubsystem::GetWidgetBlueprintEditor(const UWidgetBlueprint* WidgetBlueprint) const
{
	if (const TWeakPtr<FWidgetBlueprintEditor>* Found = RegisteredBlueprintEditors.Find(WidgetBlueprint))
	{
		return Found->Pin();
	}
	return nullptr;
}

#undef LOCTEXT_NAMESPACE

