// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LandscapeScriptUtils.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Kismet/KismetSystemLibrary.h"
#include "LandscapePrivate.h"
#include "UObject/Stack.h"
#include "UObject/UnrealType.h"

namespace UE::Landscape
{

void RaiseScriptError(const FString& Message)
{
	if (FFrame::GetThreadLocalTopStackFrame() == nullptr)
	{
		UE_LOGF(LogLandscape, Error, "%ls", *Message);
		return;
	}
	UKismetSystemLibrary::RaiseScriptError(Message);
}

bool RaiseIfNotEditorWorld(const UObject* WorldContextObject)
{
	const UWorld* World = (WorldContextObject != nullptr) ? WorldContextObject->GetWorld() : nullptr;
	if ((World != nullptr) && (World->WorldType == EWorldType::Editor))
	{
		return false;
	}

	const AActor* Actor = Cast<AActor>(WorldContextObject);
	RaiseScriptError(FString::Printf(TEXT("'%s' is not in the editor world. PIE and preview worlds are not supported."),
		(Actor != nullptr) ? *Actor->GetActorNameOrLabel() : *GetNameSafe(WorldContextObject)));
	return true;
}

namespace Private
{

FPropertyClampRange GetPropertyClampRange(const FProperty& Property)
{
	FPropertyClampRange ClampRange;
#if WITH_METADATA
	const auto ReadLimit = [&Property](const TCHAR* Key, TOptional<double>& OutLimit)
	{
		double Limit = 0.0;
		if (const FString* Text = Property.FindMetaData(Key); (Text != nullptr) && LexTryParseString(Limit, **Text))
		{
			OutLimit = Limit;
		}
	};
	ReadLimit(TEXT("ClampMin"), ClampRange.Min);
	ReadLimit(TEXT("ClampMax"), ClampRange.Max);
#endif // WITH_METADATA
	return ClampRange;
}

const FProperty& FindPropertyChecked(const UStruct* OwnerStruct, FName PropertyName)
{
	check(OwnerStruct != nullptr);
	const FProperty* Property = FindFProperty<FProperty>(OwnerStruct, PropertyName);
	checkf(Property != nullptr, TEXT("%s has no property named %s"), *OwnerStruct->GetName(), *PropertyName.ToString());
	return *Property;
}

const FProperty& FindPropertyByOffsetChecked(const UStruct* OwnerStruct, int32 Offset)
{
	check(OwnerStruct != nullptr);
	for (TFieldIterator<FProperty> It(OwnerStruct); It; ++It)
	{
		// Bitfield bools share an offset, but a pointer to a bitfield member cannot be formed, so the first match is the only one
		if (It->GetOffset_ForInternal() == Offset)
		{
			return **It;
		}
	}

	checkf(false, TEXT("%s has no property at offset %d: the member is not a UPROPERTY"), *OwnerStruct->GetName(), Offset);
	return *OwnerStruct->PropertyLink;
}

} // namespace Private

} // namespace UE::Landscape
