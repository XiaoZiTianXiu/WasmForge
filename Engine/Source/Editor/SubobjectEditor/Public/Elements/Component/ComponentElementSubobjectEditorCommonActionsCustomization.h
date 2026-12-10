// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Framework/TypedElementCommonActions.h"
#include "Elements/Framework/TypedElementSubobjectEditorMixin.h"

#define UE_API SUBOBJECTEDITOR_API

class FComponentElementSubobjectEditorCommonActionsCustomization : public FTypedElementCommonActionsCustomization, public FTypedElementSubobjectEditorMixin
{
	using Super = FTypedElementCommonActionsCustomization;

public:
	UE_API virtual void DuplicateElements(ITypedElementWorldInterface* InWorldInterface, TArrayView<const FTypedElementHandle> InElementHandles, UWorld* InWorld, const FVector& InLocationOffset, TArray<FTypedElementHandle>& OutNewElements) override;
};

#undef UE_API
