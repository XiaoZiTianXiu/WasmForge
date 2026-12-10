// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"

#include "PropertyAccessCheckTests.generated.h"

#if WITH_EDITORONLY_DATA

UCLASS()
class UPropertyAccessCheckTestObject : public UObject
{
	GENERATED_BODY()

public:
	/** Always settable. */
	UPROPERTY(EditAnywhere, Category = "Test")
	int32 AlwaysEditable = 0;

	/** Read-only in the editor (VisibleAnywhere => CPF_EditConst). */
	UPROPERTY(VisibleAnywhere, Category = "Test")
	int32 ReadOnlyProperty = 0;

	/** Gates GatedByBool below. */
	UPROPERTY(EditAnywhere, Category = "Test")
	bool bGateEnabled = true;

	/** Disabled unless bGateEnabled is true. */
	UPROPERTY(EditAnywhere, Category = "Test", meta = (EditCondition = "bGateEnabled"))
	int32 GatedByBool = 0;

	/** Denied via CanEditChange when bBlockEdit is true. */
	UPROPERTY(EditAnywhere, Category = "Test")
	int32 GatedByCanEditChange = 0;

	/** Editable on instances only (CPF_DisableEditOnTemplate) - denied when the owner is a template. */
	UPROPERTY(EditInstanceOnly, Category = "Test")
	int32 InstanceOnlyProperty = 0;

	/** Editable on templates/CDOs only (CPF_DisableEditOnInstance) - denied when the owner is an instance. */
	UPROPERTY(EditDefaultsOnly, Category = "Test")
	int32 DefaultsOnlyProperty = 0;

	/** Not exposed to editor or Blueprint (no edit/visible specifier) - AccessProtected. */
	UPROPERTY()
	int32 NonEditableProperty = 0;

	/** Test switch (deliberately not a UPROPERTY) toggling the CanEditChange override. */
	bool bBlockEdit = false;

#if WITH_EDITOR
	virtual bool CanEditChange(const FProperty* InProperty) const override
	{
		if (bBlockEdit && InProperty
			&& InProperty->GetFName() == GET_MEMBER_NAME_CHECKED(UPropertyAccessCheckTestObject, GatedByCanEditChange))
		{
			return false;
		}
		return Super::CanEditChange(InProperty);
	}
#endif
};

/** Fixture for the struct-data path: OwnerStruct + ContainerMemory, with or without an owning UObject. */
USTRUCT()
struct FPropertyAccessCheckTestStruct
{
	GENERATED_BODY()

	/** Gates StructGatedByBool below. */
	UPROPERTY(EditAnywhere, Category = "Test")
	bool bStructGate = true;

	/** Disabled unless bStructGate is true. */
	UPROPERTY(EditAnywhere, Category = "Test", meta = (EditCondition = "bStructGate"))
	int32 StructGatedByBool = 0;

	/** Always settable. */
	UPROPERTY(EditAnywhere, Category = "Test")
	int32 StructAlwaysEditable = 0;

	/** Denied via the owning object's CanEditChange, so only reachable when an OwnerObject is supplied. */
	UPROPERTY(EditAnywhere, Category = "Test")
	int32 StructGatedByOwner = 0;
};

/**
 * Fixture for the struct-member-through-an-owner path: a struct property whose member the owning object
 * denies. Denial is unconditional so nothing here can be used to suppress a gate from script.
 */
UCLASS()
class UPropertyAccessCheckStructOwnerObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Test")
	FPropertyAccessCheckTestStruct StructProperty;

#if WITH_EDITOR
	virtual bool CanEditChange(const FProperty* InProperty) const override
	{
		if (InProperty
			&& InProperty->GetFName() == GET_MEMBER_NAME_CHECKED(FPropertyAccessCheckTestStruct, StructGatedByOwner))
		{
			return false;
		}
		return Super::CanEditChange(InProperty);
	}
#endif
};

#endif // WITH_EDITORONLY_DATA
