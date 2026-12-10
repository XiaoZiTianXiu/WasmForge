// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NiagaraScriptHighlight.generated.h"

USTRUCT()
struct FNiagaraScriptHighlight
{
	GENERATED_BODY()

	NIAGARA_API FNiagaraScriptHighlight();

	NIAGARA_API bool IsValid() const;

	UPROPERTY(EditAnywhere, Category = Highlight)
	FLinearColor Color;

	UPROPERTY(EditAnywhere, Category = Highlight)
	FText DisplayName;

	NIAGARA_API bool operator==(const FNiagaraScriptHighlight& Other) const;

#if WITH_EDITORONLY_DATA
	static NIAGARA_API void ArrayToJson(const TArray<FNiagaraScriptHighlight>& InHighlights, FString& OutJson);
	static NIAGARA_API void JsonToArray(const FString& InJson, TArray<FNiagaraScriptHighlight>& OutHighlights);
#endif
};
