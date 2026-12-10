// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCO/CustomizableObjectParameters.h"

#include "Animation/AnimInstance.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Texture.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "MuCO/CustomizableObject.h"
#include "MuCO/CustomizableObjectExternalAssetCollector.h"
#include "MuCO/CustomizableObjectInstanceDescriptor.h"
#include "MuCO/CustomizableObjectPrivate.h"
#include "MuCO/DescriptorWrapper.h"
#include "MuCO/MutablePrimitiveTypeUtils.h"
#include "MuCO/MutableProjectorTypeUtils.h"
#include "MuR/Model.h"
#include "StructUtils/InstancedStruct.h"


TAutoConsoleVariable<bool> CVarMutableFixExternalTypesGarbageCollected(
	TEXT("Mutable.FixExternalTypesGarbageCollected"),
	true,
	TEXT("If true apply the fix."));


namespace
{
	/** Returns nullptr if the descriptor has no value and the default value of the model must be used. */
	template<typename WrapperType>
	const typename WrapperType::ValueType* FindValue(const TMap<FString, WrapperType>& Parameters, const UE::Mutable::Private::FParameterDesc& ParameterDesc)
	{
		const WrapperType* Parameter = Parameters.Find(ParameterDesc.Name);
		return Parameter ? &Parameter->Value : nullptr;
	}


	bool IsExternalTypeValueCompatible(const FInstancedStruct& Value, const FInstancedStruct* DefaultValue)
	{
		return !Value.IsValid() || (DefaultValue && Value.GetScriptStruct()->IsChildOf(DefaultValue->GetScriptStruct()));
	}


	/** Logs the parameter if it does not exist in the Customizable Object or its type does not match. */
	void LogMismatchedParameter(const UCustomizableObject& CustomizableObject, const FString& ParamName, const EMutableParameterType Type)
	{
		const int32 ParameterIndexInObject = CustomizableObject.GetPrivate()->FindParameter(ParamName);
		if (ParameterIndexInObject == INDEX_NONE)
		{
			UE_LOGF(LogMutable, Warning, "Parameter [%ls] does not exist in Customizable Object [%ls]. Its value will be ignored.",
				*ParamName, *CustomizableObject.GetName());
			return;
		}

		const EMutableParameterType ObjectType = CustomizableObject.GetPrivate()->GetParameterType(ParameterIndexInObject);
		if (ObjectType != Type)
		{
			UE_LOGF(LogMutable, Warning, "Parameter [%ls] in Customizable Object [%ls] is of type [%ls] but was set as [%ls]. Its value will be ignored.",
				*ParamName, *CustomizableObject.GetName(), *UEnum::GetValueAsString(ObjectType), *UEnum::GetValueAsString(Type));
		}
	}
}


namespace
{
	TStrongObjectPtr<UDescriptorWrapper> MakeDescriptorWrapper(const FCustomizableObjectInstanceDescriptor& Descriptor)
	{
		check(IsInGameThread());

		TStrongObjectPtr<UDescriptorWrapper> Wrapper(NewObject<UDescriptorWrapper>());
		Wrapper->Descriptor = Descriptor;
		return Wrapper;
	}
}


FCustomizableObjectParameters::FCustomizableObjectParameters(const FCustomizableObjectInstanceDescriptor& InDescriptor, const TSharedPtr<const UE::Mutable::Private::FModel>& InModel)
	: FCustomizableObjectParameters(MakeDescriptorWrapper(InDescriptor), InModel)
{
}


