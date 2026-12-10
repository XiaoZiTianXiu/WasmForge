// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
 
#include "MuCO/CustomizableObjectInstanceDescriptor.h"
 
#include "MuCO/CustomizableObjectInstancePrivate.h"
#include "MuCO/CustomizableObjectSystemPrivate.h"
#include "MuCO/UnrealMutableImageProvider.h"
#include "MuCO/CustomizableObject.h"
#include "MuCO/CustomizableObjectPrivate.h"
#include "MuCO/MutableProjectorTypeUtils.h"
#include "MuR/Model.h"
#include "MuCO/MutablePrimitiveTypeUtils.h"
#include "MuR/Parameters.h"
#include "MuR/Ptr.h"
#include "Engine/Texture2D.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/AnimInstance.h"
#include "UObject/SoftObjectPath.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
 
#if WITH_EDITOR
#include "Editor.h"
#endif
 
#include UE_INLINE_GENERATED_CPP_BY_NAME(CustomizableObjectInstanceDescriptor)


void CustomizableObjectNullErrorMessage()
{
	UE_LOGF(LogMutable, Error,
		"Tried to perform actions on a CustomizableObjectInstance with no CustomizableObject set. Please set the CustomizableObject of the Instance before doing anything with it.");
}
 

namespace
{
	/** Returns nullptr if the value has not been set. */
	template<typename WrapperType>
	const typename WrapperType::ValueType* FindParameterValue(const TMap<FString, WrapperType>& Parameters, const FString& ParamName)
	{
		const WrapperType* Parameter = Parameters.Find(ParamName);
		return Parameter ? &Parameter->Value : nullptr;
	}


	/** Parameters can be set before the Customizable Object is compiled (or even set), so unknown parameters are added and only validated at update time. */
	template<typename WrapperType, typename InValueType>
	void SetParameterValue(TMap<FString, WrapperType>& Parameters, const FString& ParamName, const InValueType& Value)
	{
		Parameters.FindOrAdd(ParamName).Value = Value;
	}


	/** While the Customizable Object is not compiled the descriptor can only work with its own data. */
	bool IsCompiled(const UCustomizableObject* CustomizableObject)
	{
		return CustomizableObject && CustomizableObject->IsCompiled();
	}


	/** Only valid if the Customizable Object is compiled. */
	bool HasParameter(const UCustomizableObject& CustomizableObject, const FString& ParamName, const EMutableParameterType Type)
	{
		const int32 ParameterIndex = CustomizableObject.GetPrivate()->FindParameter(ParamName);
		return ParameterIndex != INDEX_NONE && CustomizableObject.GetPrivate()->GetParameterType(ParameterIndex) == Type;
	}


	/** Keeps the values set by the instance. Parameters that have not been set do not get an entry, they use the compiled default value at update time.
	 * Returns nullptr if there is no entry. */
	template<typename WrapperType>
	WrapperType* ReloadParameterValue(TMap<FString, WrapperType>& Parameters, TMap<FString, WrapperType>& OldParameters, const FString& ParamName, const FGuid& Uid)
	{
		FString OldParamName = ParamName;
		WrapperType* OldParameter = OldParameters.Find(ParamName);
		if (!OldParameter && Uid.IsValid())
		{
			// The parameter may have been renamed.
			for (TPair<FString, WrapperType>& OldParameterPair : OldParameters)
			{
				if (OldParameterPair.Value.Id == Uid)
				{
					OldParamName = OldParameterPair.Key;
					OldParameter = &OldParameterPair.Value;
					break;
				}
			}
		}

		if (!OldParameter)
		{
			return nullptr;
		}

		WrapperType& Parameter = Parameters.Add(ParamName, MoveTemp(*OldParameter));
		Parameter.Id = Uid;

		// Each old value can only be reloaded once. Otherwise, a parameter matched later by name or Uid would get the moved value.
		OldParameters.Remove(OldParamName);

		return &Parameter;
	}

	template<typename ValueType>
	void SerializeParameterValue(FArchive& Ar, ValueType& Value)
	{
		Ar << Value;
	}


	/** Objects are serialized by path so that the archive does not need to support object references. */
	template<typename ObjectType>
	void SerializeParameterValue(FArchive& Ar, TObjectPtr<ObjectType>& Value)
	{
		FString Path = Ar.IsLoading() ? FString() : GetPathNameSafe(Value.Get());
		Ar << Path;

		if (Ar.IsLoading())
		{
			Value = ToObject<ObjectType>(Path);
		}
	}


	void SerializeParameterValue(FArchive& Ar, TSubclassOf<UAnimInstance>& Value)
	{
		FString Path = Ar.IsLoading() ? FString() : GetPathNameSafe(Value.Get());
		Ar << Path;

		if (Ar.IsLoading())
		{
			Value = ToObject<UClass>(Path);
		}
	}


	/** TInstancedStruct::Serialize writes the script struct as a UObject reference, which not all archives support (e.g., FMemoryArchive).
	 * Instead, the script struct is serialized by path, followed by the struct data. Primitives do not contain UObject references. */
	void SerializeParameterValue(FArchive& Ar, TInstancedStruct<FCustomizableObjectPrimitive>& Value)
	{
		// The struct data is serialized in its own buffer so that it can be skipped if the script struct can not be found.
		TArray<uint8> Data;

		if (Ar.IsLoading())
		{
			FString Path;
			Ar << Path;
			Ar << Data;

			Value.Reset();

			if (Path.IsEmpty())
			{
				return;
			}

			const UScriptStruct* ScriptStruct = ToObject<UScriptStruct>(Path);
			if (!ScriptStruct || !ScriptStruct->IsChildOf(FCustomizableObjectPrimitive::StaticStruct()))
			{
				UE_LOGF(LogMutable, Warning, "Unknown Primitive type [%ls] in a Customizable Object Instance Descriptor. The value will not be loaded.", *Path);
				return;
			}

			Value.InitializeAsScriptStruct(ScriptStruct);

			FMemoryReader Reader(Data);
			const_cast<UScriptStruct*>(ScriptStruct)->SerializeItem(Reader, Value.GetMutableMemory(), nullptr);
		}
		else
		{
			// An empty path means the value is not set (GetPathNameSafe would return "None").
			const UScriptStruct* ScriptStruct = Value.GetScriptStruct();
			FString Path;
			if (ScriptStruct)
			{
				Path = ScriptStruct->GetPathName();

				FMemoryWriter Writer(Data);
				const_cast<UScriptStruct*>(ScriptStruct)->SerializeItem(Writer, Value.GetMutableMemory(), nullptr);
			}

			Ar << Path;
			Ar << Data;
		}
	}


	/** Serializes the values set in the map, by name. */
	template<typename WrapperType>
	void SerializeParameterMap(FArchive& Ar, TMap<FString, WrapperType>& Parameters)
	{
		int32 Num = Parameters.Num();
		Ar << Num;

		if (Ar.IsLoading())
		{
			Parameters.Reserve(Num);

			for (int32 Index = 0; Index < Num; ++Index)
			{
				FString Name;
				Ar << Name;
				SerializeParameterValue(Ar, Parameters.FindOrAdd(Name).Value);
			}
		}
		else
		{
			for (TPair<FString, WrapperType>& Parameter : Parameters)
			{
				Ar << Parameter.Key;
				SerializeParameterValue(Ar, Parameter.Value.Value);
			}
		}
	}
}


