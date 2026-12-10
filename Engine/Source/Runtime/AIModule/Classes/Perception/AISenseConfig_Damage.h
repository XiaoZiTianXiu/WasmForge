// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Templates/SubclassOf.h"
#include "Perception/AISense.h"
#include "Perception/AISenseConfig.h"
#include "Perception/AISense_Damage.h"
#include "AISenseConfig_Damage.generated.h"

UCLASS(meta = (DisplayName = "AI Damage sense config"), MinimalAPI)
class UAISenseConfig_Damage : public UAISenseConfig
{
	GENERATED_UCLASS_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sense", NoClear, config)
	TSubclassOf<UAISense_Damage> Implementation;

	AIMODULE_API virtual TSubclassOf<UAISense> GetSenseImplementation() const override;
};