FCustomizableObjectParameters::FCustomizableObjectParameters(const TStrongObjectPtr<UDescriptorWrapper>& InDescriptor, const TSharedPtr<const UE::Mutable::Private::FModel>& InModel)
	: FParameters(InModel)
	, Descriptor(InDescriptor)
{
	check(IsInGameThread());
	check(Descriptor);

	// Setting parameters does not validate them against the Customizable Object, so they are validated here.
	const FCustomizableObjectInstanceDescriptor& InstanceDescriptor = Descriptor->Descriptor;
	const UCustomizableObject* CustomizableObject = InstanceDescriptor.GetCustomizableObject();

	const int32 NumParameters = InstanceDescriptor.BoolParameterValues.Num() +
		InstanceDescriptor.IntParameterValues.Num() +
		InstanceDescriptor.FloatParameterValues.Num() +
		InstanceDescriptor.TextureParameterValues.Num() +
		InstanceDescriptor.SkeletalMeshParameterValues.Num() +
		InstanceDescriptor.AnimClassParameterValues.Num() +
		InstanceDescriptor.MaterialParameterValues.Num() +
		InstanceDescriptor.VectorParameterValues.Num() +
		InstanceDescriptor.ProjectorParameterValues.Num() +
		InstanceDescriptor.TransformParameterValues.Num() +
		InstanceDescriptor.PrimitiveParameterValues.Num() +
		InstanceDescriptor.ExternalTypeParameterValues.Num();

	int32 NumFoundParameters = 0;

	const UE::Mutable::Private::FProgram& Program = Model->GetProgram();

	for (int32 ParamIndex = 0; ParamIndex < Program.Parameters.Num(); ++ParamIndex)
	{
		// The remaining parameters of the model have no value in the descriptor.
		if (NumFoundParameters == NumParameters)
		{
			break;
		}

		const UE::Mutable::Private::FParameterDesc& ParameterDesc = Program.Parameters[ParamIndex];

		switch (ParameterDesc.Type)
		{
		case UE::Mutable::Private::EParameterType::Bool:
			if (InstanceDescriptor.BoolParameterValues.Contains(ParameterDesc.Name))
			{
				++NumFoundParameters;
			}
			break;

		case UE::Mutable::Private::EParameterType::Int:
			if (const FMutableIntParameterValues* IntParameter = InstanceDescriptor.IntParameterValues.Find(ParameterDesc.Name))
			{
				++NumFoundParameters;

				const FString& Option = IntParameter->Value;

				// Empty means the option was never set, so the default option is used.
				if (!Option.IsEmpty() && Option != TEXT("None"))
				{
					const bool bIsValidOption = ParameterDesc.PossibleValues.ContainsByPredicate([&Option](const UE::Mutable::Private::FParameterDesc::FIntValueDesc& PossibleValue)
					{
						return PossibleValue.Name == Option;
					});

					if (!bIsValidOption)
					{
						const FString AvailableOptions = FString::JoinBy(ParameterDesc.PossibleValues, TEXT(", "), [](const UE::Mutable::Private::FParameterDesc::FIntValueDesc& PossibleValue)
						{
							return PossibleValue.Name;
						});

						UE_LOGF(LogMutable, Warning, "Parameter [%ls] in Customizable Object [%ls] has the invalid value [%ls]. Correct values=[%ls].",
							*ParameterDesc.Name, *GetNameSafe(CustomizableObject), *Option, *AvailableOptions);
					}
				}
			}
			break;

		case UE::Mutable::Private::EParameterType::Float:
			if (InstanceDescriptor.FloatParameterValues.Contains(ParameterDesc.Name))
			{
				++NumFoundParameters;
			}
			break;

		case UE::Mutable::Private::EParameterType::Color:
			if (InstanceDescriptor.VectorParameterValues.Contains(ParameterDesc.Name))
			{
				++NumFoundParameters;
			}
			break;

		case UE::Mutable::Private::EParameterType::Matrix:
			if (InstanceDescriptor.TransformParameterValues.Contains(ParameterDesc.Name))
			{
				++NumFoundParameters;
			}
			break;

		case UE::Mutable::Private::EParameterType::Projector:
			if (const FMutableProjectorParameterValues* ProjectorParameter = InstanceDescriptor.ProjectorParameterValues.Find(ParameterDesc.Name))
			{
				++NumFoundParameters;

				const ECustomizableObjectProjectorType ProjectionType = ProjectorUtils::GetEquivalentProjectorType(ParameterDesc.DefaultValue.Get<UE::Mutable::Private::FParamProjectorType>().Get().type);

				if (ProjectorParameter->Value.ProjectionType != ProjectionType)
				{
					UE_LOGF(LogMutable, Warning, "Projector [%ls] in Customizable Object [%ls] was set with a different Projection type. Changing the Projection type is not allowed once the CO has been compiled. In order to change it update the CO Projector Parameter settings and recompile the CO.",
						*ParameterDesc.Name, *GetNameSafe(CustomizableObject));
				}
			}
			break;

		case UE::Mutable::Private::EParameterType::Texture:
			if (InstanceDescriptor.TextureParameterValues.Contains(ParameterDesc.Name))
			{
				++NumFoundParameters;
			}
			break;

		case UE::Mutable::Private::EParameterType::SkeletalMesh:
			if (InstanceDescriptor.SkeletalMeshParameterValues.Contains(ParameterDesc.Name))
			{
				++NumFoundParameters;
			}
			break;

		case UE::Mutable::Private::EParameterType::AnimClass:
			if (InstanceDescriptor.AnimClassParameterValues.Contains(ParameterDesc.Name))
			{
				++NumFoundParameters;
			}
			break;

		case UE::Mutable::Private::EParameterType::Material:
			if (InstanceDescriptor.MaterialParameterValues.Contains(ParameterDesc.Name))
			{
				++NumFoundParameters;
			}
			break;

		case UE::Mutable::Private::EParameterType::InstancedStruct:
			if (const FMutableExternalTypeParameterValues* ExternalTypeParameter = InstanceDescriptor.ExternalTypeParameterValues.Find(ParameterDesc.Name))
			{
				++NumFoundParameters;

				const FInstancedStruct* DefaultValue = ParameterDesc.DefaultValue.Get<UE::Mutable::Private::FParamInstancedStructType>().Get();

				if (!IsExternalTypeValueCompatible(ExternalTypeParameter->Value, DefaultValue))
				{
					UE_LOGF(LogMutable, Error, "External Parameter [%ls] in Customizable Object [%ls] has an incorrect type. Its value will be ignored.",
						*ParameterDesc.Name, *GetNameSafe(CustomizableObject));
					break;
				}

				// Copied once here, in the game thread, since collecting the objects runs user code that may access UObjects.
				UE::Mutable::Private::TManagedRef<const FInstancedStruct> Managed = UE::Mutable::Private::MakeManaged<const FInstancedStruct>(ExternalTypeParameter->Value);

				if (CVarMutableFixExternalTypesGarbageCollected.GetValueOnGameThread())
				{
					if (const FCustomizableObjectExternalAssetCollector* AssetCollector = Managed->GetPtr<FCustomizableObjectExternalAssetCollector>())
					{
						AssetCollector->CollectObjects();
					}
				}

				InstancedStructValues.Add(ParamIndex, Managed);
			}
			break;

		case UE::Mutable::Private::EParameterType::Primitive:
			if (InstanceDescriptor.PrimitiveParameterValues.Contains(ParameterDesc.Name))
			{
				++NumFoundParameters;
			}
			break;

		default:
			break;
		}
	}

	// Only look for the parameters that do not exist or have a different type if any of them has not been found.
	if (CustomizableObject && NumFoundParameters != NumParameters)
	{
		for (const TPair<FString, FMutableBoolParameterValues>& BoolParameter : InstanceDescriptor.BoolParameterValues)
		{
			LogMismatchedParameter(*CustomizableObject, BoolParameter.Key, EMutableParameterType::Bool);
		}

		for (const TPair<FString, FMutableIntParameterValues>& IntParameter : InstanceDescriptor.IntParameterValues)
		{
			LogMismatchedParameter(*CustomizableObject, IntParameter.Key, EMutableParameterType::Enum);
		}

		for (const TPair<FString, FMutableFloatParameterValues>& FloatParameter : InstanceDescriptor.FloatParameterValues)
		{
			LogMismatchedParameter(*CustomizableObject, FloatParameter.Key, EMutableParameterType::Float);
		}

		for (const TPair<FString, FMutableTextureParameterValues>& TextureParameter : InstanceDescriptor.TextureParameterValues)
		{
			LogMismatchedParameter(*CustomizableObject, TextureParameter.Key, EMutableParameterType::Texture);
		}

		for (const TPair<FString, FMutableSkeletalMeshParameterValues>& SkeletalMeshParameter : InstanceDescriptor.SkeletalMeshParameterValues)
		{
			LogMismatchedParameter(*CustomizableObject, SkeletalMeshParameter.Key, EMutableParameterType::SkeletalMesh);
		}

		for (const TPair<FString, FMutableAnimClassParameterValues>& AnimClassParameter : InstanceDescriptor.AnimClassParameterValues)
		{
			LogMismatchedParameter(*CustomizableObject, AnimClassParameter.Key, EMutableParameterType::AnimClass);
		}

		for (const TPair<FString, FMutableMaterialParameterValues>& MaterialParameter : InstanceDescriptor.MaterialParameterValues)
		{
			LogMismatchedParameter(*CustomizableObject, MaterialParameter.Key, EMutableParameterType::Material);
		}

		for (const TPair<FString, FMutableVectorParameterValues>& VectorParameter : InstanceDescriptor.VectorParameterValues)
		{
			LogMismatchedParameter(*CustomizableObject, VectorParameter.Key, EMutableParameterType::Color);
		}

		for (const TPair<FString, FMutableProjectorParameterValues>& ProjectorParameter : InstanceDescriptor.ProjectorParameterValues)
		{
			LogMismatchedParameter(*CustomizableObject, ProjectorParameter.Key, EMutableParameterType::Projector);
		}

		for (const TPair<FString, FMutableTransformParameterValues>& TransformParameter : InstanceDescriptor.TransformParameterValues)
		{
			LogMismatchedParameter(*CustomizableObject, TransformParameter.Key, EMutableParameterType::Transform);
		}

		for (const TPair<FString, FMutablePrimitiveParameterValues>& PrimitiveParameter : InstanceDescriptor.PrimitiveParameterValues)
		{
			LogMismatchedParameter(*CustomizableObject, PrimitiveParameter.Key, EMutableParameterType::Primitive);
		}

		for (const TPair<FString, FMutableExternalTypeParameterValues>& ExternalTypeParameter : InstanceDescriptor.ExternalTypeParameterValues)
		{
			LogMismatchedParameter(*CustomizableObject, ExternalTypeParameter.Key, EMutableParameterType::InstancedStruct);
		}
	}
}