void FCustomizableObjectInstanceDescriptor::SaveDescriptor(FArchive& Ar, bool bUseCompactDescriptor)
{
	// The compact descriptor relies on the parameters of the compiled Customizable Object.
	if (bUseCompactDescriptor && !IsCompiled(CustomizableObject))
	{
		UE_LOGF(LogMutable, Error, "Can not save a compact Customizable Object Instance Descriptor without a compiled Customizable Object [%ls].", *GetNameSafe(CustomizableObject));
		return;
	}

	// External type (FInstancedStruct) values would be serialized as UObject references, which not all archives support (e.g., FMemoryArchive).
	if (!ExternalTypeParameterValues.IsEmpty())
	{
		UE_LOGF(LogMutable, Warning, "Saving External Type parameter values in a Customizable Object Instance Descriptor is not supported. [%d] values will not be saved [%ls].", ExternalTypeParameterValues.Num(), *GetNameSafe(CustomizableObject));
	}

	Ar << bUseCompactDescriptor;

	// Not sure if this is needed, but it is small. An empty name means the state is not set.
	FString SavedState = State.Get(FString());
	Ar << SavedState;

	if (!bUseCompactDescriptor)
	{
		// Parameters that have not been set are saved with their default value.
		FCustomizableObjectInstanceDescriptor DescriptorWithDefaults = *this;
		DescriptorWithDefaults.AddDefaultValues();
		DescriptorWithDefaults.SerializeParameterValues(Ar);
		return;
	}

	// One bit per parameter of the Customizable Object, set if the parameter has a value. Only those values are saved.
	const int32 ModelParameterCount = CustomizableObject->GetParameterCount();

	TBitArray<> SetParameters(false, ModelParameterCount);
	for (int32 ModelParameterIndex = 0; ModelParameterIndex < ModelParameterCount; ++ModelParameterIndex)
	{
		const EMutableParameterType Type = CustomizableObject->GetPrivate()->GetParameterType(ModelParameterIndex);

		// External type values are not supported, see above.
		SetParameters[ModelParameterIndex] = Type != EMutableParameterType::InstancedStruct &&
			HasParameterValue(CustomizableObject->GetParameterName(ModelParameterIndex), Type);
	}

	Ar.SerializeBits(SetParameters.GetData(), ModelParameterCount);

	for (TConstSetBitIterator<> It(SetParameters); It; ++It)
	{
		SerializeCompactParameterValue(Ar, It.GetIndex());
	}
}


void FCustomizableObjectInstanceDescriptor::LoadDescriptor(FArchive& Ar)
{
	bool bUseCompactDescriptor;
	Ar << bUseCompactDescriptor;

	// Not sure if this is needed, but it is small. An empty name means the state is not set.
	FString LoadedState;
	Ar << LoadedState;

	// A failed load leaves the instance as it was.
	if (bUseCompactDescriptor && !IsCompiled(CustomizableObject))
	{
		UE_LOGF(LogMutable, Error, "Can not load a compact Customizable Object Instance Descriptor without a compiled Customizable Object [%ls].", *GetNameSafe(CustomizableObject));
		return;
	}

	State = LoadedState.IsEmpty() ? TOptional<FString>() : TOptional<FString>(LoadedState);

	// The loaded values replace the current ones.
	SetDefaultValues();

	if (!bUseCompactDescriptor)
	{
		SerializeParameterValues(Ar);
		return;
	}

	const int32 ModelParameterCount = CustomizableObject->GetParameterCount();

	TBitArray<> SetParameters(false, ModelParameterCount);
	Ar.SerializeBits(SetParameters.GetData(), ModelParameterCount);

	for (TConstSetBitIterator<> It(SetParameters); It; ++It)
	{
		SerializeCompactParameterValue(Ar, It.GetIndex());
	}
}


void FCustomizableObjectInstanceDescriptor::SerializeParameterValues(FArchive& Ar)
{
	SerializeParameterMap(Ar, BoolParameterValues);
	SerializeParameterMap(Ar, IntParameterValues);
	SerializeParameterMap(Ar, FloatParameterValues);
	SerializeParameterMap(Ar, TextureParameterValues);
	SerializeParameterMap(Ar, SkeletalMeshParameterValues);
	SerializeParameterMap(Ar, AnimClassParameterValues);
	SerializeParameterMap(Ar, MaterialParameterValues);
	SerializeParameterMap(Ar, VectorParameterValues);
	SerializeParameterMap(Ar, ProjectorParameterValues);
	SerializeParameterMap(Ar, TransformParameterValues);
	SerializeParameterMap(Ar, PrimitiveParameterValues);
	// External type values are not supported, see SaveDescriptor.
}


void FCustomizableObjectInstanceDescriptor::SerializeCompactParameterValue(FArchive& Ar, const int32 ModelParameterIndex)
{
	const FString& Name = CustomizableObject->GetParameterName(ModelParameterIndex);

	switch (CustomizableObject->GetPrivate()->GetParameterType(ModelParameterIndex))
	{
	case EMutableParameterType::Bool:
		SerializeParameterValue(Ar, BoolParameterValues.FindOrAdd(Name).Value);
		break;

	case EMutableParameterType::Enum:
	{
		// Options are saved by index.
		FString& ValueName = IntParameterValues.FindOrAdd(Name).Value;

		int32 Value = 0;
		if (Ar.IsSaving())
		{
			// Unknown options use the default value of the model, same as the update (see FCustomizableObjectParameters::GetIntValue).
			const UE::Mutable::Private::FParameterDesc& ParameterDesc = CustomizableObject->GetPrivate()->GetModel()->GetProgram().Parameters[ModelParameterIndex];
			Value = ParameterDesc.DefaultValue.Get<UE::Mutable::Private::FParamIntType>();

			for (const UE::Mutable::Private::FParameterDesc::FIntValueDesc& PossibleValue : ParameterDesc.PossibleValues)
			{
				if (PossibleValue.Name == ValueName)
				{
					Value = PossibleValue.Value;
					break;
				}
			}
		}

		Ar << Value;

		if (Ar.IsLoading())
		{
			ValueName = CustomizableObject->GetPrivate()->FindIntParameterValueName(ModelParameterIndex, Value);
		}

		break;
	}

	case EMutableParameterType::Float:
		SerializeParameterValue(Ar, FloatParameterValues.FindOrAdd(Name).Value);
		break;

	case EMutableParameterType::Color:
		SerializeParameterValue(Ar, VectorParameterValues.FindOrAdd(Name).Value);
		break;

	case EMutableParameterType::Transform:
		SerializeParameterValue(Ar, TransformParameterValues.FindOrAdd(Name).Value);
		break;

	case EMutableParameterType::Texture:
		SerializeParameterValue(Ar, TextureParameterValues.FindOrAdd(Name).Value);
		break;

	case EMutableParameterType::SkeletalMesh:
		SerializeParameterValue(Ar, SkeletalMeshParameterValues.FindOrAdd(Name).Value);
		break;

	case EMutableParameterType::AnimClass:
		SerializeParameterValue(Ar, AnimClassParameterValues.FindOrAdd(Name).Value);
		break;

	case EMutableParameterType::Material:
		SerializeParameterValue(Ar, MaterialParameterValues.FindOrAdd(Name).Value);
		break;

	case EMutableParameterType::Projector:
		SerializeParameterValue(Ar, ProjectorParameterValues.FindOrAdd(Name).Value);
		break;

	case EMutableParameterType::Primitive:
		SerializeParameterValue(Ar, PrimitiveParameterValues.FindOrAdd(Name).Value);
		break;

	case EMutableParameterType::InstancedStruct: // External type values are not supported and never saved, see SaveDescriptor.
	default:
		// Parameters without a type never have a value, see HasParameterValue.
		check(false);
	}
}


