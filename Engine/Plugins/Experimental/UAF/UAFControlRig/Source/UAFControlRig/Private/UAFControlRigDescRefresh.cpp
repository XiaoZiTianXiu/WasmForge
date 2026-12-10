// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFControlRigDescRefresh.h"

#if WITH_EDITORONLY_DATA

#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFBindableUtils.h"
#include "ControlRigAssetReference.h"
#include "StructUtils/PropertyBag.h"
#include "ControlRigIOMapping.h"
#include "Param/ParamType.h"

namespace UE::UAF::ControlRig
{
	namespace Private
	{
		// Binding info for some RigVM property, binding struct and type. Arrays bind through FBindableContainer.
		struct FBindingTypeDesc
		{
			const UScriptStruct* BindingType = nullptr;
			FAnimNextParamType ValueType;

			bool IsValid() const { return BindingType != nullptr; }
		};

		static FBindingTypeDesc FindBindingPropertyType(const FProperty* SourceProperty)
		{
			const UScriptStruct* BindingType = BindableValue::FindBindableStructForProperty(SourceProperty);
			if (BindingType == nullptr)
			{
				// Binding type not supported
				return {};
			}

			return FBindingTypeDesc{ BindingType, FAnimNextParamType::FromProperty(SourceProperty) };
		}

		static bool IsBindingConstantModified(const UScriptStruct* BindingType, const FBindableValueBase& Binding, const FPropertyBagPropertyDesc& DefaultPropertyDesc, const uint8* DefaultValue)
		{
			if (BindingType == FBindableEnum::StaticStruct())
			{
				int64 DefaultIntValue = 0;
				if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(DefaultPropertyDesc.CachedProperty))
				{
					DefaultIntValue = EnumProperty->GetUnderlyingProperty()->GetSignedIntPropertyValue(DefaultValue);
				}
				else if (const FByteProperty* ByteProperty = CastField<FByteProperty>(DefaultPropertyDesc.CachedProperty))
				{
					DefaultIntValue = ByteProperty->GetSignedIntPropertyValue(DefaultValue);
				}
				return static_cast<const FBindableEnum&>(Binding).GetConstantValue() != static_cast<int32>(DefaultIntValue);
			}

			if (BindingType == FBindableStruct::StaticStruct())
			{
				const FInstancedStruct& ConstantValue = static_cast<const FBindableStruct&>(Binding).GetConstantValue();
				if (!ConstantValue.IsValid())
				{
					// An empty constant means the user never authored one
					return false;
				}

				const FStructProperty* DefaultProperty = CastField<FStructProperty>(DefaultPropertyDesc.CachedProperty);
				if (DefaultProperty == nullptr || ConstantValue.GetScriptStruct() != DefaultProperty->Struct)
				{
					return true;
				}
				return !DefaultProperty->Struct->CompareScriptStruct(ConstantValue.GetMemory(), DefaultValue, PPF_None);
			}

			if (BindingType == FBindableContainer::StaticStruct())
			{
				// The constant lives in a bag, not a ConstantValue property of the binding struct
				const FBindableContainer& Container = static_cast<const FBindableContainer&>(Binding);
				const FProperty* ValueProperty = Container.GetValueProperty();
				if (ValueProperty == nullptr || DefaultPropertyDesc.CachedProperty == nullptr || !ValueProperty->SameType(DefaultPropertyDesc.CachedProperty))
				{
					return false;
				}
				return !ValueProperty->Identical(Container.GetConstantValueMemory(), DefaultValue);
			}

			if (const FProperty* ConstantProperty = BindingType->FindPropertyByName(FName("ConstantValue")))
			{
				const uint8* ConstantValue = reinterpret_cast<const uint8*>(&Binding) + ConstantProperty->GetOffset_ForInternal();
				return !ConstantProperty->Identical(DefaultValue, ConstantValue);
			}

			return false;
		}

