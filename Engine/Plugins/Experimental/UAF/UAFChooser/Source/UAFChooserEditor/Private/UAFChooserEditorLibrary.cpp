// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFChooserEditorLibrary.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetToolsModule.h"
#include "Chooser.h"
#include "ChooserPlayerTraitData.h"
#include "Factories/Factory.h"
#include "IPropertyAccessEditor.h"
#include "Misc/PackageName.h"
#include "ScopedTransaction.h"
#include "UAFAnimationChooserInitializer.h"
#include "UAFAnimChooser.h"
#include "UAFVariableMenus.h"
#include "UncookedOnlyUtils.h"
#include "BindableValue/UAFBindableOutputTypes.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFOutputPropertyBinding.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "Param/ParamType.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Variables/UAFNativeSharedVariablesStructs.h"
#include "Variables/UAFVariableScope.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFChooserEditorLibrary)

#define LOCTEXT_NAMESPACE "UAFChooserEditorLibrary"

DEFINE_LOG_CATEGORY_STATIC(LogUAFChooserEditorScripting, Log, All);

// Every function validates everything it can before opening a transaction or modifying anything, so that a failed call has no side effects.

namespace UE::UAF::ChooserEditor::ScriptingPrivate
{
	void Warn(const UObject* Asset, const TCHAR* Function, const FString& Message)
	{
		UE_LOGF(LogUAFChooserEditorScripting, Warning, "%ls(%ls): %ls", Function, Asset ? *Asset->GetPathName() : TEXT("None"), *Message);
	}

	FChooserColumnBase* GetColumn(UChooserTable* Chooser, int32 ColumnIndex, const TCHAR* Function)
	{
		if (!Chooser)
		{
			Warn(nullptr, Function, TEXT("Chooser is null"));
			return nullptr;
		}
		if (Chooser->IsCookedData())
		{
			Warn(Chooser, Function, TEXT("Cooked choosers can't be edited"));
			return nullptr;
		}
		if (!Chooser->ColumnsStructs.IsValidIndex(ColumnIndex))
		{
			Warn(Chooser, Function, FString::Printf(TEXT("Column index %d out of range (NumColumns=%d)"), ColumnIndex, Chooser->ColumnsStructs.Num()));
			return nullptr;
		}
		FChooserColumnBase* Column = Chooser->ColumnsStructs[ColumnIndex].GetMutablePtr<FChooserColumnBase>();
		if (!Column)
		{
			Warn(Chooser, Function, FString::Printf(TEXT("Column %d has no valid type (it may be defined in a plugin which is not loaded)"), ColumnIndex));
		}
		return Column;
	}

	// The property holding the bindable value (FBindableValueBase) or bindable output (FBindableOutputBase) in a UAF chooser parameter
	const FStructProperty* FindBindableProperty(const UScriptStruct* ParameterType, bool& bOutIsOutput)
	{
		if (ParameterType)
		{
			for (TFieldIterator<FStructProperty> It(ParameterType); It; ++It)
			{
				if (It->Struct->IsChildOf(FBindableValueBase::StaticStruct()))
				{
					bOutIsOutput = false;
					return *It;
				}
				if (It->Struct->IsChildOf(FBindableOutputBase::StaticStruct()))
				{
					bOutIsOutput = true;
					return *It;
				}
			}
		}
		return nullptr;
	}

	// All variable providers (Shared Variables assets, the variable sources they reference, and native variables structs) of a chooser
	TArray<const UObject*> GetVariableProviders(const UChooserTable* Chooser, TArray<const UScriptStruct*>* OutSkippedStructs = nullptr)
	{
		TArray<const UObject*> VariableProviders;
		for (const FInstancedStruct& ContextEntry : Chooser->GetContextOwner()->GetContextData())
		{
			if (const FUAFSharedVariablesContext* SharedVariablesContext = ContextEntry.GetPtr<FUAFSharedVariablesContext>())
			{
				CollectVariableProviders(*SharedVariablesContext, VariableProviders, OutSkippedStructs);
			}
		}
		return VariableProviders;
	}