bool FCustomizableObjectInstanceDescriptor::HasParameterValue(const FString& ParamName, const EMutableParameterType Type) const
{
	switch (Type)
	{
	case EMutableParameterType::Bool:
		return BoolParameterValues.Contains(ParamName);
	case EMutableParameterType::Enum:
		return IntParameterValues.Contains(ParamName);
	case EMutableParameterType::Float:
		return FloatParameterValues.Contains(ParamName);
	case EMutableParameterType::Color:
		return VectorParameterValues.Contains(ParamName);
	case EMutableParameterType::Transform:
		return TransformParameterValues.Contains(ParamName);
	case EMutableParameterType::Texture:
		return TextureParameterValues.Contains(ParamName);
	case EMutableParameterType::SkeletalMesh:
		return SkeletalMeshParameterValues.Contains(ParamName);
	case EMutableParameterType::AnimClass:
		return AnimClassParameterValues.Contains(ParamName);
	case EMutableParameterType::Material:
		return MaterialParameterValues.Contains(ParamName);
	case EMutableParameterType::Projector:
		return ProjectorParameterValues.Contains(ParamName);
	case EMutableParameterType::Primitive:
		return PrimitiveParameterValues.Contains(ParamName);
	case EMutableParameterType::InstancedStruct:
		return ExternalTypeParameterValues.Contains(ParamName);
	default:
		return false;
	}
}


void FCustomizableObjectInstanceDescriptor::AddDefaultValues()
{
	// The default values are defined by the compiled Customizable Object.
	if (!IsCompiled(CustomizableObject))
	{
		return;
	}

	const int32 ModelParameterCount = CustomizableObject->GetParameterCount();
	for (int32 ModelParameterIndex = 0; ModelParameterIndex < ModelParameterCount; ++ModelParameterIndex)
	{
		const FString& Name = CustomizableObject->GetParameterName(ModelParameterIndex);
		const EMutableParameterType Type = CustomizableObject->GetPrivate()->GetParameterType(ModelParameterIndex);

		if (HasParameterValue(Name, Type))
		{
			continue;
		}

		// Getters return the default value of parameters that have not been set.
		switch (Type)
		{
		case EMutableParameterType::Bool:
			SetBoolParameterSelectedOption(Name, GetBoolParameterSelectedOption(Name));
			break;
		case EMutableParameterType::Enum:
			SetIntParameterSelectedOption(Name, GetIntParameterSelectedOption(Name));
			break;
		case EMutableParameterType::Float:
			SetFloatParameterSelectedOption(Name, GetFloatParameterSelectedOption(Name));
			break;
		case EMutableParameterType::Color:
			SetVectorParameterSelectedOption(Name, GetVectorParameterSelectedOption(Name));
			break;
		case EMutableParameterType::Transform:
			SetTransformParameterSelectedOption(Name, GetTransformParameterSelectedOption(Name));
			break;
		case EMutableParameterType::Texture:
			SetTextureParameterSelectedOption(Name, GetTextureParameterSelectedOption(Name, INDEX_NONE), INDEX_NONE);
			break;
		case EMutableParameterType::SkeletalMesh:
			SetSkeletalMeshParameterSelectedOption(Name, GetSkeletalMeshParameterSelectedOption(Name));
			break;
		case EMutableParameterType::AnimClass:
			SetAnimClassParameterSelectedOption(Name, GetAnimClassParameterSelectedOption(Name));
			break;
		case EMutableParameterType::Material:
			SetMaterialParameterSelectedOption(Name, GetMaterialParameterSelectedOption(Name));
			break;
		case EMutableParameterType::Projector:
			SetProjectorParameterSelectedOption(Name, GetProjectorParameterSelectedOption(Name));
			break;
		case EMutableParameterType::Primitive:
			SetPrimitiveParameterSelectedOption(Name, GetPrimitiveParameterSelectedOption(Name));
			break;
		case EMutableParameterType::InstancedStruct:
			SetExternalTypeParameterSelectedOption(Name, GetExternalTypeParameterSelectedOption(Name));
			break;
		default:
			break;
		}
	}
}


UCustomizableObject* FCustomizableObjectInstanceDescriptor::GetCustomizableObject() const
{
	return CustomizableObject;
}
 
 
void FCustomizableObjectInstanceDescriptor::SetCustomizableObject(UCustomizableObject* InCustomizableObject)
{
	CustomizableObject = InCustomizableObject;
}
 
 
bool FCustomizableObjectInstanceDescriptor::GetBuildParameterRelevancy() const
{
#if WITH_EDITOR
	// In editor, calculate the parameter relevancy by default.
	bool bResultBuildRelevancy = true;
	// However if we are in a PIE session, do it only if requested to simulate a more game-like performance.
	if (GIsEditor)
	{
		FWorldContext* PIEWorldContext = GEditor->GetPIEWorldContext();
		if (PIEWorldContext)
		{
			bResultBuildRelevancy = bBuildParameterRelevancy;
		}
	}
	return bResultBuildRelevancy;
#else
	return bBuildParameterRelevancy;
#endif
}
 
 
void FCustomizableObjectInstanceDescriptor::SetBuildParameterRelevancy(const bool Value)
{
	bBuildParameterRelevancy = Value;
}
 
 
FString FCustomizableObjectInstanceDescriptor::ToString() const
{
	const UScriptStruct* Struct = StaticStruct();
	FString ExportedText;
 
	Struct->ExportText(ExportedText, this, nullptr, nullptr, (PPF_ExportsNotFullyQualified | PPF_Copy | PPF_Delimited | PPF_IncludeTransient), nullptr);
 
	return ExportedText;
}
 
 
void FCustomizableObjectInstanceDescriptor::ReloadParameters()
{
	if (IsRunningCookCommandlet())
	{
		return;
	}

	// Without a compiled Customizable Object the parameters are kept as they are.
	if (!IsCompiled(CustomizableObject))
	{
		return;
	}

	PruneParameters(*CustomizableObject->GetPrivate()->GetModel());
}


