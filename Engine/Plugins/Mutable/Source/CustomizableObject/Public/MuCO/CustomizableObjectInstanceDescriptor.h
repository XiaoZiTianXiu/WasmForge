// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCO/MultilayerProjector.h"
#include "MuCO/CustomizableObjectParameterTypeDefinitions.h"
#include "Math/RandomStream.h"
#include "Misc/Optional.h"

#include "CustomizableObjectInstanceDescriptor.generated.h"

#define UE_API CUSTOMIZABLEOBJECT_API

class UTexture;
enum class ECustomizableObjectProjectorType : uint8;

class FArchive;
class UCustomizableInstancePrivate;
class UCustomizableObject;
class UCustomizableObjectInstance;
class UMaterialInterface;
class FDescriptorHash;
class FMutableUpdateCandidate;

typedef TMap<const UCustomizableObjectInstance*, FMutableUpdateCandidate> FMutableInstanceUpdateMap;

namespace UE::Mutable::Private
{
	template<typename Type>
	class Ptr;

	class FModel;
}


// Value of a single parameter, together with the Id of the parameter.

USTRUCT()
struct FMutableBoolParameterValues
{
	GENERATED_BODY()

	using ValueType = bool;

	UPROPERTY()
	bool Value = false;

	UPROPERTY()
	FGuid Id;
};

USTRUCT()
struct FMutableIntParameterValues
{
	GENERATED_BODY()

	using ValueType = FString;

	/** Option name. */
	UPROPERTY()
	FString Value;

	UPROPERTY()
	FGuid Id;
};

USTRUCT()
struct FMutableFloatParameterValues
{
	GENERATED_BODY()

	using ValueType = float;

	UPROPERTY()
	float Value = 0.0f;

	UPROPERTY()
	FGuid Id;
};

USTRUCT()
struct FMutableTextureParameterValues
{
	GENERATED_BODY()

	using ValueType = TObjectPtr<UTexture>;

	UPROPERTY()
	TObjectPtr<UTexture> Value;

	UPROPERTY()
	FGuid Id;
};

USTRUCT()
struct FMutableSkeletalMeshParameterValues
{
	GENERATED_BODY()

	using ValueType = TObjectPtr<USkeletalMesh>;

	UPROPERTY()
	TObjectPtr<USkeletalMesh> Value;

	UPROPERTY()
	FGuid Id;
};

USTRUCT()
struct FMutableAnimClassParameterValues
{
	GENERATED_BODY()

	using ValueType = TSubclassOf<UAnimInstance>;

	UPROPERTY()
	TSubclassOf<UAnimInstance> Value;

	UPROPERTY()
	FGuid Id;
};

USTRUCT()
struct FMutableMaterialParameterValues
{
	GENERATED_BODY()

	using ValueType = TObjectPtr<UMaterialInterface>;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> Value;

	UPROPERTY()
	FGuid Id;
};

USTRUCT()
struct FMutableVectorParameterValues
{
	GENERATED_BODY()

	using ValueType = FLinearColor;

	UPROPERTY()
	FLinearColor Value = FLinearColor(ForceInit);

	UPROPERTY()
	FGuid Id;
};

USTRUCT()
struct FMutableProjectorParameterValues
{
	GENERATED_BODY()

	using ValueType = FCustomizableObjectProjector;

	UPROPERTY()
	FCustomizableObjectProjector Value;

	UPROPERTY()
	FGuid Id;
};

USTRUCT()
struct FMutableTransformParameterValues
{
	GENERATED_BODY()

	using ValueType = FTransform;

	UPROPERTY()
	FTransform Value;

	UPROPERTY()
	FGuid Id;
};

USTRUCT()
struct FMutablePrimitiveParameterValues
{
	GENERATED_BODY()

	using ValueType = TInstancedStruct<FCustomizableObjectPrimitive>;

	UPROPERTY()
	TInstancedStruct<FCustomizableObjectPrimitive> Value;

	UPROPERTY()
	FGuid Id;
};

USTRUCT()
struct FMutableExternalTypeParameterValues
{
	GENERATED_BODY()

	using ValueType = FInstancedStruct;

	UPROPERTY()
	FInstancedStruct Value;

	UPROPERTY()
	FGuid Id;
};


/** Internal use only! Currently in /Public due to UCustomizableObjectInstance::Descriptor.
 *
 * Set of parameters + state that defines a CustomizableObjectInstance.
 *
 * This object has the same parameters + state interface as UCustomizableObjectInstance.
 * UCustomizableObjectInstance must share the same interface. Any public methods added here should also end up in the Instance. */
USTRUCT()
struct FCustomizableObjectInstanceDescriptor
{
	GENERATED_BODY()

	FCustomizableObjectInstanceDescriptor() = default;
	
	UE_API explicit FCustomizableObjectInstanceDescriptor(UCustomizableObject& Object);

