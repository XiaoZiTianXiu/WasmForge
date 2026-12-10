// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NiagaraTypes.h"
#include "NiagaraDataChannelVariable.generated.h"

USTRUCT(BlueprintType)
struct FNiagaraDataChannelVariable : public FNiagaraVariableBase
{
	GENERATED_USTRUCT_BODY()
	
	bool Serialize(FArchive& Ar);

#if WITH_EDITORONLY_DATA
	
	/** Can be used to track renamed data channel variables */
	UPROPERTY(meta=(IgnoreForMemberInitializationTest))
	FGuid Version = FGuid::NewGuid();

	NIAGARA_API static bool IsAllowedType(const FNiagaraTypeDefinition& Type);
#endif
	
	NIAGARA_API static FNiagaraTypeDefinition ToDataChannelType(const FNiagaraTypeDefinition& Type);

};

template<>
struct TStructOpsTypeTraits<FNiagaraDataChannelVariable> : public TStructOpsTypeTraitsBase2<FNiagaraDataChannelVariable>
{
	enum
	{
		WithSerializer = true,
	};
};