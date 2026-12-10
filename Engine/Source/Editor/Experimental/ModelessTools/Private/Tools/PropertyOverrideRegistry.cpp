// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tools/PropertyOverrideRegistry.h"

#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "UObject/Class.h"

FPropertyOverrideRegistry& FPropertyOverrideRegistry::Get()
{
	static FPropertyOverrideRegistry Instance;
	return Instance;
}

void FPropertyOverrideRegistry::Register(FName Key, FGenerator Generator)
{
	Entries.Add(Key, MoveTemp(Generator));
}

FName FPropertyOverrideRegistry::ComposeKey(FName OwnerClassName, FName PropertyName, FName Purpose)
{
	TStringBuilder<128> Builder;
	OwnerClassName.AppendString(Builder);
	Builder.Append(TEXT("."));
	PropertyName.AppendString(Builder);
	Builder.Append(TEXT("."));
	Purpose.AppendString(Builder);
	return FName(Builder.ToView());
}

TArray<TPair<FName, FPropertyOverrideRegistry::FGenerator>> FPropertyOverrideRegistry::CollectForClassChain(
	const UClass* OwnerClass, FName Purpose) const
{
	TArray<TPair<FName, FGenerator>> Result;
	if (OwnerClass == nullptr)
	{
		return Result;
	}

	const FString PurposeString = Purpose.ToString();

	/**
	 * Walk class chain most-derived first. Track property names already taken
	 * by a more-derived class so a base-class registration cannot shadow them.
	 */
	TSet<FName> ClaimedProperties;
	for (const UClass* Cls = OwnerClass; Cls != nullptr; Cls = Cls->GetSuperClass())
	{
		const FString ClassPrefix = Cls->GetName() + TEXT(".");
		const FString PurposeSuffix = TEXT(".") + PurposeString;

		for (const TPair<FName, FGenerator>& Entry : Entries)
		{
			const FString KeyString = Entry.Key.ToString();
			if (!KeyString.StartsWith(ClassPrefix, ESearchCase::CaseSensitive))
			{
				continue;
			}
			if (!KeyString.EndsWith(PurposeSuffix, ESearchCase::CaseSensitive))
			{
				continue;
			}

			const int32 PropStart = ClassPrefix.Len();
			const int32 PropEnd = KeyString.Len() - PurposeSuffix.Len();
			if (PropEnd <= PropStart)
			{
				continue;
			}
			const FName PropertyName(KeyString.Mid(PropStart, PropEnd - PropStart));

			if (ClaimedProperties.Contains(PropertyName))
			{
				continue;
			}
			ClaimedProperties.Add(PropertyName);
			Result.Emplace(Entry.Key, Entry.Value);
		}
	}

	return Result;
}