	// Names the native structs the chooser skips as variable sources, for appending to a warning. Empty when none are skipped.
	FString DescribeSkippedStructs(TConstArrayView<const UScriptStruct*> InSkippedStructs)
	{
		if (InSkippedStructs.IsEmpty())
		{
			return FString();
		}

		TArray<FString> Names;
		for (const UScriptStruct* Struct : InSkippedStructs)
		{
			Names.Add(Struct->GetName());
		}
		return FString::Printf(TEXT(". Skipped native structs, which must be native, BlueprintType and not Hidden: %s"), *FString::Join(Names, TEXT(", ")));
	}

	const FProperty* FindPropertyByNameOrAuthoredName(const UStruct* Struct, FName Name)
	{
		if (!Struct)
		{
			return nullptr;
		}
		if (const FProperty* Property = Struct->FindPropertyByName(Name))
		{
			return Property;
		}
		// user defined structs have mangled property names, so also check authored names
		for (TFieldIterator<FProperty> It(Struct); It; ++It)
		{
			if (It->GetAuthoredName().Equals(Name.ToString(), ESearchCase::IgnoreCase))
			{
				return *It;
			}
		}
		return nullptr;
	}

	// The UAF Shared Variables parameter of a chooser's root (which owns the signature for nested choosers), for editing.  Null on failure.
	FUAFSharedVariablesContext* GetSharedVariablesContextForEdit(UChooserTable* Chooser, const TCHAR* Function)
	{
		if (!Chooser)
		{
			Warn(nullptr, Function, TEXT("Chooser is null"));
			return nullptr;
		}
		if (Chooser->IsCookedData())
		{
			Warn(Chooser, Function, TEXT("Cooked choosers can't be edited"));
			return nullptr;
		}

		UChooserTable* RootChooser = Chooser->GetRootChooser();
		if (!RootChooser->IsUsingLocalSignatureData())
		{
			Warn(Chooser, Function, FString::Printf(TEXT("The signature is inherited from '%s', edit that asset instead"), *RootChooser->GetResolvedSignature()->GetPathName()));
			return nullptr;
		}

		for (FInstancedStruct& ContextEntry : RootChooser->ContextData)
		{
			if (FUAFSharedVariablesContext* SharedVariablesContext = ContextEntry.GetMutablePtr<FUAFSharedVariablesContext>())
			{
				return SharedVariablesContext;
			}
		}

		Warn(Chooser, Function, TEXT("The chooser has no UAF Shared Variables parameter (create UAF choosers with CreateUAFChooser)"));
		return nullptr;
	}

	// Scope for an edit to a chooser's signature: PostEditChange recompiles the bindings and broadcasts the signature change
	class FSignatureEditScope
	{
	public:
		FSignatureEditScope(UChooserTable* InChooser, const FText& Description)
			: Transaction(Description)
			, RootChooser(InChooser->GetRootChooser())
		{
			RootChooser->Modify(true);
		}

		~FSignatureEditScope()
		{
			RootChooser->PostEditChange();
			RootChooser->ColumnsChanged.Broadcast();
			RootChooser->RowsChanged.Broadcast();
		}

	private:
		FScopedTransaction Transaction;
		UChooserTable* RootChooser;
	};

	TArray<FName> GetPathNames(const FPropertyBindingPath& Path)
	{
		TArray<FName> Names;
		for (const FPropertyBindingPathSegment& Segment : Path.GetSegments())
		{
			Names.Add(Segment.GetName());
		}
		return Names;
	}
}

using namespace UE::UAF::ChooserEditor;
using namespace UE::UAF::ChooserEditor::ScriptingPrivate;

