// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFVariableMenus.h"
#include "CoreMinimal.h"
#include "ChooserPlayerTraitData.h"
#include "DetailCategoryBuilder.h"
#include "IChooserParameterFloat.h"
#include "IChooserParameterGameplayTag.h"
#include "IChooserParameterProxyTable.h"
#include "IChooserParameterStruct.h"
#include "IObjectChooser.h"
#include "IPropertyAccessEditor.h"
#include "PropertyCustomizationHelpers.h"
#include "ScopedTransaction.h"
#include "Modules/ModuleManager.h"
#include "Styling/AppStyle.h"
#include "Widgets/Text/STextBlock.h"
#include "ObjectChooserWidgetFactories.h"

#include "ChooserParameters.h"
#include "UAFChooserOutputParameters.h"
#include "Features/IModularFeatures.h"
#include "Algo/AnyOf.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "AssetRegistry/AssetData.h"
#include "BindingPropertyUtils.h"
#include "Param/ParamType.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "UncookedOnlyUtils.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Variables/UAFNativeInputVariables.h"
#include "Variables/UAFNativeSharedVariablesStructs.h"
#include "Variables/UAFVariableScope.h"

#define LOCTEXT_NAMESPACE "UAFVariableMenus"

namespace UE::UAF::ChooserEditor
{

	void CollectVariableProviders(const UUAFRigVMAsset* InAsset, TArray<const UObject*>& OutVariableProviders)
	{
		if (InAsset == nullptr)
		{
			return;
		}

		OutVariableProviders.AddUnique(InAsset);
		InAsset->VisitReferencedVariableSources([&OutVariableProviders](const UObject* InReferencedVariableSource)
		{
			if (Cast<UUAFRigVMAsset>(InReferencedVariableSource) || Cast<UScriptStruct>(InReferencedVariableSource))
			{
				OutVariableProviders.AddUnique(InReferencedVariableSource);
			}
			return true;
		});
	}

	void CollectVariableProviders(const FUAFSharedVariablesContext& InContext, TArray<const UObject*>& OutVariableProviders, TArray<const UScriptStruct*>* OutSkippedStructs)
	{
		for (const TObjectPtr<UUAFSharedVariables>& SharedVariablesAsset : InContext.SharedVariablesAssets)
		{
			CollectVariableProviders(SharedVariablesAsset, OutVariableProviders);
		}
		for (const TObjectPtr<const UScriptStruct>& SharedVariablesStruct : InContext.SharedVariablesStructs)
		{
			if (UE::UAF::Editor::IsPickableNativeSharedVariablesStruct(SharedVariablesStruct))
			{
				OutVariableProviders.AddUnique(SharedVariablesStruct);
			}
			else if (SharedVariablesStruct && OutSkippedStructs)
			{
				OutSkippedStructs->AddUnique(SharedVariablesStruct);
			}
		}
	}

	void GetVariableProviderStructs(const UObject* VariableProvider, UStruct*& OutInternalStruct, UStruct*& OutInputStruct, UStruct*& OutOutputStruct)
	{
		// Internal/Local and Input variables compile into separate bags. A native struct's members are all
		// Input or all Internal, depending on its base.
		OutInternalStruct = nullptr;
		OutInputStruct = nullptr;
		OutOutputStruct = nullptr;
		if (const UUAFRigVMAsset* SharedVariables = Cast<UUAFRigVMAsset>(VariableProvider))
		{
			OutInternalStruct = const_cast<UStruct*>(static_cast<const UStruct*>(SharedVariables->GetInternalVariableDefaults().GetPropertyBagStruct()));
			OutInputStruct = const_cast<UStruct*>(static_cast<const UStruct*>(SharedVariables->GetInputVariableDefaults().GetPropertyBagStruct()));
			OutOutputStruct = const_cast<UStruct*>(static_cast<const UStruct*>(SharedVariables->GetOutputVariableDefaults().GetPropertyBagStruct()));
		}
		else if (const UScriptStruct* NativeStruct = Cast<UScriptStruct>(VariableProvider))
		{
			if (UE::UAF::IsNativeInputVariablesStruct(NativeStruct))
			{
				OutInputStruct = const_cast<UScriptStruct*>(NativeStruct);
			}
			else
			{
				OutInternalStruct = const_cast<UScriptStruct*>(NativeStruct);
			}
		}
	}

	// Polymorphic input bindables carry the bound enum, class or struct, which the chooser uses
	// to type the values in the parameter's column.
	void ApplyBoundType(FBindableValueBase& Bindable, const FAnimNextParamType& BoundType)
	{
	}

