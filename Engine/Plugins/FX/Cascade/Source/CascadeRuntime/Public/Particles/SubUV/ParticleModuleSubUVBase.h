// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Particles/ParticleModule.h"
#include "ParticleModuleSubUVBase.generated.h"

UCLASS(editinlinenew, hidecategories=Object, abstract, meta=(DisplayName = "SubUV"))
class UParticleModuleSubUVBase : public UParticleModule
{
	GENERATED_UCLASS_BODY()

	// Begin UParticleModule Interface
	virtual EModuleType	GetModuleType() const override { return EPMT_SubUV; }
	//End UParticleModule Interface

};