bool FCustomizableObjectParameters::GetBoolValue(int32 Index) const
{
	const UE::Mutable::Private::FProgram& Program = Model->GetProgram();
	const UE::Mutable::Private::FParameterDesc& ParameterDesc = Program.Parameters[Index];
	check(ParameterDesc.Type == UE::Mutable::Private::EParameterType::Bool);

	if (const bool* Value = FindValue(Descriptor->Descriptor.BoolParameterValues, ParameterDesc))
	{
		return *Value;
	}

	return ParameterDesc.DefaultValue.Get<UE::Mutable::Private::FParamBoolType>();
}


int32 FCustomizableObjectParameters::GetIntValue(int32 Index) const
{
	const UE::Mutable::Private::FProgram& Program = Model->GetProgram();
	const UE::Mutable::Private::FParameterDesc& ParameterDesc = Program.Parameters[Index];
	check(ParameterDesc.Type == UE::Mutable::Private::EParameterType::Int);

	const FString* ValueName = FindValue(Descriptor->Descriptor.IntParameterValues, ParameterDesc);
	if (!ValueName)
	{
		return ParameterDesc.DefaultValue.Get<UE::Mutable::Private::FParamIntType>();
	}

	for (const UE::Mutable::Private::FParameterDesc::FIntValueDesc& PossibleValue : ParameterDesc.PossibleValues)
	{
		if (PossibleValue.Name == *ValueName)
		{
			return PossibleValue.Value;
		}
	}

	// Unknown options, including unset ones, use the default value of the model.
	return ParameterDesc.DefaultValue.Get<UE::Mutable::Private::FParamIntType>();
}