void FCustomizableObjectInstanceDescriptor::PruneParameters(const UE::Mutable::Private::FModel& Model)
{
	TMap<FString, FMutableBoolParameterValues> OldBoolParameterValues = MoveTemp(BoolParameterValues);
	TMap<FString, FMutableIntParameterValues> OldIntParameterValues = MoveTemp(IntParameterValues);
	TMap<FString, FMutableFloatParameterValues> OldFloatParameterValues = MoveTemp(FloatParameterValues);
	TMap<FString, FMutableTextureParameterValues> OldTextureParameterValues = MoveTemp(TextureParameterValues);
	TMap<FString, FMutableSkeletalMeshParameterValues> OldSkeletalMeshParameterValues = MoveTemp(SkeletalMeshParameterValues);
	TMap<FString, FMutableAnimClassParameterValues> OldAnimClassParameterValues = MoveTemp(AnimClassParameterValues);
	TMap<FString, FMutableMaterialParameterValues> OldMaterialParameterValues = MoveTemp(MaterialParameterValues);
	TMap<FString, FMutableExternalTypeParameterValues> OldExternalTypeParameterValues = MoveTemp(ExternalTypeParameterValues);
	TMap<FString, FMutableVectorParameterValues> OldVectorParameterValues = MoveTemp(VectorParameterValues);
	TMap<FString, FMutableProjectorParameterValues> OldProjectorParameterValues = MoveTemp(ProjectorParameterValues);
	TMap<FString, FMutableTransformParameterValues> OldTransformParameterValues = MoveTemp(TransformParameterValues);
	TMap<FString, FMutablePrimitiveParameterValues> OldPrimitiveParameterValues = MoveTemp(PrimitiveParameterValues);

	const TArray<UE::Mutable::Private::FParameterDesc>& ParameterDescs = Model.GetProgram().Parameters;

	const int32 ParamCount = ParameterDescs.Num();
	for (int32 ParamIndex = 0; ParamIndex < ParamCount; ++ParamIndex)
	{
		const UE::Mutable::Private::FParameterDesc& ParameterDesc = ParameterDescs[ParamIndex];
		const FString& Name = ParameterDesc.Name;
		const UE::Mutable::Private::EParameterType MutableType = ParameterDesc.Type;
		const FGuid& Uid = ParameterDesc.UID;

		switch (MutableType)
		{
		case UE::Mutable::Private::EParameterType::Bool:
		{
			ReloadParameterValue(BoolParameterValues, OldBoolParameterValues, Name, Uid);
			break;
		}

		case UE::Mutable::Private::EParameterType::Int:
		{
			FMutableIntParameterValues* IntParameter = ReloadParameterValue(IntParameterValues, OldIntParameterValues, Name, Uid);
			if (!IntParameter)
			{
				break;
			}

			// Options may have been removed since the values were set.
			const bool bValueExists = ParameterDesc.PossibleValues.ContainsByPredicate([IntParameter](const UE::Mutable::Private::FParameterDesc::FIntValueDesc& PossibleValue)
			{
				return PossibleValue.Name == IntParameter->Value;
			});

			if (!bValueExists)
			{
				const int32 DefaultValue = ParameterDesc.DefaultValue.Get<UE::Mutable::Private::FParamIntType>();
				const UE::Mutable::Private::FParameterDesc::FIntValueDesc* DefaultOption = ParameterDesc.PossibleValues.FindByPredicate([DefaultValue](const UE::Mutable::Private::FParameterDesc::FIntValueDesc& PossibleValue)
				{
					return PossibleValue.Value == DefaultValue;
				});

				IntParameter->Value = DefaultOption ? DefaultOption->Name : FString();
			}

			break;
		}

		case UE::Mutable::Private::EParameterType::Float:
		{
			ReloadParameterValue(FloatParameterValues, OldFloatParameterValues, Name, Uid);
			break;
		}

		case UE::Mutable::Private::EParameterType::Color:
		{
			ReloadParameterValue(VectorParameterValues, OldVectorParameterValues, Name, Uid);
			break;
		}

		case UE::Mutable::Private::EParameterType::Matrix:
		{
			ReloadParameterValue(TransformParameterValues, OldTransformParameterValues, Name, Uid);
			break;
		}

		case UE::Mutable::Private::EParameterType::Projector:
		{
			FMutableProjectorParameterValues* ProjectorParameter = ReloadParameterValue(ProjectorParameterValues, OldProjectorParameterValues, Name, Uid);
			if (!ProjectorParameter)
			{
				break;
			}

			// The projection type may have changed since the values were set.
			ProjectorParameter->Value.ProjectionType = ProjectorUtils::GetEquivalentProjectorType(ParameterDesc.DefaultValue.Get<UE::Mutable::Private::FParamProjectorType>().Get().type);

			break;
		}

		case UE::Mutable::Private::EParameterType::Texture:
		{
			ReloadParameterValue(TextureParameterValues, OldTextureParameterValues, Name, Uid);
			break;
		}

		case UE::Mutable::Private::EParameterType::SkeletalMesh:
		{
			ReloadParameterValue(SkeletalMeshParameterValues, OldSkeletalMeshParameterValues, Name, Uid);
			break;
		}

		case UE::Mutable::Private::EParameterType::AnimClass:
		{
			ReloadParameterValue(AnimClassParameterValues, OldAnimClassParameterValues, Name, Uid);
			break;
		}

		case UE::Mutable::Private::EParameterType::Material:
		{
			ReloadParameterValue(MaterialParameterValues, OldMaterialParameterValues, Name, Uid);
			break;
		}

		case UE::Mutable::Private::EParameterType::InstancedStruct:
		{
			ReloadParameterValue(ExternalTypeParameterValues, OldExternalTypeParameterValues, Name, Uid);
			break;
		}

		case UE::Mutable::Private::EParameterType::Primitive:
		{
			ReloadParameterValue(PrimitiveParameterValues, OldPrimitiveParameterValues, Name, Uid);
			break;
		}

		default:
			check(false); // Missing case.
			break;
		}
	}
}


bool FCustomizableObjectInstanceDescriptor::HasAnyParameters() const
{
	// The Customizable Object defines the parameters.
	if (!IsCompiled(CustomizableObject))
	{
		UE_LOGF(LogMutable, Warning, "Can not check if there are any parameters without a compiled Customizable Object [%ls].", *GetNameSafe(CustomizableObject));
		return false;
	}

	return CustomizableObject->GetParameterCount() > 0;
}

#if WITH_EDITOR 
 
#define RETURN_ON_UNCOMPILED_CO(CustomizableObject, ErrorMessage) \
	if (!CustomizableObject->IsCompiled()) \
	{ \
		FString AdditionalLoggingInfo = FString::Printf(TEXT("Calling function: %hs.  %s"), __FUNCTION__, ErrorMessage); \
		CustomizableObject->GetPrivate()->AddUncompiledCOWarning(AdditionalLoggingInfo);\
		return; \
	} \
 
#else
 
#define RETURN_ON_UNCOMPILED_CO(CustomizableObject, ErrorMessage) \
	if (!ensureMsgf(CustomizableObject->IsCompiled(), TEXT("Customizable Object (%s) was not compiled."), *GetNameSafe(CustomizableObject))) \
	{ \
		FString AdditionalLoggingInfo = FString::Printf(TEXT("Calling function: %hs.  %s"), __FUNCTION__, ErrorMessage); \
		CustomizableObject->GetPrivate()->AddUncompiledCOWarning(AdditionalLoggingInfo);\
		return; \
	} \
 
#endif
	
 
 