UChooserTable* UUAFChooserEditorLibrary::CreateUAFChooser(const FString& PackagePath, const FString& AssetName, const TArray<UUAFSharedVariables*>& SharedVariables)
{
	static const TCHAR* Function = TEXT("CreateUAFChooser");

	FText Reason;
	if (AssetName.IsEmpty() || !FName::IsValidXName(AssetName, INVALID_OBJECTNAME_CHARACTERS INVALID_LONGPACKAGE_CHARACTERS, &Reason))
	{
		Warn(nullptr, Function, FString::Printf(TEXT("'%s' is not a valid asset name: %s"), *AssetName, *Reason.ToString()));
		return nullptr;
	}

	const FString PackageName = PackagePath / AssetName;
	if (!FPackageName::IsValidLongPackageName(PackageName, false, &Reason))
	{
		Warn(nullptr, Function, FString::Printf(TEXT("'%s' is not a valid package path: %s"), *PackagePath, *Reason.ToString()));
		return nullptr;
	}

	const FSoftObjectPath ObjectPath(PackageName + TEXT(".") + AssetName);
	if (ObjectPath.ResolveObject() || IAssetRegistry::GetChecked().GetAssetByObjectPath(ObjectPath).IsValid())
	{
		Warn(nullptr, Function, FString::Printf(TEXT("An asset named '%s' already exists"), *ObjectPath.ToString()));
		return nullptr;
	}

	for (const UUAFSharedVariables* SharedVariablesAsset : SharedVariables)
	{
		if (!SharedVariablesAsset)
		{
			Warn(nullptr, Function, TEXT("SharedVariables contains a null entry"));
			return nullptr;
		}
	}

	// Create the asset with the chooser table factory and the UAF Animation Chooser initializer, exactly as the editor does when that type
	// is picked in the create dialog.  The factory's header is private to ChooserEditor, so its initializer is set through reflection.
	UClass* FactoryClass = FindObject<UClass>(nullptr, TEXT("/Script/ChooserEditor.ChooserTableFactory"));
	const FStructProperty* InitializerProperty = FactoryClass ? FindFProperty<FStructProperty>(FactoryClass, TEXT("ChooserInitializer")) : nullptr;
	if (!InitializerProperty || InitializerProperty->Struct != FInstancedStruct::StaticStruct())
	{
		Warn(nullptr, Function, TEXT("Couldn't find the Chooser Table factory"));
		return nullptr;
	}

	UFactory* Factory = NewObject<UFactory>(GetTransientPackage(), FactoryClass);
	FInstancedStruct& Initializer = *InitializerProperty->ContainerPtrToValuePtr<FInstancedStruct>(Factory);
	Initializer.InitializeAs<FUAFAnimationChooserInitializer>();
	FUAFAnimationChooserInitializer& UAFInitializer = Initializer.GetMutable<FUAFAnimationChooserInitializer>();
	for (UUAFSharedVariables* SharedVariablesAsset : SharedVariables)
	{
		UAFInitializer.SharedVariablesAssets.Add(SharedVariablesAsset);
	}

	UObject* NewAsset = FAssetToolsModule::GetModule().Get().CreateAsset(AssetName, PackagePath, UChooserTable::StaticClass(), Factory, FName("UAFChooserEditorLibrary"));
	UChooserTable* NewChooser = Cast<UUAFAnimChooserTable>(NewAsset);
	if (!NewChooser)
	{
		Warn(nullptr, Function, FString::Printf(TEXT("Failed to create '%s'"), *ObjectPath.ToString()));
	}
	return NewChooser;
}

TArray<UUAFSharedVariables*> UUAFChooserEditorLibrary::GetSharedVariables(UChooserTable* Chooser)
{
	TArray<UUAFSharedVariables*> Result;
	if (!Chooser)
	{
		Warn(nullptr, TEXT("GetSharedVariables"), TEXT("Chooser is null"));
		return Result;
	}

	for (const FInstancedStruct& ContextEntry : Chooser->GetContextOwner()->GetContextData())
	{
		if (const FUAFSharedVariablesContext* SharedVariablesContext = ContextEntry.GetPtr<FUAFSharedVariablesContext>())
		{
			for (const TObjectPtr<UUAFSharedVariables>& SharedVariables : SharedVariablesContext->SharedVariablesAssets)
			{
				Result.Add(SharedVariables);
			}
		}
	}
	return Result;
}

