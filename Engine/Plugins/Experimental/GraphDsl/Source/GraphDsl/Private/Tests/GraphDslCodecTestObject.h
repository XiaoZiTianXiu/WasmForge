// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/SubclassOf.h"
#include "UObject/Object.h"
#include "UObject/UnrealType.h"

#include "GraphDslCodecTestObject.generated.h"

/** Enum entries for property-codec tests. Inf resembles a float literal and therefore requires
 * string-literal rendering. Unreal Header Tool requires these declarations outside test guards. */
UENUM()
enum class EGraphDslCodecTestKind : uint8
{
	Normal,
	Inf,
};

// Nested struct used by the property-codec tests. Unreal Header Tool requires it outside test guards.
USTRUCT()
struct FGraphDslCodecTestStruct
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Count = 0;

	UPROPERTY()
	FString Label;

	UPROPERTY(Transient)
	bool bShown = false;
};

// A struct without native Make/Break holding one that has them.
USTRUCT()
struct FGraphDslCodecTestPose
{
	GENERATED_BODY()

	UPROPERTY()
	FTransform Transform = FTransform::Identity;
};

// Properties exercised by GraphDsl.Core.PropertyCodec, initialized to their class defaults.
UCLASS()
class UGraphDslCodecTestObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	bool bFlag = false;

	UPROPERTY()
	int32 Count = 7;

	UPROPERTY()
	uint8 Byte = 0;

	UPROPERTY()
	float Scale = 1.5f;

	UPROPERTY()
	FString Label;

	UPROPERTY()
	FName Id;

	UPROPERTY()
	FText Caption;

	UPROPERTY()
	EGraphDslCodecTestKind Kind = EGraphDslCodecTestKind::Normal;

	UPROPERTY()
	FVector Location = FVector::ZeroVector;

	UPROPERTY()
	FLinearColor Tint = FLinearColor::White;

	UPROPERTY()
	TArray<int32> Values;

	UPROPERTY()
	TSet<FName> Tags;

	UPROPERTY()
	TMap<FString, int32> Weights;

	UPROPERTY()
	FGraphDslCodecTestStruct Nested;

	UPROPERTY()
	FRotator Rotation = FRotator::ZeroRotator;

	UPROPERTY()
	FTransform Transform = FTransform::Identity;

	UPROPERTY()
	FInstancedStruct Instanced;

	UPROPERTY()
	TInstancedStruct<FGraphDslCodecTestStruct> TypedInstanced;

	// Fixed-size C array (ArrayDim == 4), all zero-initialized by default.
	UPROPERTY()
	int32 Slots[4] = {};

	/** Fixed-size array of non-trivial elements, used to verify that per-element scratch writes do
	 * not overwrite adjacent elements. */
	UPROPERTY()
	FVector Points[2] = { FVector::ZeroVector, FVector::ZeroVector };
};

// Instanced payload whose owner callback recreates it with a non-default factory value.
UCLASS()
class UGraphDslCodecTestPayload : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Test")
	bool bFactoryFlag = false;

	UPROPERTY(EditAnywhere, Category = "Test")
	int32 Amount = 0;
};

UCLASS()
class UGraphDslCodecTestPayloadVariant : public UGraphDslCodecTestPayload
{
	GENERATED_BODY()
};

// A payload referencing its own default subobject, like an actor and its root component.
UCLASS()
class UGraphDslCodecTestPayloadWithPart : public UGraphDslCodecTestPayload
{
	GENERATED_BODY()

public:
	UGraphDslCodecTestPayloadWithPart() { PartRef = CreateDefaultSubobject<UGraphDslCodecTestPayload>(TEXT("Part")); }

	UPROPERTY(EditAnywhere, Category = "Test")
	TObjectPtr<UObject> PartRef;
};

// Reference properties whose written text names an object or class path.
UCLASS()
class UGraphDslCodecTestReferences : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TObjectPtr<UObject> ObjectRef;

	UPROPERTY()
	TSubclassOf<UObject> ClassRef;

	UPROPERTY()
	TSoftObjectPtr<UObject> SoftObjectRef;

	UPROPERTY()
	TSoftClassPtr<UObject> SoftClassRef;
};

// Owner pairing a class selector with an instanced property, like engine renderer templates.
UCLASS()
class UGraphDslCodecTestSelectorOwner : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Instanced, Category = "Test")
	TObjectPtr<UGraphDslCodecTestPayload> Payload;

	UPROPERTY(EditAnywhere, Category = "Test")
	TSubclassOf<UGraphDslCodecTestPayload> PayloadType;

	// Number of selector-change callbacks observed; not reflected on purpose.
	int32 SelectorCallbackCount = 0;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override
	{
		Super::PostEditChangeProperty(Event);
		if (Event.Property != nullptr
			&& Event.Property->GetFName() == GET_MEMBER_NAME_CHECKED(UGraphDslCodecTestSelectorOwner, PayloadType))
		{
			++SelectorCallbackCount;
			Payload = nullptr;
			if (*PayloadType != nullptr)
			{
				Payload = NewObject<UGraphDslCodecTestPayload>(this, *PayloadType, NAME_None, RF_Transactional);
				// The factory state a callback-built instance carries beyond class defaults.
				Payload->bFactoryFlag = true;
			}
		}
	}
#endif
};