void LogParameterNotFoundWarning(const UCustomizableObject* CustomizableObject, const FString& ParameterName, char const* CallingFunction)
{
	// The default value of a parameter that has not been set is defined by the compiled Customizable Object.
	if (!IsCompiled(CustomizableObject))
	{
		UE_LOGF(LogMutable, Warning, "%s: The parameter (%ls) has no value in the Customizable Object Instance and its default value requires the Customizable Object (%ls) to be compiled.",
			CallingFunction, *ParameterName, *GetNameSafe(CustomizableObject));
		return;
	}

	UE_LOGF(LogMutable, Warning, "%s: Failed to find parameter (%ls) in the Customizable Object Instance.", CallingFunction, *ParameterName);
}
 
 
FString FCustomizableObjectInstanceDescriptor::GetIntParameterSelectedOption(const FString& ParamName, const int32 RangeIndex) const
{
	if (const FString* Value = FindParameterValue(IntParameterValues, ParamName))
	{
		return *Value;
	}

	if (IsCompiled(CustomizableObject) && HasParameter(*CustomizableObject, ParamName, EMutableParameterType::Enum))
	{
		return CustomizableObject->GetPrivate()->FindIntParameterValueName(CustomizableObject->GetPrivate()->FindParameter(ParamName), CustomizableObject->GetEnumParameterDefaultValue(ParamName));
	}

	LogParameterNotFoundWarning(CustomizableObject, ParamName, __FUNCTION__);
	return FCustomizableObjectBoolParameterValue::DEFAULT_PARAMETER_VALUE_NAME;
}


void FCustomizableObjectInstanceDescriptor::SetIntParameterSelectedOption(const FString& ParamName, const FString& SelectedOptionName, const int32 RangeIndex)
{
	SetParameterValue(IntParameterValues, ParamName, SelectedOptionName);
}


float FCustomizableObjectInstanceDescriptor::GetFloatParameterSelectedOption(const FString& FloatParamName, const int32 RangeIndex) const
{
	if (const float* Value = FindParameterValue(FloatParameterValues, FloatParamName))
	{
		return *Value;
	}

	if (IsCompiled(CustomizableObject) && HasParameter(*CustomizableObject, FloatParamName, EMutableParameterType::Float))
	{
		return CustomizableObject->GetFloatParameterDefaultValue(FloatParamName);
	}

	LogParameterNotFoundWarning(CustomizableObject, FloatParamName, __FUNCTION__);
	return FCustomizableObjectFloatParameterValue::DEFAULT_PARAMETER_VALUE;
}


void FCustomizableObjectInstanceDescriptor::SetFloatParameterSelectedOption(const FString& FloatParamName, const float FloatValue, const int32 RangeIndex)
{
	SetParameterValue(FloatParameterValues, FloatParamName, FloatValue);
}


UTexture* FCustomizableObjectInstanceDescriptor::GetTextureParameterSelectedOption(const FString& TextureParamName, const int32 RangeIndex) const
{
	if (const TObjectPtr<UTexture>* Value = FindParameterValue(TextureParameterValues, TextureParamName))
	{
		return *Value;
	}

	if (IsCompiled(CustomizableObject) && HasParameter(*CustomizableObject, TextureParamName, EMutableParameterType::Texture))
	{
		return CustomizableObject->GetTextureParameterDefaultValue(TextureParamName);
	}

	LogParameterNotFoundWarning(CustomizableObject, TextureParamName, __FUNCTION__);
	return nullptr;
}


void FCustomizableObjectInstanceDescriptor::SetTextureParameterSelectedOption(const FString& TextureParamName, UTexture* TextureValue, const int32 RangeIndex)
{
	SetParameterValue(TextureParameterValues, TextureParamName, TextureValue);
}


USkeletalMesh* FCustomizableObjectInstanceDescriptor::GetSkeletalMeshParameterSelectedOption(const FString& SkeletalMeshParamName, int32 RangeIndex) const
{
	if (const TObjectPtr<USkeletalMesh>* Value = FindParameterValue(SkeletalMeshParameterValues, SkeletalMeshParamName))
	{
		return *Value;
	}

	if (IsCompiled(CustomizableObject) && HasParameter(*CustomizableObject, SkeletalMeshParamName, EMutableParameterType::SkeletalMesh))
	{
		return CustomizableObject->GetSkeletalMeshParameterDefaultValue(SkeletalMeshParamName);
	}

	LogParameterNotFoundWarning(CustomizableObject, SkeletalMeshParamName, __FUNCTION__);
	return nullptr;
}


void FCustomizableObjectInstanceDescriptor::SetSkeletalMeshParameterSelectedOption(const FString& SkeletalMeshParamName, USkeletalMesh* SkeletalMeshValue, int32 RangeIndex)
{
	SetParameterValue(SkeletalMeshParameterValues, SkeletalMeshParamName, SkeletalMeshValue);
}


TSubclassOf<UAnimInstance> FCustomizableObjectInstanceDescriptor::GetAnimClassParameterSelectedOption(const FString& AnimClassParamName, int32 RangeIndex) const
{
	if (const TSubclassOf<UAnimInstance>* Value = FindParameterValue(AnimClassParameterValues, AnimClassParamName))
	{
		return *Value;
	}

	if (IsCompiled(CustomizableObject) && HasParameter(*CustomizableObject, AnimClassParamName, EMutableParameterType::AnimClass))
	{
		return CustomizableObject->GetAnimClassParameterDefaultValue(AnimClassParamName);
	}

	LogParameterNotFoundWarning(CustomizableObject, AnimClassParamName, __FUNCTION__);
	return nullptr;
}


void FCustomizableObjectInstanceDescriptor::SetAnimClassParameterSelectedOption(const FString& AnimClassParamName, TSubclassOf<UAnimInstance> AnimClassValue, int32 RangeIndex)
{
	SetParameterValue(AnimClassParameterValues, AnimClassParamName, AnimClassValue);
}


UMaterialInterface* FCustomizableObjectInstanceDescriptor::GetMaterialParameterSelectedOption(const FString& MaterialParamName,	int32 RangeIndex) const
{
	if (const TObjectPtr<UMaterialInterface>* Value = FindParameterValue(MaterialParameterValues, MaterialParamName))
	{
		return *Value;
	}

	if (IsCompiled(CustomizableObject) && HasParameter(*CustomizableObject, MaterialParamName, EMutableParameterType::Material))
	{
		return CustomizableObject->GetMaterialParameterDefaultValue(MaterialParamName);
	}

	LogParameterNotFoundWarning(CustomizableObject, MaterialParamName, __FUNCTION__);
	return nullptr;
}


void FCustomizableObjectInstanceDescriptor::SetMaterialParameterSelectedOption(const FString& MaterialParamName, UMaterialInterface* MaterialValue,	int32 RangeIndex)
{
	SetParameterValue(MaterialParameterValues, MaterialParamName, MaterialValue);
}


FInstancedStruct FCustomizableObjectInstanceDescriptor::GetExternalTypeParameterSelectedOption(const FString& ExternalTypeParameterName, int32 RangeIndex) const
{
	if (const FInstancedStruct* Value = FindParameterValue(ExternalTypeParameterValues, ExternalTypeParameterName))
	{
		return *Value;
	}

	if (IsCompiled(CustomizableObject) && HasParameter(*CustomizableObject, ExternalTypeParameterName, EMutableParameterType::InstancedStruct))
	{
		return CustomizableObject->GetExternalTypeParameterDefaultValue(ExternalTypeParameterName);
	}

	LogParameterNotFoundWarning(CustomizableObject, ExternalTypeParameterName, __FUNCTION__);
	return FCustomizableObjectExternalTypeParameterValue::DEFAULT_PARAMETER_VALUE;
}