bool UUAFChooserEditorLibrary::AddSharedVariables(UChooserTable* Chooser, UUAFSharedVariables* SharedVariables)
{
	static const TCHAR* Function = TEXT("AddSharedVariables");

	FUAFSharedVariablesContext* SharedVariablesContext = GetSharedVariablesContextForEdit(Chooser, Function);
	if (!SharedVariablesContext)
	{
		return false;
	}
	if (!SharedVariables)
	{
		Warn(Chooser, Function, TEXT("SharedVariables is null"));
		return false;
	}
	if (SharedVariablesContext->SharedVariablesAssets.Contains(SharedVariables))
	{
		Warn(Chooser, Function, FString::Printf(TEXT("'%s' is already referenced"), *SharedVariables->GetPathName()));
		return false;
	}

	FSignatureEditScope Edit(Chooser, LOCTEXT("Add Shared Variables", "Add Shared Variables"));
	SharedVariablesContext->SharedVariablesAssets.Add(SharedVariables);
	return true;
}

bool UUAFChooserEditorLibrary::RemoveSharedVariables(UChooserTable* Chooser, UUAFSharedVariables* SharedVariables)
{
	static const TCHAR* Function = TEXT("RemoveSharedVariables");

	FUAFSharedVariablesContext* SharedVariablesContext = GetSharedVariablesContextForEdit(Chooser, Function);
	if (!SharedVariablesContext)
	{
		return false;
	}
	if (!SharedVariables || !SharedVariablesContext->SharedVariablesAssets.Contains(SharedVariables))
	{
		Warn(Chooser, Function, FString::Printf(TEXT("'%s' is not referenced by the chooser"), SharedVariables ? *SharedVariables->GetPathName() : TEXT("None")));
		return false;
	}

	FSignatureEditScope Edit(Chooser, LOCTEXT("Remove Shared Variables", "Remove Shared Variables"));
	SharedVariablesContext->SharedVariablesAssets.Remove(SharedVariables);
	return true;
}

TArray<UScriptStruct*> UUAFChooserEditorLibrary::GetSharedVariablesStructs(UChooserTable* Chooser)
{
	TArray<UScriptStruct*> Result;
	if (!Chooser)
	{
		Warn(nullptr, TEXT("GetSharedVariablesStructs"), TEXT("Chooser is null"));
		return Result;
	}

	for (const FInstancedStruct& ContextEntry : Chooser->GetContextOwner()->GetContextData())
	{
		if (const FUAFSharedVariablesContext* SharedVariablesContext = ContextEntry.GetPtr<FUAFSharedVariablesContext>())
		{
			for (const TObjectPtr<const UScriptStruct>& Struct : SharedVariablesContext->SharedVariablesStructs)
			{
				Result.Add(const_cast<UScriptStruct*>(Struct.Get()));
			}
		}
	}
	return Result;
}

bool UUAFChooserEditorLibrary::AddSharedVariablesStruct(UChooserTable* Chooser, UScriptStruct* Struct)
{
	static const TCHAR* Function = TEXT("AddSharedVariablesStruct");

	FUAFSharedVariablesContext* SharedVariablesContext = GetSharedVariablesContextForEdit(Chooser, Function);
	if (!SharedVariablesContext)
	{
		return false;
	}
	if (!UE::UAF::Editor::IsPickableNativeSharedVariablesStruct(Struct))
	{
		Warn(Chooser, Function, FString::Printf(TEXT("'%s' can't hold shared variables, it must be native, BlueprintType and not Hidden"), *GetNameSafe(Struct)));
		return false;
	}
	if (SharedVariablesContext->SharedVariablesStructs.Contains(Struct))
	{
		Warn(Chooser, Function, FString::Printf(TEXT("'%s' is already referenced"), *Struct->GetPathName()));
		return false;
	}

	FSignatureEditScope Edit(Chooser, LOCTEXT("Add Shared Variables Struct", "Add Native Shared Variables"));
	SharedVariablesContext->SharedVariablesStructs.Add(Struct);
	return true;
}

