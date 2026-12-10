// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraCompileHashVisitor.h"
#include "NiagaraShaderFileHash.h"
#include "ShaderCompilerCore.h"
#include "Misc/Paths.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NiagaraCompileHashVisitor)

bool FNiagaraCompileHashVisitor::UpdateShaderFile(const TCHAR* ShaderFilePath)
{
	const FSHAHash Hash = FNiagaraShaderFileHash::GetShaderFileHash(ShaderFilePath);
	FString SanitizedShaderName(ShaderFilePath);
	SanitizedShaderName.ReplaceCharInline('/', '_');
	SanitizedShaderName.ReplaceCharInline('.', '_');
	return UpdateString(*SanitizedShaderName, Hash.ToString());
}

bool FNiagaraCompileHashVisitor::UpdateString(const TCHAR* InDebugName, FStringView InData)
{
	HashState.Update((const uint8*)InData.GetData(), sizeof(TCHAR) * InData.Len());
#if WITH_EDITORONLY_DATA
	if (LogCompileIdGeneration != 0)
	{
		Values.Top().PropertyKeys.Push(InDebugName);
		Values.Top().PropertyValues.Push(FString(InData));
	}
#endif
	return true;
}
