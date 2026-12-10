// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaStreamSource.h"

#include "MediaStreamSchemeHandlerManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MediaStreamSource)

bool FMediaStreamSource::operator==(const FMediaStreamSource& InOther) const
{
	return Scheme == InOther.Scheme &&
		(Scheme.IsNone() || (Path.Equals(InOther.Path)));
}

TArray<FName> UMediaStreamSourceBlueprintFunctionLibrary::GetSchemeTypes()
{
	return FMediaStreamSchemeHandlerManager::Get().GetSchemeHandlerNames();
}
