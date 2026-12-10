// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Interface.h"
#include "CompEditorImagePreviewInterface.generated.h"

class UTexture;

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UCompEditorImagePreviewInterface : public UInterface
{
	GENERATED_UINTERFACE_BODY()
};

class COMPOSURE_API ICompEditorImagePreviewInterface
{
	GENERATED_IINTERFACE_BODY()

public:
#if WITH_EDITOR
	virtual void OnBeginPreview() {};
	virtual UTexture* GetEditorPreviewImage() = 0;
	virtual void OnEndPreview() {};
	virtual bool UseImplicitGammaForPreview() const = 0;
#endif
};