void FCustomizableObjectInstanceDescriptor::SetExternalTypeParameterSelectedOption(const FString& ExternalTypeParamName, const FInstancedStruct& ExternalTypeValue, int32 RangeIndex)
{
	SetParameterValue(ExternalTypeParameterValues, ExternalTypeParamName, ExternalTypeValue);
}


FVector4f FCustomizableObjectInstanceDescriptor::GetVectorParameterSelectedOption(const FString& VectorParamName) const
{
	if (const FLinearColor* Value = FindParameterValue(VectorParameterValues, VectorParamName))
	{
		return *Value;
	}

	if (IsCompiled(CustomizableObject) && HasParameter(*CustomizableObject, VectorParamName, EMutableParameterType::Color))
	{
		return CustomizableObject->GetVectorParameterDefaultValue(VectorParamName);
	}

	LogParameterNotFoundWarning(CustomizableObject, VectorParamName, __FUNCTION__);
	return FCustomizableObjectVectorParameterValue::DEFAULT_PARAMETER_VALUE;
}


void FCustomizableObjectInstanceDescriptor::SetVectorParameterSelectedOption(const FString& VectorParamName, const FVector4f& VectorValue)
{
	SetParameterValue(VectorParameterValues, VectorParamName, VectorValue);
}


FTransform FCustomizableObjectInstanceDescriptor::GetTransformParameterSelectedOption(const FString& TransformParamName) const
{
	if (const FTransform* Value = FindParameterValue(TransformParameterValues, TransformParamName))
	{
		return *Value;
	}

	if (IsCompiled(CustomizableObject) && HasParameter(*CustomizableObject, TransformParamName, EMutableParameterType::Transform))
	{
		return CustomizableObject->GetTransformParameterDefaultValue(TransformParamName);
	}

	LogParameterNotFoundWarning(CustomizableObject, TransformParamName, __FUNCTION__);
	return FCustomizableObjectTransformParameterValue::DEFAULT_PARAMETER_VALUE;
}


void FCustomizableObjectInstanceDescriptor::SetTransformParameterSelectedOption(const FString& TransformParamName, const FTransform& TransformValue)
{
	SetParameterValue(TransformParameterValues, TransformParamName, TransformValue);
}


TInstancedStruct<FCustomizableObjectPrimitive> FCustomizableObjectInstanceDescriptor::GetPrimitiveParameterSelectedOption(const FString& PrimitiveParamName) const
{
	if (const TInstancedStruct<FCustomizableObjectPrimitive>* Value = FindParameterValue(PrimitiveParameterValues, PrimitiveParamName))
	{
		return *Value;
	}

	if (IsCompiled(CustomizableObject) && HasParameter(*CustomizableObject, PrimitiveParamName, EMutableParameterType::Primitive))
	{
		return CustomizableObject->GetPrimitiveParameterDefaultValue(PrimitiveParamName);
	}

	LogParameterNotFoundWarning(CustomizableObject, PrimitiveParamName, __FUNCTION__);
	return FCustomizableObjectPrimitiveParameterValue::DEFAULT_PARAMETER_VALUE;
}


void FCustomizableObjectInstanceDescriptor::SetPrimitiveParameterSelectedOption(const FString& PrimitiveParamName, const TInstancedStruct<FCustomizableObjectPrimitive>& PrimitiveValue)
{
	SetParameterValue(PrimitiveParameterValues, PrimitiveParamName, PrimitiveValue);
}


bool FCustomizableObjectInstanceDescriptor::GetBoolParameterSelectedOption(const FString& BoolParamName) const
{
	if (const bool* Value = FindParameterValue(BoolParameterValues, BoolParamName))
	{
		return *Value;
	}

	if (IsCompiled(CustomizableObject) && HasParameter(*CustomizableObject, BoolParamName, EMutableParameterType::Bool))
	{
		return CustomizableObject->GetBoolParameterDefaultValue(BoolParamName);
	}

	LogParameterNotFoundWarning(CustomizableObject, BoolParamName, __FUNCTION__);
	return FCustomizableObjectBoolParameterValue::DEFAULT_PARAMETER_VALUE;
}


void FCustomizableObjectInstanceDescriptor::SetBoolParameterSelectedOption(const FString& BoolParamName, const bool BoolValue)
{
	SetParameterValue(BoolParameterValues, BoolParamName, BoolValue);
}


void FCustomizableObjectInstanceDescriptor::SetProjectorParameterSelectedOption(const FString& ProjectorParamName, const FCustomizableObjectProjector& ProjectorValue, const int32 RangeIndex)
{
	// The projection type is not overridable. GetParameters always uses the compiled one.
	SetParameterValue(ProjectorParameterValues, ProjectorParamName, ProjectorValue);
}


void FCustomizableObjectInstanceDescriptor::SetProjectorValue(const FString& ProjectorParamName,
	const FVector& Pos, const FVector& Direction, const FVector& Up, const FVector& Scale,
	const float Angle,
	const int32 RangeIndex)
{
	FCustomizableObjectProjector ProjectorData = GetProjectorParameterSelectedOption(ProjectorParamName, RangeIndex);
	ProjectorData.Position =  static_cast<FVector3f>(Pos);
	ProjectorData.Direction = static_cast<FVector3f>(Direction);
	ProjectorData.Up = static_cast<FVector3f>(Up);
	ProjectorData.Scale = static_cast<FVector3f>(Scale);
	ProjectorData.Angle = Angle;
	
	SetProjectorParameterSelectedOption(ProjectorParamName, ProjectorData, RangeIndex);
}