	/** See UCustomizableObjectInstance::SaveDescriptor. */
	UE_API void SaveDescriptor(FArchive &Ar, bool bUseCompactDescriptor);

	/** See UCustomizableObjectInstance::LoadDescriptor. */
	UE_API void LoadDescriptor(FArchive &Ar);

	// Could return nullptr in some rare situations, so check first
	UE_API UCustomizableObject* GetCustomizableObject() const;

	UE_API void SetCustomizableObject(UCustomizableObject* InCustomizableObject);
	
	UE_API bool GetBuildParameterRelevancy() const;
	
	UE_API void SetBuildParameterRelevancy(bool Value);
	
	/** Update all parameters to be up to date with the Mutable Core parameters. */
	UE_API void ReloadParameters();

	// ------------------------------------------------------------
	// FParameters
	// ------------------------------------------------------------
	
	UE_API bool HasAnyParameters() const;

	UE_API FString GetIntParameterSelectedOption(const FString& ParamName, int32 RangeIndex = -1) const;

	UE_API void SetIntParameterSelectedOption(const FString& ParamName, const FString& SelectedOptionName, int32 RangeIndex = -1);

	UE_API float GetFloatParameterSelectedOption(const FString& FloatParamName, int32 RangeIndex = -1) const;

	UE_API void SetFloatParameterSelectedOption(const FString& FloatParamName, float FloatValue, int32 RangeIndex = -1);

	UE_API UTexture* GetTextureParameterSelectedOption(const FString& TextureParamName, int32 RangeIndex) const;

	UE_API void SetTextureParameterSelectedOption(const FString& TextureParamName, UTexture* TextureValue, int32 RangeIndex);
	
	UE_API USkeletalMesh* GetSkeletalMeshParameterSelectedOption(const FString& SkeletalMeshParamName, int32 RangeIndex = -1) const;

	UE_API void SetSkeletalMeshParameterSelectedOption(const FString& SkeletalMeshParamName, USkeletalMesh* SkeletalMeshValue, int32 RangeIndex = -1);

	UE_API TSubclassOf<UAnimInstance> GetAnimClassParameterSelectedOption(const FString& AnimClassParamName, int32 RangeIndex = -1) const;

	UE_API void SetAnimClassParameterSelectedOption(const FString& AnimClassParamName, TSubclassOf<UAnimInstance> AnimClassValue, int32 RangeIndex = -1);

	UE_API UMaterialInterface* GetMaterialParameterSelectedOption(const FString& MaterialMeshParamName, int32 RangeIndex = -1) const;

	UE_API FInstancedStruct GetExternalTypeParameterSelectedOption(const FString& ExternalTypeParamName, int32 RangeIndex = -1) const;
	
	UE_API void SetExternalTypeParameterSelectedOption(const FString& ParamName, const FInstancedStruct& Value, int32 RangeIndex = -1);
	
	UE_API void SetMaterialParameterSelectedOption(const FString& MaterialParamName, UMaterialInterface* MaterialValue, int32 RangeIndex = -1);

	UE_API FTransform GetTransformParameterSelectedOption(const FString& TransformParamName) const;

	UE_API void SetTransformParameterSelectedOption(const FString& TransformParamName, const FTransform& TransformValue);

	UE_API bool GetBoolParameterSelectedOption(const FString& BoolParamName) const;

	UE_API void SetBoolParameterSelectedOption(const FString& BoolParamName, bool BoolValue);

	UE_API FVector4f GetVectorParameterSelectedOption(const FString& BoolParamName) const;
	
	UE_API void SetVectorParameterSelectedOption(const FString& VectorParamName, const FVector4f& VectorValue);

	UE_API TInstancedStruct<FCustomizableObjectPrimitive> GetPrimitiveParameterSelectedOption(const FString& PrimitiveParamName) const;
	
	UE_API void SetPrimitiveParameterSelectedOption(const FString& PrimitiveParamName, const TInstancedStruct<FCustomizableObjectPrimitive>& PrimitiveValue);

	UE_API void SetProjectorValue(const FString& ProjectorParamName,
		const FVector& Pos, const FVector& Direction, const FVector& Up, const FVector& Scale,
		float Angle,
		int32 RangeIndex = -1);

	UE_API void SetProjectorParameterSelectedOption(const FString& ProjectorParamName, const FCustomizableObjectProjector& ProjectorValue, const int32 RangeIndex = -1);
	
	UE_API void SetProjectorPosition(const FString& ProjectorParamName, const FVector& Pos, int32 RangeIndex = -1);

	UE_API void SetProjectorDirection(const FString& ProjectorParamName, const FVector& Direction, int32 RangeIndex = -1);
	
	UE_API void SetProjectorUp(const FString& ProjectorParamName, const FVector& Up, int32 RangeIndex = -1);