float FCustomizableObjectParameters::GetFloatValue(int32 Index) const
{
	const UE::Mutable::Private::FProgram& Program = Model->GetProgram();
	const UE::Mutable::Private::FParameterDesc& ParameterDesc = Program.Parameters[Index];
	check(ParameterDesc.Type == UE::Mutable::Private::EParameterType::Float);

	if (const float* Value = FindValue(Descriptor->Descriptor.FloatParameterValues, ParameterDesc))
	{
		return *Value;
	}

	return ParameterDesc.DefaultValue.Get<UE::Mutable::Private::FParamFloatType>();
}


void FCustomizableObjectParameters::GetColorValue(int32 Index, FVector4f& OutColor) const
{
	const UE::Mutable::Private::FProgram& Program = Model->GetProgram();
	const UE::Mutable::Private::FParameterDesc& ParameterDesc = Program.Parameters[Index];
	check(ParameterDesc.Type == UE::Mutable::Private::EParameterType::Color);

	if (const FLinearColor* Value = FindValue(Descriptor->Descriptor.VectorParameterValues, ParameterDesc))
	{
		OutColor = *Value;
		return;
	}

	OutColor = ParameterDesc.DefaultValue.Get<UE::Mutable::Private::FParamColorType>();
}


UE::Mutable::Private::FProjector FCustomizableObjectParameters::GetProjectorValue(int32 Index) const
{
	const UE::Mutable::Private::FProgram& Program = Model->GetProgram();
	const UE::Mutable::Private::FParameterDesc& ParameterDesc = Program.Parameters[Index];
	check(ParameterDesc.Type == UE::Mutable::Private::EParameterType::Projector);

	// The projection type can not be changed by the instance, it is always the one of the model.
	UE::Mutable::Private::FProjector Result = ParameterDesc.DefaultValue.Get<UE::Mutable::Private::FParamProjectorType>().Get();

	const FCustomizableObjectProjector* Value = FindValue(Descriptor->Descriptor.ProjectorParameterValues, ParameterDesc);
	if (!Value)
	{
		return Result;
	}

	switch (Result.type)
	{
	case UE::Mutable::Private::EProjectorType::Planar:
	case UE::Mutable::Private::EProjectorType::Wrapping:
		Result.position = Value->Position;
		Result.direction = Value->Direction;
		Result.up = Value->Up;
		Result.scale = Value->Scale;
		Result.projectionAngle = Value->Angle;
		break;

	case UE::Mutable::Private::EProjectorType::Cylindrical:
	{
		// Apply strange swizzle for scales
		// TODO: try to avoid this
		const float Radius = FMath::Abs(Value->Scale[0] / 2.0f);
		const float Height = Value->Scale[2];

		Result.position = Value->Position;
		Result.direction = -Value->Direction;
		Result.up = -Value->Up;
		Result.scale = FVector3f(-Height, Radius, Radius);
		Result.projectionAngle = Value->Angle;
		break;
	}

	default:
		check(false); // Not implemented.
	}

	return Result;
}


