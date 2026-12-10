// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OptimusValidatedName.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(OptimusValidatedName)

bool FOptimusValidatedName::IsValid(FString const& InName, FText* OutReason, FText const* InErrorCtx)
{
	static const TCHAR* InvalidCharacters = TEXT("\"\\' ,.|&!~\n\r\t@#/(){}[]=;:^%$`");

	return FName::IsValidXName(InName, InvalidCharacters, OutReason, InErrorCtx);
}

bool FOptimusValidatedName::SerializeFromMismatchedTag(const FPropertyTag& Tag, FStructuredArchive::FSlot Slot)
{
	if (Tag.Type == NAME_NameProperty)
	{
		Slot << Name;
		return true;
	}
	if (Tag.Type == NAME_StrProperty)
	{
		FString InName;
		Slot << InName;
		Name = FName(InName);
		return true;
	}

	return false;
}
