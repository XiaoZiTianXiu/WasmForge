// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "Containers/UnrealString.h"

class UNiagaraEmitter;
class UNiagaraSystem;
class FNiagaraSystemViewModel;

namespace FNiagaraEditorTestUtilities
{
	UNiagaraEmitter* CreateEmptyTestEmitter();

	UNiagaraSystem* CreateTestSystemForEmitter(UNiagaraEmitter* Emitter);

	TSharedRef<FNiagaraSystemViewModel> CreateTestSystemViewModelForEmitter(UNiagaraEmitter* Emitter);

	UNiagaraEmitter* LoadEmitter(FString AssetPath);
}

#define ASSERT_TRUE(Expression, FailMessage) \
	if (!(Expression)) \
	{ \
		AddError(FString::Printf(TEXT("ASSERT_TRUE Failed - Message: %s  Expression: %s"), FailMessage, TEXT(#Expression))); \
		return false; \
	}

#define ASSERT_FALSE(Expression, FailMessage) \
	if ((Expression)) \
	{ \
		AddError(FString::Printf(TEXT("ASSERT_FALSE Failed - Message: %s  Expression: %s"), FailMessage, TEXT(#Expression))); \
		return false; \
	}