TSoftObjectPtr<UObject> FCustomizableObjectParameters::GetSoftObjectValue(int32 Index) const
{
	const UE::Mutable::Private::FProgram& Program = Model->GetProgram();
	const UE::Mutable::Private::FParameterDesc& ParameterDesc = Program.Parameters[Index];
	check(UE::Mutable::Private::IsSoftObjectParameterType(ParameterDesc.Type));

	const FCustomizableObjectInstanceDescriptor& InstanceDescriptor = Descriptor->Descriptor;

	switch (ParameterDesc.Type)
	{
	case UE::Mutable::Private::EParameterType::Texture:
		if (const TObjectPtr<UTexture>* Value = FindValue(InstanceDescriptor.TextureParameterValues, ParameterDesc))
		{
			return TSoftObjectPtr<UObject>(Value->Get());
		}
		break;

	case UE::Mutable::Private::EParameterType::SkeletalMesh:
		if (const TObjectPtr<USkeletalMesh>* Value = FindValue(InstanceDescriptor.SkeletalMeshParameterValues, ParameterDesc))
		{
			return TSoftObjectPtr<UObject>(Value->Get());
		}
		break;

	case UE::Mutable::Private::EParameterType::Material:
		if (const TObjectPtr<UMaterialInterface>* Value = FindValue(InstanceDescriptor.MaterialParameterValues, ParameterDesc))
		{
			return TSoftObjectPtr<UObject>(Value->Get());
		}
		break;

	case UE::Mutable::Private::EParameterType::AnimClass:
		if (const TSubclassOf<UAnimInstance>* Value = FindValue(InstanceDescriptor.AnimClassParameterValues, ParameterDesc))
		{
			return TSoftObjectPtr<UObject>(Value->Get());
		}
		break;

	default:
		break;
	}

	return ParameterDesc.DefaultValue.Get<UE::Mutable::Private::FParamSoftObjectType>();
}