	void ApplyBoundType(FBindableEnum& Bindable, const FAnimNextParamType& BoundType)
	{
		Bindable.SetEnumClass(const_cast<UEnum*>(Cast<UEnum>(BoundType.GetValueTypeObject())));
	}

	void ApplyBoundType(FBindableObject& Bindable, const FAnimNextParamType& BoundType)
	{
		if (UClass* BoundClass = const_cast<UClass*>(Cast<UClass>(BoundType.GetValueTypeObject())))
		{
			Bindable.SetObjectClass(BoundClass);
		}
	}

	void ApplyBoundType(FBindableStruct& Bindable, const FAnimNextParamType& BoundType)
	{
		Bindable.SetStructClass(const_cast<UScriptStruct*>(Cast<UScriptStruct>(BoundType.GetValueTypeObject())));
	}

	void ApplyBoundType(const UScriptStruct* BindableStruct, FBindableValueBase& Bindable, const FAnimNextParamType& BoundType)
	{
		if (BindableStruct->IsChildOf(FBindableEnum::StaticStruct()))
		{
			ApplyBoundType(static_cast<FBindableEnum&>(Bindable), BoundType);
		}
		else if (BindableStruct->IsChildOf(FBindableObject::StaticStruct()))
		{
			ApplyBoundType(static_cast<FBindableObject&>(Bindable), BoundType);
		}
		else if (BindableStruct->IsChildOf(FBindableStruct::StaticStruct()))
		{
			ApplyBoundType(static_cast<FBindableStruct&>(Bindable), BoundType);
		}
	}

	bool CanBindVariableProperty(const FVariableBindingRules& Rules, const UUAFRigVMAsset* SharedVariables, const FProperty* Property, TConstArrayView<FBindingChainElement> InBindingChain)
	{
		const FString& TypeFilter = Rules.TypeFilter;
		const bool bRequireWritableScope = Rules.bRequireWritableScope;

		// Struct members bind as sub-property paths, which can only pass through
		// single value structs.
		for (int32 Index = 1; Index < InBindingChain.Num(); ++Index)
		{
			const FBindingChainElement& Element = InBindingChain[Index];
			const FProperty* Field = Element.Field.IsUObject() ? nullptr : CastField<FProperty>(Element.Field.ToField());
			if (Element.ArrayIndex != INDEX_NONE || !Field || Field->ArrayDim != 1
				|| (Index + 1 < InBindingChain.Num() && !CastField<FStructProperty>(Field)))
			{
				return false;
			}
		}

		// Chooser bindings read the variable from outside the owning asset, and Local-scope
		// variables are private to it. Offering one creates a binding that never resolves at runtime.
		if (Property != nullptr)
		{
			if (const UUAFRigVMAssetEditorData* EditorData = SharedVariables ? UE::UAF::UncookedOnly::FUtils::GetEditorData(SharedVariables) : nullptr)
			{
				const FName RootName = InBindingChain.Num() > 1 ? InBindingChain[1].Field.GetFName() : Property->GetFName();
				if (const IUAFRigVMVariableInterface* VariableInterface = Cast<IUAFRigVMVariableInterface>(EditorData->FindEntry(RootName)))
				{
					const EUAFVariableScope Scope = VariableInterface->GetVariableScope();
					if (Scope == EUAFVariableScope::Local)
					{
						return false;
					}

					if (bRequireWritableScope && Scope == EUAFVariableScope::Input)
					{
						return false;
					}
				}
			}
		}

		if (TypeFilter == "" || Property == nullptr)
		{
			return true;
		}
		if (TypeFilter == "struct")
		{
			// special case for struct of any type
			return CastField<FStructProperty>(Property) != nullptr;
		}
		if (TypeFilter.Equals(TEXT("object"), ESearchCase::IgnoreCase))
		{
			// special case for objects references of any type
			if (bRequireWritableScope)
			{
				// Object outputs write hard object pointers only.
				return CastField<FObjectProperty>(Property) != nullptr && CastField<FClassProperty>(Property) == nullptr;
			}
			return CastField<FObjectPropertyBase>(Property) != nullptr;
		}
		if (TypeFilter == "double")
		{
			// special case for doubles to bind to either floats or doubles
			return Property->GetCPPType() == "float" || Property->GetCPPType() == "double" || Property->GetCPPType() == "int32";
		}
		else if (TypeFilter == "enum")
		{
			// special case for enums, to find properties of type EnumProperty or ByteProperty which have an Enum

			if (const FEnumProperty* EnumProperty = CastField<const FEnumProperty>(Property))
			{
				return true;
			}
			else if (const FByteProperty* ByteProperty = CastField<const FByteProperty>(Property))
			{
				return ByteProperty->Enum != nullptr;
			}
			return false;
		}
		else if (TypeFilter == "bool")
		{
			// special case for bools, because CPPType == "bool" doesn't catch: uint8 bBool : 1

			if (const FBoolProperty* BoolProperty = CastField<const FBoolProperty>(Property))
			{
				return true;
			}
			return false;
		}

		FString AlternateTypeFilter;
		if (TypeFilter.Len() > 0)
		{
			if (TypeFilter[TypeFilter.Len() - 1] == '*')
			{
				FString Trimmed = TypeFilter.TrimChar('*');
				AlternateTypeFilter = "TObjectPtr<" + Trimmed + ">";
			}
		}

		const FString CPPType = Property->GetCPPType();

		return CPPType == TypeFilter || CPPType == AlternateTypeFilter;
	}