		static UScriptStruct* FindBindingPropertyType(ERigControlType ControlType)
		{
			switch (ControlType)
			{
			case ERigControlType::Bool:					return FBindableBool::StaticStruct();
			case ERigControlType::Float:				return FBindableFloat::StaticStruct();
			case ERigControlType::Integer:				return FBindableInt32::StaticStruct();
			case ERigControlType::Vector2D:				return FBindableVector::StaticStruct();
			case ERigControlType::Position:				return FBindableVector::StaticStruct();
			case ERigControlType::Scale:				return FBindableVector::StaticStruct();
			//case ERigControlType::Rotator:			return FBindableBool::StaticStruct();
			case ERigControlType::Transform:			return FBindableTransform::StaticStruct();
			case ERigControlType::TransformNoScale:		return FBindableTransform::StaticStruct();
			case ERigControlType::EulerTransform:		return FBindableTransform::StaticStruct();
			case ERigControlType::ScaleFloat:			return FBindableFloat::StaticStruct();
			default:
				// Binding type not supported
				return nullptr;
			}
		}
	}

	void RefreshDescBindings(const FDescRefreshTarget& Target)
	{
		Target.ExposedPropertyVariableNames.Empty();
		Target.ExposedPropertyControlNames.Empty();
		Target.ExposedPropertyControlTypes.Empty();

		if (!Target.ControlRigReference.IsValid())
		{
			Target.InputBindings.Reset();
			Target.InputDefaults.Reset();
			return;
		}

		TArray<FPropertyBagPropertyDesc> BindingProperties;
		TArray<FPropertyBagPropertyDesc> ValueProperties;

		const TArray<FRigVMExternalVariable> ExternalVariables = Target.ControlRigReference.GetExternalVariables();
		TSet<FName> NewBindings;

		// Add input variables
		for (const FRigVMExternalVariable& ExternalVariable : ExternalVariables)
		{
			if (!ExternalVariable.IsPublic())
			{
				continue;
			}

			if (ExternalVariable.IsReadOnly())
			{
				continue;
			}

			// A mutable public variable
			if (ExternalVariable.GetMemory() == nullptr)
			{
				// Ignore variables with no memory
				continue;
			}

			const Private::FBindingTypeDesc BindingTypeDesc = Private::FindBindingPropertyType(ExternalVariable.GetProperty());
			if (BindingTypeDesc.IsValid())
			{
				// This binding type is supported
				const UScriptStruct* BindingType = BindingTypeDesc.BindingType;
				const FName ExternalVariableName = FInstancedPropertyBag::SanitizePropertyName(ExternalVariable.GetName());

				bool bIsNew = true;
				if (const FPropertyBagPropertyDesc* OldPropertyDesc = Target.InputBindings.FindPropertyDescByName(ExternalVariableName))
				{
					if (OldPropertyDesc->ValueTypeObject == BindingType)
					{
						// This is an old property, retain it
						BindingProperties.Add(*OldPropertyDesc);
						bIsNew = false;

						TValueOrError<FBindableValueBase*, EPropertyBagResult> BindingStruct = Target.InputBindings.GetValueStruct<FBindableValueBase>(*OldPropertyDesc);
						checkf(BindingStruct.HasValue(), TEXT("Failed to fetch bindable struct. [EPropertyBagResult: %d]"), (int32)BindingStruct.GetError());

						FBindableValueBase* Binding = BindingStruct.GetValue();

						// Refresh the underlying enum/struct/object type before judging the constant below.
						// If the internal type changed, don't mark as exposed as we will use the enum default value.
						const bool bValueTypeChanged = BindableValue::ConfigureBindableForType(*Binding, BindingType, BindingTypeDesc.ValueType);

						// The old defaults can't judge a retyped constant, but external variable defaults are always empty.
						if (BindingType == FBindableContainer::StaticStruct())
						{
							const FBindableContainer* Container = static_cast<const FBindableContainer*>(Binding);
							const FProperty* ValueProperty = Container->GetValueProperty();
							if (bValueTypeChanged && !Binding->HasBinding() && ValueProperty && !ValueProperty->Identical(Container->GetConstantValueMemory(), nullptr))
							{
								Target.ExposedPropertyVariableNames.Add(ExternalVariable.GetName());
							}
						}

						if (Binding->HasBinding())
						{
							// This binding is set, it'll override UAF variable mappings within the ControlRig
							Target.ExposedPropertyVariableNames.Add(ExternalVariable.GetName());
						}
						else if (!bValueTypeChanged)
						{
							if (const FPropertyBagPropertyDesc* InputDefaultPropertyDesc = Target.InputDefaults.FindPropertyDescByName(ExternalVariableName))
							{
								FConstStructView InputDefaultsView = Target.InputDefaults.GetValue();
								const uint8* DefaultValue = InputDefaultsView.GetMemory() + InputDefaultPropertyDesc->CachedProperty->GetOffset_ForInternal();

								if (Private::IsBindingConstantModified(BindingType, *Binding, *InputDefaultPropertyDesc, DefaultValue))
								{
									// This binding constant value is set, it'll override UAF variable mappings within the ControlRig
									Target.ExposedPropertyVariableNames.Add(ExternalVariable.GetName());
								}
							}
						}
					}
				}

				if (bIsNew)
				{
					BindingProperties.Add(FPropertyBagPropertyDesc(ExternalVariableName, EPropertyBagPropertyType::Struct, BindingType));
					NewBindings.Add(ExternalVariableName);
				}

				const FAnimNextParamType& InputValueType = BindingTypeDesc.ValueType;
				ValueProperties.Add(FPropertyBagPropertyDesc(ExternalVariableName, InputValueType.GetContainerType(), InputValueType.GetValueType(), InputValueType.GetValueTypeObject()));
			}
		}

		// Add controls
		const bool bForEdGraph = false;	// We need to use ExportText because we'll import it back

		FControlRigIOMapping::FRigControlsData RigControlsData;
		const TArray<FControlRigIOMapping::FControlsInfo>& Controls = RigControlsData.GetControls(Target.ControlRigReference, Target.PreviewSkeleton, bForEdGraph);
		for (const FControlRigIOMapping::FControlsInfo& Control : Controls)
		{
			if (UScriptStruct* BindingType = Private::FindBindingPropertyType(Control.ControlType))
			{
				// This binding type is supported
				const FName ControlName = FInstancedPropertyBag::SanitizePropertyName(Control.Name);

				bool bIsNew = true;
				if (const FPropertyBagPropertyDesc* OldPropertyDesc = Target.InputBindings.FindPropertyDescByName(ControlName))
				{
					if (OldPropertyDesc->ValueTypeObject == BindingType)
					{
						// This is an old property, retain it
						BindingProperties.Add(*OldPropertyDesc);
						bIsNew = false;

						TValueOrError<FBindableValueBase*, EPropertyBagResult> BindingStruct = Target.InputBindings.GetValueStruct<FBindableValueBase>(*OldPropertyDesc);
						checkf(BindingStruct.HasValue(), TEXT("Failed to fetch bindable struct. [EPropertyBagResult: %d]"), (int32)BindingStruct.GetError());

						const FBindableValueBase* Binding = BindingStruct.GetValue();
						if (Binding->HasBinding())
						{
							// This binding is set
							Target.ExposedPropertyControlNames.Add(Control.Name);
							Target.ExposedPropertyControlTypes.Add(Control.ControlType);
						}
						else if (const FPropertyBagPropertyDesc* InputDefaultPropertyDesc = Target.InputDefaults.FindPropertyDescByName(ControlName))
						{
							FConstStructView InputDefaultsView = Target.InputDefaults.GetValue();
							const uint8* DefaultValue = InputDefaultsView.GetMemory() + InputDefaultPropertyDesc->CachedProperty->GetOffset_ForInternal();

							if (Private::IsBindingConstantModified(BindingType, *Binding, *InputDefaultPropertyDesc, DefaultValue))
							{
								// This binding constant value is set
								Target.ExposedPropertyControlNames.Add(Control.Name);
								Target.ExposedPropertyControlTypes.Add(Control.ControlType);
							}
						}
					}
				}

				// Controls only produce fixed-type bindables, UStruct / UEnum / UClass / etc is needed to resolve.
				const FBindableValueBase* BindableValueObject = nullptr;
				const FAnimNextParamType ControlValueType = FBindableValueBase::GetBindableValueType(BindingType, BindableValueObject);
				if (ControlValueType.IsValid())
				{
					if (bIsNew)
					{
						BindingProperties.Add(FPropertyBagPropertyDesc(ControlName, EPropertyBagPropertyType::Struct, BindingType));
						NewBindings.Add(ControlName);
					}

					ValueProperties.Add(FPropertyBagPropertyDesc(ControlName, ControlValueType.GetValueType(), ControlValueType.GetValueTypeObject()));
				}
			}
		}

		// Create a new property bag and copy over our old values
		FInstancedPropertyBag NewInputs;
		NewInputs.AddProperties(BindingProperties);

		Target.InputBindings.MigrateToNewBagInstance(NewInputs);

		Target.InputDefaults.Reset();
		Target.InputDefaults.AddProperties(ValueProperties);

		// Initialize our default values
		// For external variables, we cannot retrieve their default value from ControlRig, for them, use the default value of their property type
		// For controls, we have their default value
		// The default value is used to detect when a binding is edited (above) and if the binding evaluation fails
		{
			FStructView InputBindingsView = Target.InputBindings.GetMutableValue();
			FStructView InputValuesView = Target.InputDefaults.GetMutableValue();

			for (const FRigVMExternalVariable& ExternalVariable : ExternalVariables)
			{
				if (!ExternalVariable.IsPublic())
				{
					continue;
				}

				if (ExternalVariable.IsReadOnly())
				{
					continue;
				}

				// A mutable public variable
				if (ExternalVariable.GetMemory() == nullptr)
				{
					// Ignore variables with no memory
					continue;
				}

				const FProperty* ExternalVariableProperty = ExternalVariable.GetProperty();
				const Private::FBindingTypeDesc BindingTypeDesc = Private::FindBindingPropertyType(ExternalVariableProperty);
				if (BindingTypeDesc.IsValid())
				{
					const UScriptStruct* BindingType = BindingTypeDesc.BindingType;
					const FName ExternalVariableName = FInstancedPropertyBag::SanitizePropertyName(ExternalVariable.GetName());

					if (BindingType == FBindableEnum::StaticStruct() || BindingType == FBindableStruct::StaticStruct() || BindingType == FBindableObject::StaticStruct()
						|| BindingType == FBindableContainer::StaticStruct())
					{
						// Enum, struct, object and array bindables carry a value type, which can change without the binding struct changing.
						if (const FPropertyBagPropertyDesc* PropertyDesc = Target.InputBindings.FindPropertyDescByName(ExternalVariableName))
						{
							uint8* BindingValue = InputBindingsView.GetMemory() + PropertyDesc->CachedProperty->GetOffset_ForInternal();
							BindableValue::ConfigureBindableForType(*reinterpret_cast<FBindableValueBase*>(BindingValue), BindingType, BindingTypeDesc.ValueType);
						}
					}
					else
					{
						// Primitive / POD. Refresh default value path.
						if (NewBindings.Contains(ExternalVariableName))
						{
							if (const FPropertyBagPropertyDesc* PropertyDesc = Target.InputBindings.FindPropertyDescByName(ExternalVariableName))
							{
								uint8* BindingValue = InputBindingsView.GetMemory() + PropertyDesc->CachedProperty->GetOffset_ForInternal();
								if (const FProperty* ConstantProperty = BindingType->FindPropertyByName(FName("ConstantValue")))
								{
									uint8* ConstantValue = BindingValue + ConstantProperty->GetOffset_ForInternal();
									ExternalVariableProperty->InitializeValue(ConstantValue);
								}
							}
						}

						// Set the default value for cached properties
						if (const FPropertyBagPropertyDesc* PropertyDesc = Target.InputDefaults.FindPropertyDescByName(ExternalVariableName))
						{
							uint8* InputValue = InputValuesView.GetMemory() + PropertyDesc->CachedProperty->GetOffset_ForInternal();
							ExternalVariableProperty->InitializeValue(InputValue);
						}
					}
				}
			}

			for (const FControlRigIOMapping::FControlsInfo& Control : Controls)
			{
				if (UScriptStruct* BindingType = Private::FindBindingPropertyType(Control.ControlType))
				{
					const FName ControlName = FInstancedPropertyBag::SanitizePropertyName(Control.Name);

					// Set the default value in our binding if its new
					if (NewBindings.Contains(ControlName))
					{
						if (const FPropertyBagPropertyDesc* PropertyDesc = Target.InputBindings.FindPropertyDescByName(ControlName))
						{
							uint8* BindingValue = InputBindingsView.GetMemory() + PropertyDesc->CachedProperty->GetOffset_ForInternal();
							if (const FProperty* ConstantProperty = BindingType->FindPropertyByName(FName("ConstantValue")))
							{
								uint8* ConstantValue = BindingValue + ConstantProperty->GetOffset_ForInternal();
								ConstantProperty->ImportText_Direct(*Control.DefaultValue, ConstantValue, nullptr, PPF_None);
							}
						}
					}

					// Set the default value for cached properties
					if (const FPropertyBagPropertyDesc* PropertyDesc = Target.InputDefaults.FindPropertyDescByName(ControlName))
					{
						uint8* InputValue = InputValuesView.GetMemory() + PropertyDesc->CachedProperty->GetOffset_ForInternal();
						PropertyDesc->CachedProperty->ImportText_Direct(*Control.DefaultValue, InputValue, nullptr, PPF_None);
					}
				}
			}
		}
	}
}

#endif // WITH_EDITORONLY_DATA
