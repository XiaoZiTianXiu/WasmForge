// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "NiagaraMessageDataBase.generated.h"

UCLASS(MinimalAPI)
class UNiagaraMessageDataBase : public UObject
{
	GENERATED_BODY()

public:
	UNiagaraMessageDataBase() = default;

	virtual bool GetAllowDismissal() const { return false; }

#if WITH_EDITORONLY_DATA
	NIAGARA_API virtual bool Equals(const UNiagaraMessageDataBase* Other) const;
#endif
};
