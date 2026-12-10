// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Engine/DeveloperSettings.h"
#include "Containers/EnumAsByte.h"
#include "Engine/DeveloperSettings.h"
#include "UObject/Object.h"
#include "Math/Color.h"
#include "Containers/Array.h"

#include "SelectionSetsSettings.generated.h"


#define UE_API CONTROLRIGEDITOR_API


/** Serializable options for animation mode selection sets. */
UCLASS(MinimalAPI, config=EditorPerProjectUserSettings)
class USelectionSetsSettings : public UDeveloperSettings
{
public:
	GENERATED_BODY()

	UE_API USelectionSetsSettings();

	const TArray<FLinearColor>& GetCustomColors() const { return CustomColors; }

protected:

	/** Set of colors to use for selection sets*/
	UPROPERTY(config, EditAnywhere, Category="Colors")
	TArray<FLinearColor> CustomColors;

private:


};

#undef UE_API
