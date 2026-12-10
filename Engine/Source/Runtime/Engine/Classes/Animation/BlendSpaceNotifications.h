// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ObjectPtr.h"

#include "BlendSpaceNotifications.generated.h"

class UAnimSequence;
class UBlendSpace;

/** What a blend space modification notification is about */
UENUM(BlueprintType)
enum class EBlendSpaceNotifyType : uint8
{
	/** A sample has been added. Type of payload: FBlendSpaceSampleAddedPayload */
	SampleAdded,

	/** A sample has been removed, or every sample (SampleIndex INDEX_NONE). Type of payload: FBlendSpaceSamplePayload */
	SampleRemoved,

	/** A sample has been moved. Type of payload: FBlendSpaceSamplePayload */
	SampleMoved,

	/** A sample its animation has been replaced. Type of payload: FBlendSpaceSampleReplacedPayload */
	SampleReplaced,

	/** The animation, the position or the settings of one sample changed. Type of payload: FBlendSpaceSamplePayload */
	SampleUpdated,

	/** An axis has been replaced. Type of payload: FBlendSpaceAxisPayload */
	AxisChanged,

	/** An undo or redo changed the blend space. Type of payload: FBlendSpaceEmptyPayload */
	UndoRedo,

	/** Indicates a bracket has been opened. Type of payload: FBlendSpaceEmptyPayload */
	BracketOpened,

	/** Indicates a bracket has been closed. Type of payload: FBlendSpaceEmptyPayload */
	BracketClosed,
};

USTRUCT(BlueprintType)
struct FBlendSpaceEmptyPayload
{
	GENERATED_BODY()
};

USTRUCT(BlueprintType)
struct FBlendSpaceSamplePayload : public FBlendSpaceEmptyPayload
{
	GENERATED_BODY()

	/** Index of the sample */
	UPROPERTY(BlueprintReadOnly, Category = Payload)
	int32 SampleIndex = INDEX_NONE;
};

USTRUCT(BlueprintType)
struct FBlendSpaceSampleAddedPayload : public FBlendSpaceSamplePayload
{
	GENERATED_BODY()

	/** Animation the new sample plays */
	UPROPERTY(BlueprintReadOnly, Category = Payload)
	TObjectPtr<UAnimSequence> Animation = nullptr;

	/** Index of the sample a duplicate copied, INDEX_NONE for any other add */
	UPROPERTY(BlueprintReadOnly, Category = Payload)
	int32 SourceSampleIndex = INDEX_NONE;
};

USTRUCT(BlueprintType)
struct FBlendSpaceSampleReplacedPayload : public FBlendSpaceSamplePayload
{
	GENERATED_BODY()

	/** Animation the sample plays now */
	UPROPERTY(BlueprintReadOnly, Category = Payload)
	TObjectPtr<UAnimSequence> Animation = nullptr;
};

USTRUCT(BlueprintType)
struct FBlendSpaceAxisPayload : public FBlendSpaceEmptyPayload
{
	GENERATED_BODY()

	/** Index of the axis */
	UPROPERTY(BlueprintReadOnly, Category = Payload)
	int32 AxisIndex = INDEX_NONE;
};

USTRUCT(BlueprintType)
struct FBlendSpaceNotifyPayload
{
	GENERATED_BODY()

	/** Returns the typed contained payload data if the stored type matches */
	template<typename PayloadType>
	const PayloadType& GetPayload() const
	{
		const PayloadType* TypedPayload = Payload.GetPtr<PayloadType>();
		check(TypedPayload);
		return *TypedPayload;
	}

	/** The payload the notify type names (see EBlendSpaceNotifyType), owned by this notification */
	UPROPERTY(BlueprintReadOnly, Category = Payload)
	FInstancedStruct Payload;
};

DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnBlendSpaceModified, UBlendSpace* /*BlendSpace*/, EBlendSpaceNotifyType /*NotifyType*/, const FBlendSpaceNotifyPayload& /*Payload*/);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnBlendSpaceModifiedDynamic, UBlendSpace*, BlendSpace, EBlendSpaceNotifyType, NotifyType, const FBlendSpaceNotifyPayload&, Payload);