	UE_API void SetProjectorScale(const FString& ProjectorParamName, const FVector& Scale, int32 RangeIndex = -1);

	UE_API void SetProjectorAngle(const FString& ProjectorParamName, float Angle, int32 RangeIndex = -1);
	
	UE_API void GetProjectorValue(const FString& ProjectorParamName,
		FVector& OutPos, FVector& OutDirection, FVector& OutUp, FVector& OutScale,
		float& OutAngle, ECustomizableObjectProjectorType& OutType,
		int32 RangeIndex = -1) const;

	UE_API void GetProjectorValueF(const FString& ProjectorParamName,
		FVector3f& OutPos, FVector3f& OutDirection, FVector3f& OutUp, FVector3f& OutScale,
		float& OutAngle, ECustomizableObjectProjectorType& OutType,
		int32 RangeIndex = -1) const;

	UE_API FVector GetProjectorPosition(const FString & ParamName, int32 RangeIndex = -1) const;

	UE_API FVector GetProjectorDirection(const FString & ParamName, int32 RangeIndex = -1) const;

	UE_API FVector GetProjectorUp(const FString & ParamName, int32 RangeIndex = -1) const;

	UE_API FVector GetProjectorScale(const FString & ParamName, int32 RangeIndex = -1) const;

	UE_API float GetProjectorAngle(const FString& ParamName, int32 RangeIndex = -1) const;

	UE_API ECustomizableObjectProjectorType GetProjectorParameterType(const FString& ParamName, int32 RangeIndex = -1) const;

	UE_API FCustomizableObjectProjector GetProjectorParameterSelectedOption(const FString& ParamName, int32 RangeIndex = -1) const;
	
	UE_DEPRECATED(5.9, "Ranges are no longer supported. This function has no effect.")
	UE_API int32 GetProjectorValueRange(const FString& ParamName) const;

	UE_DEPRECATED(5.9, "Ranges are no longer supported. This function has no effect.")
	UE_API int32 GetFloatValueRange(const FString& ParamName) const;

	UE_DEPRECATED(5.9, "Ranges are no longer supported. This function has no effect.")
	UE_API int32 GetTextureValueRange(const FString& ParamName) const;

	UE_DEPRECATED(5.9, "Ranges are no longer supported. This function has no effect.")
	UE_API int32 AddValueToFloatRange(const FString& ParamName);

	UE_DEPRECATED(5.9, "Ranges are no longer supported. This function has no effect.")
	UE_API int32 AddValueToTextureRange(const FString& ParamName);

	UE_DEPRECATED(5.9, "Ranges are no longer supported. This function has no effect.")
	UE_API int32 AddValueToProjectorRange(const FString& ParamName);

	UE_DEPRECATED(5.9, "Ranges are no longer supported. This function has no effect.")
	UE_API int32 RemoveValueFromFloatRange(const FString& ParamName, int32 RangeIndex = -1);

	UE_DEPRECATED(5.9, "Ranges are no longer supported. This function has no effect.")
	UE_API int32 RemoveValueFromTextureRange(const FString& ParamName);

	UE_DEPRECATED(5.9, "Ranges are no longer supported. This function has no effect.")
	UE_API int32 RemoveValueFromTextureRange(const FString& ParamName, int32 RangeIndex);
	
	UE_DEPRECATED(5.9, "Ranges are no longer supported. This function has no effect.")
	UE_API int32 RemoveValueFromProjectorRange(const FString& ParamName, int32 RangeIndex = -1);

	UE_API FString GetCurrentState() const;

	UE_API void SetCurrentState(const FString& StateName);

	UE_API void SetRandomValues();
	
	UE_API void SetRandomValuesFromStream(const FRandomStream& InStream);

	UE_API void SetDefaultValue(const FString& ParamName);

	UE_API void SetDefaultValues();
	
	UE_DEPRECATED(5.9, "Multilayer projectors rely on ranges, which are no longer supported. This function has no effect.")
	UE_API bool IsMultilayerProjector(const FString& ParamName) const;

	UE_DEPRECATED(5.9, "Multilayer projectors rely on ranges, which are no longer supported. This function has no effect.")
	UE_API int32 NumProjectorLayers(const FName& ParamName) const;

	UE_DEPRECATED(5.9, "Multilayer projectors rely on ranges, which are no longer supported. This function has no effect.")
	UE_API void CreateLayer(const FName& ParamName, int32 Index);

	UE_DEPRECATED(5.9, "Multilayer projectors rely on ranges, which are no longer supported. This function has no effect.")
	UE_API void RemoveLayerAt(const FName& ParamName, int32 Index);

	UE_DEPRECATED(5.9, "Multilayer projectors rely on ranges, which are no longer supported. This function has no effect.")
	UE_API FMultilayerProjectorLayer GetLayer(const FName& ParamName, int32 Index) const;