bool UUAFChooserEditorLibrary::RemoveSharedVariablesStruct(UChooserTable* Chooser, UScriptStruct* Struct)
{
	static const TCHAR* Function = TEXT("RemoveSharedVariablesStruct");

	FUAFSharedVariablesContext* SharedVariablesContext = GetSharedVariablesContextForEdit(Chooser, Function);
	if (!SharedVariablesContext)
	{
		return false;
	}
	if (!Struct || !SharedVariablesContext->SharedVariablesStructs.Contains(Struct))
	{
		Warn(Chooser, Function, FString::Printf(TEXT("'%s' is not referenced by the chooser"), Struct ? *Struct->GetPathName() : TEXT("None")));
		return false;
	}

	FSignatureEditScope Edit(Chooser, LOCTEXT("Remove Shared Variables Struct", "Remove Native Shared Variables"));
	SharedVariablesContext->SharedVariablesStructs.Remove(Struct);
	return true;
}

bool UUAFChooserEditorLibrary::SetColumnInputVariableBinding(UChooserTable* Chooser, int32 ColumnIndex, FName VariableName, const TArray<FName>& SubPropertyPath, UObject* VariableSource)
{
	static const TCHAR* Function = TEXT("SetColumnInputVariableBinding");

	FChooserColumnBase* Column = GetColumn(Chooser, ColumnIndex, Function);
	if (!Column)
	{
		return false;
	}

	FInstancedStruct* InputValue = Column->GetInputValuePtr();
	const UScriptStruct* InputBaseType = Column->GetInputBaseType();
	if (!InputValue || !InputBaseType)
	{
		Warn(Chooser, Function, FString::Printf(TEXT("Column %d has no input"), ColumnIndex));
		return false;
	}

	// an output-only column writes its input value rather than reading it (as in the column header's binding widget)
	const bool bWrite = Column->HasOutputs() && !Column->HasFilters();
	FVariableBindingRules Rules;
	if (!GetVariableBindingRules(InputBaseType, bWrite, Rules))
	{
		Warn(Chooser, Function, FString::Printf(TEXT("Column %d's input (%s) can't be bound to UAF variables"), ColumnIndex, *InputBaseType->GetName()));
		return false;
	}

	bool bBindableIsOutput = false;
	const FStructProperty* BindableProperty = FindBindableProperty(Rules.ParameterType, bBindableIsOutput);
	if (!BindableProperty || bBindableIsOutput != Rules.bOutput)
	{
		Warn(Chooser, Function, FString::Printf(TEXT("%s has no bindable value"), *Rules.ParameterType->GetName()));
		return false;
	}

	// find the variable
	TArray<const UScriptStruct*> SkippedStructs;
	const TArray<const UObject*> VariableProviders = GetVariableProviders(Chooser, &SkippedStructs);
	if (VariableProviders.IsEmpty())
	{
		const bool bHasParameter = Chooser->GetContextOwner()->GetContextData().ContainsByPredicate([](const FInstancedStruct& InContextEntry)
		{
			return InContextEntry.GetPtr<FUAFSharedVariablesContext>() != nullptr;
		});
		Warn(Chooser, Function, bHasParameter
			? TEXT("The chooser's UAF Variables Parameter has no variable sources") + DescribeSkippedStructs(SkippedStructs)
			: FString(TEXT("The chooser has no UAF Shared Variables parameter (create UAF choosers with CreateUAFChooser)")));
		return false;
	}
	if (VariableSource && !VariableProviders.Contains(VariableSource))
	{
		Warn(Chooser, Function, FString::Printf(TEXT("'%s' is not a variable source of this chooser"), *VariableSource->GetPathName()));
		return false;
	}

	const UObject* VariableProvider = nullptr;
	const FProperty* VariableProperty = nullptr;
	TArray<FString> MatchingProviders;
	for (const UObject* Provider : VariableProviders)
	{
		if (VariableSource && Provider != VariableSource)
		{
			continue;
		}

		UStruct* InternalStruct = nullptr;
		UStruct* InputStruct = nullptr;
		UStruct* OutputStruct = nullptr;
		GetVariableProviderStructs(Provider, InternalStruct, InputStruct, OutputStruct);

		// the same variable bags the binding menu offers (Input variables can't be written by output parameters)
		const FProperty* Property = FindPropertyByNameOrAuthoredName(InternalStruct, VariableName);
		if (!Property)
		{
			Property = FindPropertyByNameOrAuthoredName(OutputStruct, VariableName);
		}
		if (!Property && !Rules.bOutput)
		{
			Property = FindPropertyByNameOrAuthoredName(InputStruct, VariableName);
		}
		if (Property)
		{
			VariableProvider = Provider;
			VariableProperty = Property;
			MatchingProviders.Add(Provider->GetPathName());
		}
	}

	if (!VariableProperty)
	{
		Warn(Chooser, Function, FString::Printf(TEXT("No UAF variable named '%s' found%s"), *VariableName.ToString(),
			Rules.bOutput ? TEXT(" (output columns can't write Input scope variables)") : TEXT("")));
		return false;
	}
	if (MatchingProviders.Num() > 1)
	{
		Warn(Chooser, Function, FString::Printf(TEXT("Several variable sources declare a variable named '%s', specify one as the VariableSource: %s"),
			*VariableName.ToString(), *FString::Join(MatchingProviders, TEXT(", "))));
		return false;
	}

	// resolve the member path, building the binding chain the binding menu would ([context index, variable, members...])
	TArray<FBindingChainElement> BindingChain;
	BindingChain.Emplace(nullptr, 0);
	BindingChain.Emplace(const_cast<FProperty*>(VariableProperty));
	const FProperty* LeafProperty = VariableProperty;
	for (const FName MemberName : SubPropertyPath)
	{
		const FStructProperty* StructProperty = CastField<FStructProperty>(LeafProperty);
		if (!StructProperty)
		{
			Warn(Chooser, Function, FString::Printf(TEXT("'%s' is not a struct, so has no member '%s'"), *LeafProperty->GetAuthoredName(), *MemberName.ToString()));
			return false;
		}
		LeafProperty = FindPropertyByNameOrAuthoredName(StructProperty->Struct, MemberName);
		if (!LeafProperty)
		{
			Warn(Chooser, Function, FString::Printf(TEXT("%s has no member '%s'"), *StructProperty->Struct->GetName(), *MemberName.ToString()));
			return false;
		}
		BindingChain.Emplace(const_cast<FProperty*>(LeafProperty));
	}

	const UUAFRigVMAsset* SharedVariablesAsset = Cast<UUAFRigVMAsset>(VariableProvider);
	if (!CanBindVariableProperty(Rules, SharedVariablesAsset, LeafProperty, BindingChain))
	{
		const FString BindingName = FString::JoinBy(MakeArrayView(BindingChain).RightChop(1), TEXT("."), [](const FBindingChainElement& Element) { return Element.Field.GetFName().ToString(); });

		// work out which rule failed, for the message
		const UUAFRigVMAssetEditorData* EditorData = SharedVariablesAsset ? UE::UAF::UncookedOnly::FUtils::GetEditorData(SharedVariablesAsset) : nullptr;
		const IUAFRigVMVariableInterface* Variable = EditorData ? Cast<IUAFRigVMVariableInterface>(EditorData->FindEntry(VariableProperty->GetFName())) : nullptr;
		FString Reason;
		if (Variable && Variable->GetVariableScope() == EUAFVariableScope::Local)
		{
			Reason = TEXT("Local scope variables are private to their asset");
		}
		else if (Variable && Rules.bRequireWritableScope && Variable->GetVariableScope() == EUAFVariableScope::Input)
		{
			Reason = TEXT("UAF can't write Input scope variables");
		}
		else
		{
			Reason = FString::Printf(TEXT("it's a %s, and this column's input requires '%s' (struct members can only be reached through single value struct properties)"), *LeafProperty->GetCPPType(), *Rules.TypeFilter);
		}

		Warn(Chooser, Function, FString::Printf(TEXT("'%s' can't be bound to column %d: %s"), *BindingName, ColumnIndex, *Reason));
		return false;
	}

	const FAnimNextVariableReference VariableReference = FAnimNextVariableReference::FromName(VariableProperty->GetFName(), VariableProvider);
	TArray<FName> MemberPath;
	for (int32 Index = 2; Index < BindingChain.Num(); ++Index)
	{
		MemberPath.Add(BindingChain[Index].Field.GetFName());
	}

	FUAFOutputPropertyBinding OutputBinding;
	if (Rules.bOutput)
	{
		// reject destinations UAF can't write to before changing anything (as the binding menu does)
		OutputBinding = FUAFOutputPropertyBinding::Make(VariableReference, MemberPath);
		FInstancedStruct ScratchOutput;
		ScratchOutput.InitializeAs(BindableProperty->Struct);
		if (!FBindableOutputBase::SetResolvedBinding(BindableProperty->Struct, *reinterpret_cast<FBindableOutputBase*>(ScratchOutput.GetMutableMemory()), OutputBinding))
		{
			Warn(Chooser, Function, FString::Printf(TEXT("UAF can't write to '%s'"), *VariableName.ToString()));
			return false;
		}
	}

	const FScopedTransaction Transaction(LOCTEXT("Set Column Input Variable Binding", "Set Column Input Variable Binding"));
	Chooser->Modify(true);

	if (!InputValue->GetScriptStruct() || !InputValue->GetScriptStruct()->IsChildOf(Rules.ParameterType))
	{
		InputValue->InitializeAs(Rules.ParameterType);
	}

	void* BindableMemory = BindableProperty->ContainerPtrToValuePtr<void>(InputValue->GetMutableMemory());
	if (Rules.bOutput)
	{
		FBindableOutputBase::SetResolvedBinding(BindableProperty->Struct, *static_cast<FBindableOutputBase*>(BindableMemory), OutputBinding);
	}
	else
	{
		FUAFPropertyBinding Binding;
		Binding.SourceVariable = VariableReference;
		Binding.SourceType = MemberPath.IsEmpty() ? EUAFBindingSourceType::Variable : EUAFBindingSourceType::SubProperty;
		for (const FName MemberName : MemberPath)
		{
			Binding.SubPropertyPath.AddPathSegment(MemberName);
		}

		FBindableValueBase& Bindable = *static_cast<FBindableValueBase*>(BindableMemory);
		ApplyBoundType(BindableProperty->Struct, Bindable, FAnimNextParamType::FromProperty(LeafProperty));
		Bindable.SetBinding(MoveTemp(Binding));
	}

	Chooser->PostEditChange();

	// columns whose row values are typed from the binding, such as the Output Struct column, re-type them from here
	Column->InputValueChanged();

	UChooserTable* RootChooser = Chooser->GetRootChooser();
	RootChooser->ColumnsChanged.Broadcast();
	RootChooser->RowsChanged.Broadcast();
	return true;
}