	namespace Private
	{
		// One entry per chooser parameter base type which can bind to UAF variables.
		struct FParameterBindingRules
		{
			const UScriptStruct* ParameterBaseType;
			// read parameters (and write parameters, if WriteParameterType is null)
			const UScriptStruct* ReadParameterType;
			const TCHAR* ReadTypeFilter;
			bool bReadRequiresWritableScope;
			// write parameters, for output only columns
			const UScriptStruct* WriteParameterType;
			const TCHAR* WriteTypeFilter;
		};

		TConstArrayView<FParameterBindingRules> GetParameterBindingRules()
		{
			// bRequireWritableScope filters out Input scope variables, for write only parameters.  UAF
			// can not write Input scope storage, so such a binding would never resolve at runtime.
			static const FParameterBindingRules Rules[] =
			{
				{ FChooserParameterFloatBase::StaticStruct(), FFloatAnimProperty::StaticStruct(), TEXT("double"), false, FUAFFloatOutputParameter::StaticStruct(), TEXT("double") },
				{ FChooserParameterNameBase::StaticStruct(), FNameAnimProperty::StaticStruct(), TEXT("FName"), false, FUAFNameOutputParameter::StaticStruct(), TEXT("FName") },
				{ FChooserParameterBoolBase::StaticStruct(), FBoolAnimProperty::StaticStruct(), TEXT("bool"), false, FUAFBoolOutputParameter::StaticStruct(), TEXT("bool") },
				{ FChooserParameterEnumBase::StaticStruct(), FEnumAnimProperty::StaticStruct(), TEXT("enum"), false, FUAFEnumOutputParameter::StaticStruct(), TEXT("enum") },
				{ FChooserParameterObjectBase::StaticStruct(), FObjectAnimProperty::StaticStruct(), TEXT("Object"), false, FUAFObjectOutputParameter::StaticStruct(), TEXT("Object") },
				{ FChooserParameterGameplayTagBase::StaticStruct(), FGameplayTagAnimProperty::StaticStruct(), TEXT("FGameplayTagContainer"), false, FUAFGameplayTagOutputParameter::StaticStruct(), TEXT("FGameplayTagContainer") },
				{ FChooserParameterGameplayTagQueryBase::StaticStruct(), FGameplayTagQueryAnimProperty::StaticStruct(), TEXT("FGameplayTagQuery"), true, nullptr, nullptr },
				{ FChooserParameterStructBase::StaticStruct(), FStructAnimProperty::StaticStruct(), TEXT("struct"), true, nullptr, nullptr },
				{ FChooserParameterProxyTableBase::StaticStruct(), FProxyTableAnimProperty::StaticStruct(), TEXT("UProxyTable*"), false, nullptr, nullptr },
			};
			return Rules;
		}
	}

	bool GetVariableBindingRules(const UScriptStruct* ParameterBaseType, bool bWrite, FVariableBindingRules& OutRules)
	{
		for (const Private::FParameterBindingRules& Rules : Private::GetParameterBindingRules())
		{
			if (Rules.ParameterBaseType == ParameterBaseType)
			{
				if (bWrite && Rules.WriteParameterType)
				{
					OutRules.ParameterType = Rules.WriteParameterType;
					OutRules.TypeFilter = Rules.WriteTypeFilter;
					OutRules.bRequireWritableScope = true;
					OutRules.bOutput = true;
				}
				else
				{
					OutRules.ParameterType = Rules.ReadParameterType;
					OutRules.TypeFilter = Rules.ReadTypeFilter;
					OutRules.bRequireWritableScope = Rules.bReadRequiresWritableScope;
					OutRules.bOutput = false;
				}
				return true;
			}
		}
		return false;
	}

