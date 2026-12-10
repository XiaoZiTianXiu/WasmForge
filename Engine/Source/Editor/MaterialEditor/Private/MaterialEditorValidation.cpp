// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialEditorValidation.h"

#include "Editor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MaterialEditorValidation)

void UMaterialEditorValidationSubsystem::AddValidator(UMaterialEditorValidatorBase* InValidator)
{
	Validators.AddUnique(InValidator);
}

void UMaterialEditorValidationSubsystem::RemoveValidator(UMaterialEditorValidatorBase* InValidator)
{
	Validators.Remove(InValidator);
}

bool UMaterialEditorValidationSubsystem::Validate(UMaterialInterface* InMaterial, FMaterialEditorValidatorContext& InContext) const
{
	for (UMaterialEditorValidatorBase* Validator : Validators)
	{
		if (Validator != nullptr && !Validator->Validate(InMaterial, InContext))
		{
			// Return false on first validation failure.
			return false;
		}
	}
	return true;
}