bool UUAFChooserEditorLibrary::GetColumnInputVariableBinding(UChooserTable* Chooser, int32 ColumnIndex, FName& OutVariableName, TArray<FName>& OutSubPropertyPath)
{
	OutVariableName = NAME_None;
	OutSubPropertyPath.Reset();

	FChooserColumnBase* Column = GetColumn(Chooser, ColumnIndex, TEXT("GetColumnInputVariableBinding"));
	FInstancedStruct* InputValue = Column ? Column->GetInputValuePtr() : nullptr;
	if (!InputValue || !InputValue->IsValid())
	{
		return false;
	}

	bool bIsOutput = false;
	const FStructProperty* BindableProperty = FindBindableProperty(InputValue->GetScriptStruct(), bIsOutput);
	if (!BindableProperty)
	{
		return false;
	}

	const void* BindableMemory = BindableProperty->ContainerPtrToValuePtr<void>(InputValue->GetMemory());
	if (bIsOutput)
	{
		if (const FUAFOutputPropertyBinding* Binding = static_cast<const FBindableOutputBase*>(BindableMemory)->GetBinding())
		{
			OutVariableName = Binding->TargetVariable.GetName();
			OutSubPropertyPath = GetPathNames(Binding->SubPropertyPath);
			return true;
		}
	}
	else if (const FUAFPropertyBinding* Binding = static_cast<const FBindableValueBase*>(BindableMemory)->GetBinding())
	{
		if (Binding->SourceType != EUAFBindingSourceType::Function)
		{
			OutVariableName = Binding->SourceVariable.GetName();
			OutSubPropertyPath = GetPathNames(Binding->SubPropertyPath);
			return true;
		}
	}
	return false;
}

#undef LOCTEXT_NAMESPACE
