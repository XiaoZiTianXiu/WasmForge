// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Internationalization/TextGeneratorBase.h"

#include "CoreTypes.h"
#include "Misc/AssertionMacros.h"
#include "UObject/NameTypes.h"
#include "UObject/UnrealNames.h"

FName FTextGeneratorBase::GetTypeID() const
{
	return NAME_None;
}

void FTextGeneratorBase::Serialize(FStructuredArchive::FRecord Record)
{
	checkf(false, TEXT("Serialization is not supported for this text generator type"));
}
