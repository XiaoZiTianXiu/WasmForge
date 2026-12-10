// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SmartObjectTypes.h"
#include "EnvironmentQuery/EnvQueryTypes.h"
#include "EnvironmentQuery/Items/EnvQueryItemType_VectorBase.h"
#include "EnvQueryItemType_SmartObject.generated.h"


/** An item of the Smart Objects EQS generator: a slot that matched the query, with its location. */
USTRUCT(meta = (PythonType))
struct FSmartObjectSlotEQSItem
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	FVector Location = FVector::ZeroVector;

	UPROPERTY(meta = (PythonReadOnly))
	FSmartObjectHandle SmartObjectHandle;

	UPROPERTY(meta = (PythonReadOnly))
	FSmartObjectSlotHandle SlotHandle;

	FSmartObjectSlotEQSItem() = default;

	FSmartObjectSlotEQSItem(const FVector InLocation, const FSmartObjectHandle InSmartObjectHandle, const FSmartObjectSlotHandle InSlotHandle)
		: Location(InLocation), SmartObjectHandle(InSmartObjectHandle), SlotHandle(InSlotHandle)
	{}

	inline operator FVector() const { return Location; }

	bool operator==(const FSmartObjectSlotEQSItem& Other) const
	{
		return SmartObjectHandle == Other.SmartObjectHandle && SlotHandle == Other.SlotHandle;
	}
};

/** Items for the same slot are equal wherever they were found: reflection-based comparisons (and Python) use operator==. */
template<>
struct TStructOpsTypeTraits<FSmartObjectSlotEQSItem> : public TStructOpsTypeTraitsBase2<FSmartObjectSlotEQSItem>
{
	enum
	{
		WithIdenticalViaEquality = true,
	};
};


UCLASS(MinimalAPI)
class UEnvQueryItemType_SmartObject : public UEnvQueryItemType_VectorBase
{
	GENERATED_BODY()
public:
	typedef FSmartObjectSlotEQSItem FValueType;

	SMARTOBJECTSMODULE_API UEnvQueryItemType_SmartObject();

	static SMARTOBJECTSMODULE_API const FSmartObjectSlotEQSItem& GetValue(const uint8* RawData);
	static SMARTOBJECTSMODULE_API void SetValue(uint8* RawData, const FSmartObjectSlotEQSItem& Value);

	SMARTOBJECTSMODULE_API virtual FVector GetItemLocation(const uint8* RawData) const override;
	SMARTOBJECTSMODULE_API virtual FString GetDescription(const uint8* RawData) const override;
};