void FCustomizableObjectParameters::GetStringValue(int32 Index, FString& OutValue) const
{
	const UE::Mutable::Private::FProgram& Program = Model->GetProgram();
	const UE::Mutable::Private::FParameterDesc& ParameterDesc = Program.Parameters[Index];
	check(ParameterDesc.Type == UE::Mutable::Private::EParameterType::String);

	// Instance descriptors do not have string parameters.
	OutValue = ParameterDesc.DefaultValue.Get<UE::Mutable::Private::FParamStringType>().Get();
}


void FCustomizableObjectParameters::GetMatrixValue(int32 Index, FMatrix44f& OutValue) const
{
	const UE::Mutable::Private::FProgram& Program = Model->GetProgram();
	const UE::Mutable::Private::FParameterDesc& ParameterDesc = Program.Parameters[Index];
	check(ParameterDesc.Type == UE::Mutable::Private::EParameterType::Matrix);

	if (const FTransform* Value = FindValue(Descriptor->Descriptor.TransformParameterValues, ParameterDesc))
	{
		OutValue = FMatrix44f(Value->ToMatrixWithScale());
		return;
	}

	OutValue = ParameterDesc.DefaultValue.Get<UE::Mutable::Private::FParamMatrixType>().Get();
}


UE::Mutable::Private::TManagedPtr<const FInstancedStruct> FCustomizableObjectParameters::GetInstancedStructValue(int32 Index) const
{
	const UE::Mutable::Private::FProgram& Program = Model->GetProgram();
	const UE::Mutable::Private::FParameterDesc& ParameterDesc = Program.Parameters[Index];
	check(ParameterDesc.Type == UE::Mutable::Private::EParameterType::InstancedStruct);

	// Compatible values were copied in the constructor.
	if (const UE::Mutable::Private::TManagedPtr<const FInstancedStruct>* Value = InstancedStructValues.Find(Index))
	{
		return *Value;
	}

	return ParameterDesc.DefaultValue.Get<UE::Mutable::Private::FParamInstancedStructType>();
}


void FCustomizableObjectParameters::GetPrimitiveValue(int32 Index, UE::Mutable::Private::FPrimitiveExpr& OutValue) const
{
	const UE::Mutable::Private::FProgram& Program = Model->GetProgram();
	const UE::Mutable::Private::FParameterDesc& ParameterDesc = Program.Parameters[Index];
	check(ParameterDesc.Type == UE::Mutable::Private::EParameterType::Primitive);

	// An unset value keeps the default value of the model rather than clearing the primitive.
	const TInstancedStruct<FCustomizableObjectPrimitive>* Value = FindValue(Descriptor->Descriptor.PrimitiveParameterValues, ParameterDesc);
	if (Value && Value->IsValid())
	{
		OutValue = PrimitiveUtils::MakePrimitiveExpr(*Value);
		return;
	}

	OutValue = ParameterDesc.DefaultValue.Get<UE::Mutable::Private::FParamPrimitiveType>().Get();
}

