// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaAttribute.h"
#include "AvaNameAttribute.generated.h"

/** Attribute that holds a name */
UCLASS(MinimalAPI, DisplayName="Name Attribute")
class UAvaNameAttribute : public UAvaAttribute
{
	GENERATED_BODY()

public:
	//~ Begin UAvaAttribute
	AVALANCHEATTRIBUTE_API virtual FText GetDisplayName() const override;
	//~ End UAvaAttribute

	UFUNCTION()
	AVALANCHEATTRIBUTE_API void SetName(FName InName);

	UPROPERTY(EditAnywhere, Setter, Category="Attributes")
	FName Name;
};
