// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "UObject/Interface.h"

#if WITH_EDITOR
#include "DetailLayoutBuilder.h"
#endif

#include "DeformableInterface.generated.h"


UINTERFACE(MinimalAPI)
class UDeformableInterface : public UInterface
{
	GENERATED_UINTERFACE_BODY()
};

class IDeformableInterface
{
	GENERATED_IINTERFACE_BODY()

public:


#if WITH_EDITOR
	// Take damage
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) = 0;
#endif

};