void FCustomizableObjectInstanceDescriptor::SetProjectorPosition(const FString& ProjectorParamName, const FVector& Pos, const int32 RangeIndex)
{
	FCustomizableObjectProjector ProjectorData = GetProjectorParameterSelectedOption(ProjectorParamName, RangeIndex);
	ProjectorData.Position = static_cast<FVector3f>(Pos);
	
	SetProjectorParameterSelectedOption(ProjectorParamName, ProjectorData, RangeIndex);
}
 
 
void FCustomizableObjectInstanceDescriptor::SetProjectorDirection(const FString& ProjectorParamName, const FVector& Direction, int32 RangeIndex)
{
	FCustomizableObjectProjector ProjectorData = GetProjectorParameterSelectedOption(ProjectorParamName, RangeIndex);
	ProjectorData.Direction = static_cast<FVector3f>(Direction);
		
	SetProjectorParameterSelectedOption(ProjectorParamName, ProjectorData, RangeIndex);
}
 
 
void FCustomizableObjectInstanceDescriptor::SetProjectorUp(const FString& ProjectorParamName, const FVector& Up, int32 RangeIndex)
{
	FCustomizableObjectProjector ProjectorData = GetProjectorParameterSelectedOption(ProjectorParamName, RangeIndex);
	ProjectorData.Up = static_cast<FVector3f>(Up);
 
	SetProjectorParameterSelectedOption(ProjectorParamName, ProjectorData, RangeIndex);
}
 
 
void FCustomizableObjectInstanceDescriptor::SetProjectorScale(const FString& ProjectorParamName, const FVector& Scale, int32 RangeIndex)
{
	FCustomizableObjectProjector ProjectorData = GetProjectorParameterSelectedOption(ProjectorParamName, RangeIndex);
	ProjectorData.Scale = static_cast<FVector3f>(Scale);
	
	SetProjectorParameterSelectedOption(ProjectorParamName, ProjectorData, RangeIndex);
}
 
 
void FCustomizableObjectInstanceDescriptor::SetProjectorAngle(const FString& ProjectorParamName, float Angle, int32 RangeIndex)
{
	FCustomizableObjectProjector ProjectorData = GetProjectorParameterSelectedOption(ProjectorParamName, RangeIndex);
	ProjectorData.Angle = Angle;
	
	SetProjectorParameterSelectedOption(ProjectorParamName, ProjectorData, RangeIndex);
}
 
 
void FCustomizableObjectInstanceDescriptor::GetProjectorValue(const FString& ProjectorParamName,
                                                              FVector& OutPos, FVector& OutDirection, FVector& OutUp, FVector& OutScale,
                                                              float& OutAngle, ECustomizableObjectProjectorType& OutType,
                                                              const int32 RangeIndex) const
{
	const FCustomizableObjectProjector ProjectorData = GetProjectorParameterSelectedOption(ProjectorParamName, RangeIndex);
 
	OutPos = static_cast<FVector>(ProjectorData.Position);
	OutDirection = static_cast<FVector>(ProjectorData.Direction);
	OutUp = static_cast<FVector>(ProjectorData.Up);
	OutScale = static_cast<FVector>(ProjectorData.Scale);
	OutAngle = ProjectorData.Angle;
	OutType = ProjectorData.ProjectionType;
}
 
 
void FCustomizableObjectInstanceDescriptor::GetProjectorValueF(const FString& ProjectorParamName,
	FVector3f& OutPos, FVector3f& OutDirection, FVector3f& OutUp, FVector3f& OutScale,
	float& OutAngle, ECustomizableObjectProjectorType& OutType,
	const int32 RangeIndex) const
{
	const FCustomizableObjectProjector ProjectorData = GetProjectorParameterSelectedOption(ProjectorParamName, RangeIndex);
 
	OutPos = ProjectorData.Position;
	OutDirection = ProjectorData.Direction;
	OutUp = ProjectorData.Up;
	OutScale = ProjectorData.Scale;
	OutAngle = ProjectorData.Angle;
	OutType = ProjectorData.ProjectionType;
}
 
 
FVector FCustomizableObjectInstanceDescriptor::GetProjectorPosition(const FString& ParamName, const int32 RangeIndex) const
{
	const FCustomizableObjectProjector ProjectorData = GetProjectorParameterSelectedOption(ParamName, RangeIndex);
 
	return static_cast<FVector>(ProjectorData.Position);
}
 
 
FVector FCustomizableObjectInstanceDescriptor::GetProjectorDirection(const FString& ParamName, const int32 RangeIndex) const
{
	const FCustomizableObjectProjector ProjectorData = GetProjectorParameterSelectedOption(ParamName, RangeIndex);
 
	return static_cast<FVector>(ProjectorData.Direction);
}
	
 
FVector FCustomizableObjectInstanceDescriptor::GetProjectorUp(const FString& ParamName, const int32 RangeIndex) const
{
	const FCustomizableObjectProjector ProjectorData = GetProjectorParameterSelectedOption(ParamName, RangeIndex);
 
	return static_cast<FVector>(ProjectorData.Up);
}
 
 
FVector FCustomizableObjectInstanceDescriptor::GetProjectorScale(const FString& ParamName, const int32 RangeIndex) const
{
	const FCustomizableObjectProjector ProjectorData = GetProjectorParameterSelectedOption(ParamName, RangeIndex);
 
	return static_cast<FVector>(ProjectorData.Scale);
}
	
 
float FCustomizableObjectInstanceDescriptor::GetProjectorAngle(const FString& ParamName, const int32 RangeIndex) const
{
	const FCustomizableObjectProjector ProjectorData = GetProjectorParameterSelectedOption(ParamName, RangeIndex);

	return ProjectorData.Angle;
}
 
 
ECustomizableObjectProjectorType FCustomizableObjectInstanceDescriptor::GetProjectorParameterType(const FString& ParamName, const int32 RangeIndex) const
{
	const FCustomizableObjectProjector ProjectorData = GetProjectorParameterSelectedOption(ParamName, RangeIndex);
 
	return ProjectorData.ProjectionType;
}
 
 
FCustomizableObjectProjector FCustomizableObjectInstanceDescriptor::GetProjectorParameterSelectedOption(const FString& ParamName, const int32 RangeIndex) const
{
	if (const FCustomizableObjectProjector* Value = FindParameterValue(ProjectorParameterValues, ParamName))
	{
		return *Value;
	}

	if (IsCompiled(CustomizableObject) && HasParameter(*CustomizableObject, ParamName, EMutableParameterType::Projector))
	{
		return CustomizableObject->GetProjectorParameterDefaultValue(ParamName);
	}

	LogParameterNotFoundWarning(CustomizableObject, ParamName, __FUNCTION__);
	return FCustomizableObjectProjectorParameterValue::DEFAULT_PARAMETER_VALUE;
}


int32 FCustomizableObjectInstanceDescriptor::GetProjectorValueRange(const FString& ParamName) const
{
	LogDeprecatedRangeFunction(TEXT("FCustomizableObjectInstanceDescriptor::GetProjectorValueRange"));

	return 0;
}
 
int32 FCustomizableObjectInstanceDescriptor::GetFloatValueRange(const FString& ParamName) const
{
	LogDeprecatedRangeFunction(TEXT("FCustomizableObjectInstanceDescriptor::GetFloatValueRange"));

	return 0;
}
 
 
int32 FCustomizableObjectInstanceDescriptor::GetTextureValueRange(const FString& ParamName) const
{
	LogDeprecatedRangeFunction(TEXT("FCustomizableObjectInstanceDescriptor::GetTextureValueRange"));

	return 0;
}
 
 
int32 FCustomizableObjectInstanceDescriptor::AddValueToFloatRange(const FString& ParamName)
{
	LogDeprecatedRangeFunction(TEXT("FCustomizableObjectInstanceDescriptor::AddValueToFloatRange"));

	return INDEX_NONE;
}
 
 
int32 FCustomizableObjectInstanceDescriptor::AddValueToTextureRange(const FString& ParamName)
{
	LogDeprecatedRangeFunction(TEXT("FCustomizableObjectInstanceDescriptor::AddValueToTextureRange"));

	return INDEX_NONE;
}
 
 
int32 FCustomizableObjectInstanceDescriptor::AddValueToProjectorRange(const FString& ParamName)
{
	LogDeprecatedRangeFunction(TEXT("FCustomizableObjectInstanceDescriptor::AddValueToProjectorRange"));

	return INDEX_NONE;
}
 
 
int32 FCustomizableObjectInstanceDescriptor::RemoveValueFromFloatRange(const FString& ParamName, const int32 RangeIndex)
{
	LogDeprecatedRangeFunction(TEXT("FCustomizableObjectInstanceDescriptor::RemoveValueFromFloatRange"));

	return INDEX_NONE;
}

 
int32 FCustomizableObjectInstanceDescriptor::RemoveValueFromTextureRange(const FString& ParamName)
{
	LogDeprecatedRangeFunction(TEXT("FCustomizableObjectInstanceDescriptor::RemoveValueFromTextureRange"));

	return INDEX_NONE;
}
 
 
int32 FCustomizableObjectInstanceDescriptor::RemoveValueFromTextureRange(const FString& ParamName, const int32 RangeIndex)
{
	LogDeprecatedRangeFunction(TEXT("FCustomizableObjectInstanceDescriptor::RemoveValueFromTextureRange"));

	return INDEX_NONE;
}
 
 
int32 FCustomizableObjectInstanceDescriptor::RemoveValueFromProjectorRange(const FString& ParamName, const int32 RangeIndex)
{
	LogDeprecatedRangeFunction(TEXT("FCustomizableObjectInstanceDescriptor::RemoveValueFromProjectorRange"));

	return INDEX_NONE;
}


