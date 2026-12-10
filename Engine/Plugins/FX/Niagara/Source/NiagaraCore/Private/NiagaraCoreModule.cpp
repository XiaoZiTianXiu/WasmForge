// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraCoreModule.h"
#include "Modules/ModuleManager.h"
#include "NiagaraDataInterfaceBase.h"

IMPLEMENT_MODULE(INiagaraCoreModule, NiagaraCore);

IMPLEMENT_TYPE_LAYOUT(FNiagaraDataInterfaceParametersCS);

IMPLEMENT_EXPORTED_INTRINSIC_TYPE_LAYOUT(TIndexedPtr<UNiagaraDataInterfaceBase>);

UNiagaraDataInterfaceBase::UNiagaraDataInterfaceBase(class FObjectInitializer const & Initializer)
{

}

//////////////////////////////////////////////////////////////////////////

//TODO: This does not need a custom serialize. It's only here as it's called by another custom serialize that itself is pointless
//TODO: Rip these out to get back to tagged property serialize.

bool FNiagaraVariableCommonReference::Serialize(FArchive& Ar)
{
	Ar << Name;
	Ar << UnderlyingType;
	return true;
}
