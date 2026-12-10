// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/UnrealType.h"

/*-----------------------------------------------------------------------------
	FInt64Property.
-----------------------------------------------------------------------------*/

FInt64Property::FInt64Property(FFieldVariant InOwner, const FName& InName)
	: Super(InOwner, InName)
{
}

FInt64Property::FInt64Property(FFieldVariant InOwner, const UECodeGen_Private::FInt64PropertyParams& Prop)
	: Super(InOwner, (const UECodeGen_Private::FPropertyParamsBaseWithOffset&)Prop)
{
}

#if WITH_EDITORONLY_DATA
FInt64Property::FInt64Property(UField* InField)
	: Super(InField)
{
}
#endif // WITH_EDITORONLY_DATA