	UE_DEPRECATED(5.9, "Multilayer projectors rely on ranges, which are no longer supported. This function has no effect.")
	UE_API void UpdateLayer(const FName& ParamName, int32 Index, const FMultilayerProjectorLayer& Layer);

	UE_API FString ToString() const;
	
	UPROPERTY()
	TObjectPtr<UCustomizableObject> CustomizableObject = nullptr;
	
	UPROPERTY()
	TMap<FString, FMutableBoolParameterValues> BoolParameterValues;

	UPROPERTY()
	TMap<FString, FMutableIntParameterValues> IntParameterValues;

	UPROPERTY()
	TMap<FString, FMutableFloatParameterValues> FloatParameterValues;

	UPROPERTY()
	TMap<FString, FMutableTextureParameterValues> TextureParameterValues;

	UPROPERTY()
	TMap<FString, FMutableSkeletalMeshParameterValues> SkeletalMeshParameterValues;

	UPROPERTY()
	TMap<FString, FMutableAnimClassParameterValues> AnimClassParameterValues;

	UPROPERTY()
	TMap<FString, FMutableMaterialParameterValues> MaterialParameterValues;

	UPROPERTY()
	TMap<FString, FMutableVectorParameterValues> VectorParameterValues;

	UPROPERTY()
	TMap<FString, FMutableProjectorParameterValues> ProjectorParameterValues;

	UPROPERTY()
	TMap<FString, FMutableTransformParameterValues> TransformParameterValues;

	UPROPERTY()
	TMap<FString, FMutablePrimitiveParameterValues> PrimitiveParameterValues;

	UPROPERTY()
	TMap<FString, FMutableExternalTypeParameterValues> ExternalTypeParameterValues;

#if WITH_EDITORONLY_DATA
	// Deprecated properties. Converted by UCustomizableObjectInstance::Serialize.
	UPROPERTY()
	TArray<FCustomizableObjectBoolParameterValue> BoolParameters_DEPRECATED;

	UPROPERTY()
	TArray<FCustomizableObjectIntParameterValue> IntParameters_DEPRECATED;

	UPROPERTY()
	TArray<FCustomizableObjectFloatParameterValue> FloatParameters_DEPRECATED;

	UPROPERTY()
	TArray<FCustomizableObjectTextureParameterValue> TextureParameters_DEPRECATED;

	UPROPERTY()
	TArray<FCustomizableObjectSkeletalMeshParameterValue> SkeletalMeshParameters_DEPRECATED;

	UPROPERTY()
	TArray<FCustomizableObjectAnimClassParameterValue> AnimClassParameters_DEPRECATED;

	UPROPERTY()
	TArray<FCustomizableObjectMaterialParameterValue> MaterialParameters_DEPRECATED;

	UPROPERTY()
	TArray<FCustomizableObjectVectorParameterValue> VectorParameters_DEPRECATED;

	UPROPERTY()
	TArray<FCustomizableObjectProjectorParameterValue> ProjectorParameters_DEPRECATED;

	UPROPERTY()
	TArray<FCustomizableObjectTransformParameterValue> TransformParameters_DEPRECATED;

	UPROPERTY()
	TArray<FCustomizableObjectPrimitiveParameterValue> PrimitiveParameters_DEPRECATED;

	UPROPERTY()
	TArray<FCustomizableObjectExternalTypeParameterValue> ExternalTypeParameters_DEPRECATED;
#endif

	/** Name of the state. If it is not set the default state of the compiled Customizable Object (the first one) is used. Unknown states are validated when the update starts. */
	UPROPERTY()
	TOptional<FString> State;
	
	/** If this is set to true, when updating the instance an additional step will be performed to calculate the list of instance parameters that are relevant for the current parameter values. */
	bool bBuildParameterRelevancy = false;

private:
	/** Serializes the values set in the descriptor, by name. Does not require the Customizable Object. */
	void SerializeParameterValues(FArchive& Ar);

	/** Serializes the value of a parameter of the compiled Customizable Object, without its name. */
	void SerializeCompactParameterValue(FArchive& Ar, int32 ModelParameterIndex);

	/** Whether the parameter has been set, with the given type. */
	bool HasParameterValue(const FString& ParamName, EMutableParameterType Type) const;

	/** Sets the parameters of the compiled Customizable Object that have not been set to their default value. */
	void AddDefaultValues();

	/** Removes the values of the parameters that the model does not have, follows renamed parameters and fixes the values that are no longer valid. */
	void PruneParameters(const UE::Mutable::Private::FModel& Model);

	// Friends
	friend FDescriptorHash;
	friend UCustomizableObjectInstance;
	friend UCustomizableInstancePrivate;
	friend FMultilayerProjector;
	friend FMutableUpdateCandidate;
};

#undef UE_API