FString FCustomizableObjectInstanceDescriptor::GetCurrentState() const
{
	if (State.IsSet())
	{
		return State.GetValue();
	}

	// The default state is the first one of the compiled Customizable Object.
	if (IsCompiled(CustomizableObject))
	{
		return CustomizableObject->GetPrivate()->GetStateName(0);
	}

	UE_LOGF(LogMutable, Warning, "%hs: The state has not been set in the Customizable Object Instance and the default state requires the Customizable Object (%ls) to be compiled.",
		__FUNCTION__, *GetNameSafe(CustomizableObject));

	return FString();
}


void FCustomizableObjectInstanceDescriptor::SetCurrentState(const FString& StateName)
{
	State = StateName;
}
 
 
void FCustomizableObjectInstanceDescriptor::SetRandomValues()
{
	const int32 RandomSeed = FMath::SRand() * TNumericLimits<int32>::Max();
	FRandomStream RandomStream{RandomSeed};
	SetRandomValuesFromStream(RandomSeed);
}
 
 
void FCustomizableObjectInstanceDescriptor::SetRandomValuesFromStream(const FRandomStream& InStream)
{
	if (!CustomizableObject)
	{
		CustomizableObjectNullErrorMessage();
		return;
	}

	RETURN_ON_UNCOMPILED_CO(CustomizableObject, TEXT("Error: Cannot set random values"))

	const int32 NumParameters = CustomizableObject->GetParameterCount();
	for (int32 ParamIndex = 0; ParamIndex < NumParameters; ++ParamIndex)
	{
		const FString ParamName = CustomizableObject->GetParameterName(ParamIndex);

		switch (CustomizableObject->GetPrivate()->GetParameterType(ParamIndex))
		{
		case EMutableParameterType::Float:
			FloatParameterValues.FindOrAdd(ParamName).Value = InStream.GetFraction();
			break;

		case EMutableParameterType::Bool:
			BoolParameterValues.FindOrAdd(ParamName).Value = static_cast<bool>(InStream.RandRange(0, 1));
			break;

		case EMutableParameterType::Enum:
		{
			const int32 NumValues = CustomizableObject->GetEnumParameterNumValues(ParamName);
			if (NumValues)
			{
				IntParameterValues.FindOrAdd(ParamName).Value = CustomizableObject->GetEnumParameterValue(ParamName, NumValues * InStream.GetFraction());
			}

			break;
		}

		case EMutableParameterType::Color:
		{
			FLinearColor& Value = VectorParameterValues.FindOrAdd(ParamName).Value;
			Value.R = InStream.GetFraction();
			Value.G = InStream.GetFraction();
			Value.B = InStream.GetFraction();
			Value.A = InStream.GetFraction();
			break;
		}

		default:
			// Currently we are not randomizing the rest of the types (e.g. projectors) since we do not know the valid range of values.
			break;
		}
	}
}


void FCustomizableObjectInstanceDescriptor::SetDefaultValue(const FString& ParamName)
{
	// Parameters without an entry use the default value of the Customizable Object.
	BoolParameterValues.Remove(ParamName);
	IntParameterValues.Remove(ParamName);
	FloatParameterValues.Remove(ParamName);
	TextureParameterValues.Remove(ParamName);
	SkeletalMeshParameterValues.Remove(ParamName);
	AnimClassParameterValues.Remove(ParamName);
	MaterialParameterValues.Remove(ParamName);
	VectorParameterValues.Remove(ParamName);
	ProjectorParameterValues.Remove(ParamName);
	TransformParameterValues.Remove(ParamName);
	PrimitiveParameterValues.Remove(ParamName);
	ExternalTypeParameterValues.Remove(ParamName);
}


void FCustomizableObjectInstanceDescriptor::SetDefaultValues()
{
	// Parameters without an entry use the default value of the Customizable Object.
	BoolParameterValues.Empty();
	IntParameterValues.Empty();
	FloatParameterValues.Empty();
	TextureParameterValues.Empty();
	SkeletalMeshParameterValues.Empty();
	AnimClassParameterValues.Empty();
	MaterialParameterValues.Empty();
	VectorParameterValues.Empty();
	ProjectorParameterValues.Empty();
	TransformParameterValues.Empty();
	PrimitiveParameterValues.Empty();
	ExternalTypeParameterValues.Empty();
}


bool FCustomizableObjectInstanceDescriptor::IsMultilayerProjector(const FString& ParamName) const
{
	LogDeprecatedRangeFunction(TEXT("FCustomizableObjectInstanceDescriptor::IsMultilayerProjector"));

	return false;
}
 
 
int32 FCustomizableObjectInstanceDescriptor::NumProjectorLayers(const FName& ProjectorParamName) const
{
	LogDeprecatedRangeFunction(TEXT("FCustomizableObjectInstanceDescriptor::NumProjectorLayers"));

	return INDEX_NONE;
}
 
 
void FCustomizableObjectInstanceDescriptor::CreateLayer(const FName& ProjectorParamName, int32 RangeIndex)
{
	LogDeprecatedRangeFunction(TEXT("FCustomizableObjectInstanceDescriptor::CreateLayer"));
}
 
 
void FCustomizableObjectInstanceDescriptor::RemoveLayerAt(const FName& ProjectorParamName, int32 RangeIndex)
{
	LogDeprecatedRangeFunction(TEXT("FCustomizableObjectInstanceDescriptor::RemoveLayerAt"));
}
 
 
FMultilayerProjectorLayer FCustomizableObjectInstanceDescriptor::GetLayer(const FName& ProjectorParamName, int32 Index) const
{
	LogDeprecatedRangeFunction(TEXT("FCustomizableObjectInstanceDescriptor::GetLayer"));

	return FMultilayerProjectorLayer();
}
 
 
void FCustomizableObjectInstanceDescriptor::UpdateLayer(const FName& ProjectorParamName, int32 Index, const FMultilayerProjectorLayer& Layer)
{
	LogDeprecatedRangeFunction(TEXT("FCustomizableObjectInstanceDescriptor::UpdateLayer"));
}
 
 
#undef RETURN_ON_CO_UNCOMPILED