	// Chooser bindings are evaluated from outside the asset, so only its public functions are callable.
	void GetBindableFunctions(const UUAFRigVMAsset* Asset, const FAnimNextParamType& TargetType, const FString& TypeFilter, TArray<FRigVMGraphFunctionHeader>& OutHeaders)
	{
		const FArrayProperty* HeadersProperty = CastField<FArrayProperty>(FRigVMGraphFunctionHeaderArray::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FRigVMGraphFunctionHeaderArray, Headers)));
		if (Asset == nullptr || HeadersProperty == nullptr)
		{
			return;
		}

		const FAssetData AssetData(Asset);
		const FString TagValue = AssetData.GetTagValueRef<FString>(AnimNextPublicGraphFunctionsExportsRegistryTag);
		FRigVMGraphFunctionHeaderArray Exports;
		if (TagValue.IsEmpty() || HeadersProperty->ImportText_Direct(*TagValue, &Exports, nullptr, EPropertyPortFlags::PPF_None) == nullptr)
		{
			return;
		}

		using FValidation = UncookedOnly::BindingPropertyUtils::Validation;
		for (FRigVMGraphFunctionHeader& Header : Exports.Headers)
		{
			if (!FValidation::CanFunctionBindToType(Header, TargetType))
			{
				continue;
			}

			// These menus can't edit a function's arguments, so they only offer functions without inputs.
			if (Algo::AnyOf(Header.Arguments, &UncookedOnly::BindingPropertyUtils::IsCallerSuppliedInput))
			{
				continue;
			}

			// Enum parameters accept any enum, so have no single target type to check against.
			if (TypeFilter == "enum" && FValidation::GetFunctionReturnType(Header).GetValueType() != EPropertyBagPropertyType::Enum)
			{
				continue;
			}

			OutHeaders.Add(MoveTemp(Header));
		}
	}

	template <typename PropertyType>
	void CreateUAFVariableMenus(const FVariableBindingRules& Rules, UObject* TransactionObject, const IHasContextClass* ContextClassOwner, FInstancedStruct* Parameter, FMenuBuilder& MenuBuilder, TFunction<void()> BindingChanged)
	{
		constexpr bool bOutput = requires(PropertyType P) { P.Output; };
		check(Rules.ParameterType == PropertyType::StaticStruct() && Rules.bOutput == bOutput);
		const FString& TypeFilter = Rules.TypeFilter;

		if (ContextClassOwner)
		{
			// Taken from a default parameter rather than the edited one, so that the type stamped by a
			// previous binding does not hide functions returning other enums or classes.
			// Constructed through reflection, as the parameter types are not exported from their module.
			FAnimNextParamType TargetType;
			if constexpr (!bOutput)
			{
				FInstancedStruct DefaultParameter;
				DefaultParameter.InitializeAs(PropertyType::StaticStruct());
				using FBindableType = decltype(PropertyType::Value);
				const FBindableType& DefaultValue = DefaultParameter.Get<PropertyType>().Value;
				TargetType = FBindableValueBase::GetBindableValueType(FBindableType::StaticStruct(), &DefaultValue);
			}

			TConstArrayView<FInstancedStruct> ContextData;
			if (ContextClassOwner)
			{
				ContextData = ContextClassOwner->GetContextData();
			}


			TArray<const UObject*> VariableProviders;
			for (const FInstancedStruct& ContextEntry : ContextData)
			{
				if (const FUAFSharedVariablesContext* UAFSharedVariablesContext = ContextEntry.GetPtr<FUAFSharedVariablesContext>())
				{
					CollectVariableProviders(*UAFSharedVariablesContext, VariableProviders);
				}
			}

			for (const UObject* VariableProvider : VariableProviders)
			{
				const UUAFRigVMAsset* SharedVariables = Cast<UUAFRigVMAsset>(VariableProvider);
				{
					UStruct* InternalStruct = nullptr;
					UStruct* InputStruct = nullptr;
					UStruct* OutputStruct = nullptr;
					GetVariableProviderStructs(VariableProvider, InternalStruct, InputStruct, OutputStruct);

					// Show struct properties.
					MenuBuilder.AddSubMenu(
						SNew(STextBlock).Text(FText::FromName(VariableProvider->GetFName())),
						FNewMenuDelegate::CreateLambda([Rules, TypeFilter, TargetType, TransactionObject, InternalStruct, InputStruct, OutputStruct, Parameter, ContextClassOwner, SharedVariables, VariableProvider, BindingChanged](FMenuBuilder& MenuBuilder)
							{
								// Make first chain element representing the index in the context array.
								TArray<TSharedPtr<FBindingChainElement>> BindingChain;
								BindingChain.Emplace(MakeShared<FBindingChainElement>(nullptr, 0));

								FPropertyBindingWidgetArgs Args;
								Args.bAllowPropertyBindings = true;


								Args.bAllowUObjectFunctions = !bOutput;
								Args.bAllowOnlyThreadSafeFunctions = true;

								// same rules as the editor scripting library uses to validate bindings
								auto CanBindProperty = [Rules, SharedVariables](FProperty* Property, TConstArrayView<FBindingChainElement> InBindingChain)
									{
										return CanBindVariableProperty(Rules, SharedVariables, Property, InBindingChain);
									};

								// allow struct bindings to bind context structs directly
								Args.OnCanBindToContextStructWithIndex = FOnCanBindToContextStructWithIndex::CreateLambda([TypeFilter](UStruct* StructType, int32 StructIndex)
									{
										if (StructType)
										{
											if (TypeFilter == "struct" && !StructType->IsChildOf(UObject::StaticClass()))
											{
												// struct bindings can bind any type of struct
												return true;
											}
											else
											{
												const FString CPPName = StructType->GetPrefixCPP() + StructType->GetName();
												return CPPName == TypeFilter;
											}
										}
										return false;
									});

								Args.OnCanBindPropertyWithBindingChain = FOnCanBindPropertyWithBindingChain::CreateLambda(CanBindProperty);

								Args.OnCanBindFunction = FOnCanBindFunction::CreateLambda([CanBindProperty](UFunction* Function)
									{
										if (Function->NumParms != 1)
										{
											// only allow binding object member functions which have no parameters
											return false;
										}

										if (FProperty* ReturnProperty = Function->GetReturnProperty())
										{
											return CanBindProperty(ReturnProperty, {});
										}

										return false;
									});

								Args.OnCanBindToClass = FOnCanBindToClass::CreateLambda([](UClass* InClass)
									{
										return true;
									});

								Args.OnCanBindToSubObjectClass = FOnCanBindToSubObjectClass::CreateLambda([](UClass* InClass)
									{
										// CanBindToSubObjectClass does the opposite of what it's name says.  True means don't allow bindings
										// don't allow binding to any object propertoes (forcing use of thread safe functions to access objects)
										return true;
									});

								Args.OnCanAcceptPropertyOrChildrenWithBindingChain = FOnCanAcceptPropertyOrChildrenWithBindingChain::CreateLambda([](FProperty* InProperty, TConstArrayView<FBindingChainElement> BindingChain)
									{
										// Make only blueprint visible properties visible for binding.
										return true;// InProperty->HasAnyPropertyFlags(CPF_BlueprintVisible);
									});


								Args.OnAddBinding = FOnAddBinding::CreateLambda(
									[Parameter, TransactionObject, ContextClassOwner, VariableProvider, BindingChanged](FName InPropertyName, const TArray<FBindingChainElement>& InBindingChain)
									{
										// The first element is the context index, the second the variable, and any further
										// elements a path to a member of it.
										if (Parameter == nullptr || InBindingChain.Num() < 2)
										{
											return;
										}

										FUAFOutputPropertyBinding OutputBinding;
										if constexpr (bOutput)
										{
											TArray<FName> FieldPath;
											for (int32 Index = 2; Index < InBindingChain.Num(); ++Index)
											{
												FieldPath.Add(InBindingChain[Index].Field.GetFName());
											}
											OutputBinding = FUAFOutputPropertyBinding::Make(FAnimNextVariableReference::FromName(InBindingChain[1].Field.GetFName(), VariableProvider), FieldPath);
											// Reject before the transaction so a failed pick leaves the existing parameter alone.
											decltype(PropertyType::Output) Scratch;
											if (!FBindableOutputBase::SetResolvedBinding(decltype(PropertyType::Output)::StaticStruct(), Scratch, OutputBinding))
											{
												return;
											}
										}

										const FScopedTransaction Transaction(NSLOCTEXT("ContextPropertyWidget", "Change Property Binding", "Change Property Binding"));
										TransactionObject->Modify(true);

										if (!Parameter->GetPtr<PropertyType>())
										{
											Parameter->InitializeAs(PropertyType::StaticStruct());
										}

										PropertyType& Property = Parameter->GetMutable<PropertyType>();
										if constexpr (bOutput)
										{
											FBindableOutputBase::SetResolvedBinding(decltype(Property.Output)::StaticStruct(), Property.Output, OutputBinding);
										}
										else
										{
											FUAFPropertyBinding Binding;
											Binding.SourceVariable = FAnimNextVariableReference::FromName(InBindingChain[1].Field.GetFName(), VariableProvider);
											Binding.SourceType = InBindingChain.Num() > 2 ? EUAFBindingSourceType::SubProperty : EUAFBindingSourceType::Variable;
											for (int32 Index = 2; Index < InBindingChain.Num(); ++Index)
											{
												Binding.SubPropertyPath.AddPathSegment(InBindingChain[Index].Field.GetFName());
											}

											ApplyBoundType(Property.Value, FAnimNextParamType::FromProperty(CastField<FProperty>(InBindingChain.Last().Field.ToField())));
											Property.Value.SetBinding(MoveTemp(Binding));
										}
										TransactionObject->PostEditChange();

										// Columns whose row values are typed from the binding, such as the
										// Output Struct column, re-type them from here.
										if (BindingChanged)
										{
											BindingChanged();
										}
									});

								const IPropertyAccessEditor& PropertyAccessEditor = IModularFeatures::Get().GetModularFeature<IPropertyAccessEditor>("PropertyAccessEditor");

								// The picked property is turned into a by-name variable reference. Internal and Input
								// variables both resolve through the runtime chain.
								if (InternalStruct)
								{
									// These sections cause a crash in the menu system for some reason.  Temporarily disabling them JIRA: UE-391593
									// MenuBuilder.BeginSection(NAME_None, LOCTEXT("InternalVariablesSection", "Internal"));
									PropertyAccessEditor.FillPropertyMenu(MenuBuilder, Args, NAME_None, InternalStruct, BindingChain);
									// MenuBuilder.EndSection();
								}
								if (OutputStruct)
								{
									PropertyAccessEditor.FillPropertyMenu(MenuBuilder, Args, NAME_None, OutputStruct, BindingChain);
								}
								if (InputStruct && !bOutput)
								{
									// MenuBuilder.BeginSection(NAME_None, LOCTEXT("InputVariablesSection", "Input"));
									PropertyAccessEditor.FillPropertyMenu(MenuBuilder, Args, NAME_None, InputStruct, BindingChain);
									// MenuBuilder.EndSection();
								}

								if constexpr (!bOutput)
								{
									TArray<FRigVMGraphFunctionHeader> FunctionHeaders;
									GetBindableFunctions(SharedVariables, TargetType, TypeFilter, FunctionHeaders);
									if (FunctionHeaders.Num() > 0)
									{
										MenuBuilder.AddSubMenu(
											LOCTEXT("FunctionsSubMenu", "Functions"),
											LOCTEXT("FunctionsSubMenuTooltip", "Bind to the return value of a function"),
											FNewMenuDelegate::CreateLambda([FunctionHeaders = MoveTemp(FunctionHeaders), Parameter, TransactionObject, SharedVariables, BindingChanged](FMenuBuilder& FunctionMenuBuilder)
												{
													for (const FRigVMGraphFunctionHeader& Header : FunctionHeaders)
													{
														FunctionMenuBuilder.AddMenuEntry(
															FText::FromName(Header.Name),
															FText::FromString(Header.Description),
															FSlateIcon(FAppStyle::GetAppStyleSetName(), "GraphEditor.Function_16x"),
															FUIAction(FExecuteAction::CreateLambda([Header, Parameter, TransactionObject, SharedVariables, BindingChanged]()
																{
																	if (Parameter == nullptr)
																	{
																		return;
																	}

																	const FScopedTransaction Transaction(NSLOCTEXT("ContextPropertyWidget", "Change Property Binding", "Change Property Binding"));
																	TransactionObject->Modify(true);

																	if (!Parameter->GetPtr<PropertyType>())
																	{
																		Parameter->InitializeAs(PropertyType::StaticStruct());
																	}

																	FUAFPropertyBinding Binding;
																	Binding.SourceType = EUAFBindingSourceType::Function;
																	Binding.FunctionCall = FUAFFunctionCall(FAnimNextFunctionReference::FromHeader(Header, SharedVariables));

																	PropertyType& Property = Parameter->GetMutable<PropertyType>();
																	ApplyBoundType(Property.Value, UncookedOnly::BindingPropertyUtils::Validation::GetFunctionReturnType(Header));
																	Property.Value.SetBinding(MoveTemp(Binding));
																	TransactionObject->PostEditChange();

																	if (BindingChanged)
																	{
																		BindingChanged();
																	}
																})));
													}
												}));
									}
								}
							}
						));
				}
			}
		}
	}

	// Creates the menus for a parameter base type, using its read or write parameter type according to the binding rules
	template <typename ReadParameterType, typename WriteParameterType = void>
	void CreateUAFVariableMenusForBase(const UScriptStruct* ParameterBaseType, UObject* TransactionObject, const IHasContextClass* ContextClassOwner, FInstancedStruct* Parameter, FMenuBuilder& MenuBuilder, TFunction<void()> BindingChanged, UE::ChooserEditor::EChooserParameterAccess Access)
	{
		FVariableBindingRules Rules;
		if (!GetVariableBindingRules(ParameterBaseType, Access == UE::ChooserEditor::EChooserParameterAccess::Write, Rules))
		{
			return;
		}

		if constexpr (!std::is_void_v<WriteParameterType>)
		{
			if (Rules.bOutput)
			{
				CreateUAFVariableMenus<WriteParameterType>(Rules, TransactionObject, ContextClassOwner, Parameter, MenuBuilder, MoveTemp(BindingChanged));
				return;
			}
		}
		CreateUAFVariableMenus<ReadParameterType>(Rules, TransactionObject, ContextClassOwner, Parameter, MenuBuilder, MoveTemp(BindingChanged));
	}

	void CreateUAFFloatPropertyMenus(UObject* TransactionObject, const IHasContextClass* ContextClassOwner, FInstancedStruct* Parameter, FMenuBuilder& MenuBuilder, TFunction<void()> BindingChanged, UE::ChooserEditor::EChooserParameterAccess Access)
	{
		CreateUAFVariableMenusForBase<FFloatAnimProperty, FUAFFloatOutputParameter>(FChooserParameterFloatBase::StaticStruct(), TransactionObject, ContextClassOwner, Parameter, MenuBuilder, MoveTemp(BindingChanged), Access);
	}

	void CreateUAFNamePropertyMenus(UObject* TransactionObject, const IHasContextClass* ContextClassOwner, FInstancedStruct* Parameter, FMenuBuilder& MenuBuilder, TFunction<void()> BindingChanged, UE::ChooserEditor::EChooserParameterAccess Access)
	{
		CreateUAFVariableMenusForBase<FNameAnimProperty, FUAFNameOutputParameter>(FChooserParameterNameBase::StaticStruct(), TransactionObject, ContextClassOwner, Parameter, MenuBuilder, MoveTemp(BindingChanged), Access);
	}

	void CreateUAFBoolPropertyMenus(UObject* TransactionObject, const IHasContextClass* ContextClassOwner, FInstancedStruct* Parameter, FMenuBuilder& MenuBuilder, TFunction<void()> BindingChanged, UE::ChooserEditor::EChooserParameterAccess Access)
	{
		CreateUAFVariableMenusForBase<FBoolAnimProperty, FUAFBoolOutputParameter>(FChooserParameterBoolBase::StaticStruct(), TransactionObject, ContextClassOwner, Parameter, MenuBuilder, MoveTemp(BindingChanged), Access);
	}

	void CreateUAFEnumPropertyMenus(UObject* TransactionObject, const IHasContextClass* ContextClassOwner, FInstancedStruct* Parameter, FMenuBuilder& MenuBuilder, TFunction<void()> BindingChanged, UE::ChooserEditor::EChooserParameterAccess Access)
	{
		CreateUAFVariableMenusForBase<FEnumAnimProperty, FUAFEnumOutputParameter>(FChooserParameterEnumBase::StaticStruct(), TransactionObject, ContextClassOwner, Parameter, MenuBuilder, MoveTemp(BindingChanged), Access);
	}

	void CreateUAFObjectPropertyMenus(UObject* TransactionObject, const IHasContextClass* ContextClassOwner, FInstancedStruct* Parameter, FMenuBuilder& MenuBuilder, TFunction<void()> BindingChanged, UE::ChooserEditor::EChooserParameterAccess Access)
	{
		CreateUAFVariableMenusForBase<FObjectAnimProperty, FUAFObjectOutputParameter>(FChooserParameterObjectBase::StaticStruct(), TransactionObject, ContextClassOwner, Parameter, MenuBuilder, MoveTemp(BindingChanged), Access);
	}

	void CreateUAFGameplayTagPropertyMenus(UObject* TransactionObject, const IHasContextClass* ContextClassOwner, FInstancedStruct* Parameter, FMenuBuilder& MenuBuilder, TFunction<void()> BindingChanged, UE::ChooserEditor::EChooserParameterAccess Access)
	{
		CreateUAFVariableMenusForBase<FGameplayTagAnimProperty, FUAFGameplayTagOutputParameter>(FChooserParameterGameplayTagBase::StaticStruct(), TransactionObject, ContextClassOwner, Parameter, MenuBuilder, MoveTemp(BindingChanged), Access);
	}

	void CreateUAFGameplayTagQueryPropertyMenus(UObject* TransactionObject, const IHasContextClass* ContextClassOwner, FInstancedStruct* Parameter, FMenuBuilder& MenuBuilder, TFunction<void()> BindingChanged)
	{
		CreateUAFVariableMenusForBase<FGameplayTagQueryAnimProperty>(FChooserParameterGameplayTagQueryBase::StaticStruct(), TransactionObject, ContextClassOwner, Parameter, MenuBuilder, MoveTemp(BindingChanged), UE::ChooserEditor::EChooserParameterAccess::Read);
	}

	void CreateUAFStructPropertyMenus(UObject* TransactionObject, const IHasContextClass* ContextClassOwner, FInstancedStruct* Parameter, FMenuBuilder& MenuBuilder, TFunction<void()> BindingChanged)
	{
		CreateUAFVariableMenusForBase<FStructAnimProperty>(FChooserParameterStructBase::StaticStruct(), TransactionObject, ContextClassOwner, Parameter, MenuBuilder, MoveTemp(BindingChanged), UE::ChooserEditor::EChooserParameterAccess::Read);
	}

	void CreateUAFProxyTablePropertyMenus(UObject* TransactionObject, const IHasContextClass* ContextClassOwner, FInstancedStruct* Parameter, FMenuBuilder& MenuBuilder, TFunction<void()> BindingChanged)
	{
		CreateUAFVariableMenusForBase<FProxyTableAnimProperty>(FChooserParameterProxyTableBase::StaticStruct(), TransactionObject, ContextClassOwner, Parameter, MenuBuilder, MoveTemp(BindingChanged), UE::ChooserEditor::EChooserParameterAccess::Read);
	}

	void RegisterVariableMenus()
	{
		UE::ChooserEditor::FObjectChooserWidgetFactories::RegisterParameterMenuCreator(FChooserParameterFloatBase::StaticStruct(), CreateUAFFloatPropertyMenus);
		UE::ChooserEditor::FObjectChooserWidgetFactories::RegisterParameterMenuCreator(FChooserParameterNameBase::StaticStruct(), CreateUAFNamePropertyMenus);
		UE::ChooserEditor::FObjectChooserWidgetFactories::RegisterParameterMenuCreator(FChooserParameterBoolBase::StaticStruct(), CreateUAFBoolPropertyMenus);
		UE::ChooserEditor::FObjectChooserWidgetFactories::RegisterParameterMenuCreator(FChooserParameterEnumBase::StaticStruct(), CreateUAFEnumPropertyMenus);
		UE::ChooserEditor::FObjectChooserWidgetFactories::RegisterParameterMenuCreator(FChooserParameterObjectBase::StaticStruct(), CreateUAFObjectPropertyMenus);
		UE::ChooserEditor::FObjectChooserWidgetFactories::RegisterParameterMenuCreator(FChooserParameterGameplayTagBase::StaticStruct(), CreateUAFGameplayTagPropertyMenus);
		UE::ChooserEditor::FObjectChooserWidgetFactories::RegisterParameterMenuCreator(FChooserParameterGameplayTagQueryBase::StaticStruct(), CreateUAFGameplayTagQueryPropertyMenus);
		UE::ChooserEditor::FObjectChooserWidgetFactories::RegisterParameterMenuCreator(FChooserParameterStructBase::StaticStruct(), CreateUAFStructPropertyMenus);
		UE::ChooserEditor::FObjectChooserWidgetFactories::RegisterParameterMenuCreator(FChooserParameterProxyTableBase::StaticStruct(), CreateUAFProxyTablePropertyMenus);
	}
}

#undef LOCTEXT_NAMESPACE
