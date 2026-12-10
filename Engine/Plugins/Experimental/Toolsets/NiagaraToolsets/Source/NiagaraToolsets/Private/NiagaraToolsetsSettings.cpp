// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraToolsetsSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NiagaraToolsetsSettings)

FName UNiagaraToolsetsSettings::GetCategoryName() const
{
	return TEXT("Plugins");
}

FName UNiagaraToolsetsSettings::GetSectionName() const
{
	return TEXT("NiagaraToolsetsSettings");
}

FText UNiagaraToolsetsSettings::GetSectionText() const
{
	return NSLOCTEXT("NiagaraToolsetsPlugin", "NiagaraToolsetsSection", "Niagara Toolsets");
}

