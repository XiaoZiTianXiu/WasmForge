// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"
#include "CinePrestreamingEditorSubsystem.generated.h"

UCLASS(BlueprintType)
class CINEMATICPRESTREAMINGEDITOR_API UCinePrestreamingEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	UCinePrestreamingEditorSubsystem() = default;

	UFUNCTION(BlueprintCallable, Category = "Cinematic Prestreaming|Editor")
	void CreatePackagesFromGeneratedData(TArray<struct FMoviePipelineCinePrestreamingGeneratedData>& InOutData);
};
