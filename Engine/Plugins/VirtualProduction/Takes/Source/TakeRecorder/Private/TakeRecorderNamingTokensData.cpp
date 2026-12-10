// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TakeRecorderNamingTokensData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TakeRecorderNamingTokensData)

TArray<FString>& UTakeRecorderNamingTokensData::FindOrAddTokenKeysForField(const FString& InFieldName)
{
	if (FTakeRecorderNamingTokensFieldMapping* Match = FieldToUndefinedKeys.FindByPredicate([&InFieldName](const FTakeRecorderNamingTokensFieldMapping& Fields)
	{
		return Fields.FieldName == InFieldName;
	}))
	{
		return Match->UndefinedKeys;
	}
	FTakeRecorderNamingTokensFieldMapping Data;
	Data.FieldName = InFieldName;
	return FieldToUndefinedKeys.Add_GetRef(Data).UndefinedKeys;
}

bool UTakeRecorderNamingTokensData::CanTokenBeUserDefined(const FString& InTokenKey)
{
	return !InTokenKey.Equals(TEXT("slate"), ESearchCase::IgnoreCase) && !InTokenKey.Equals(TEXT("take"), ESearchCase::IgnoreCase);
}

bool UTakeRecorderNamingTokensData::IsTokenKeyUndefined(const FString& InTokenKey) const
{
	for (const FTakeRecorderNamingTokensFieldMapping& TokenFieldMapping : FieldToUndefinedKeys)
	{
		if (TokenFieldMapping.UndefinedKeys.Contains(InTokenKey))
		{
			return true;
		}
	}

	return false;
}
