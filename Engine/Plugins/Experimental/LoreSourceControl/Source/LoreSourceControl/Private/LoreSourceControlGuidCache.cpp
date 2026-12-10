// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlGuidCache.h"
#include "Misc/CString.h"
#include "Misc/ScopeRWLock.h"

FLoreSourceControlGuidCache::FLoreSourceControlGuidCache()
	: Cache()
{
}

FLoreSourceControlGuidCache::~FLoreSourceControlGuidCache()
{
}

void FLoreSourceControlGuidCache::AddOrUpdate(const FString& Guid, const FString& Value)
{
	FRWScopeLock ScopedLock(Lock, FRWScopeLockType::SLT_Write);

	if (Guid.Len() > 0)
	{
		Cache.Emplace(Guid, Value);
	}
}

void FLoreSourceControlGuidCache::AddOrUpdate(const FString& Guid, const uint64& Value)
{
	FRWScopeLock ScopedLock(Lock, FRWScopeLockType::SLT_Write);

	if (Guid.Len() > 0)
	{
		Cache.Emplace(Guid, FString::Printf(TEXT("%llu"), Value));
	}
}

void FLoreSourceControlGuidCache::AddOrUpdate(const FString& Guid, const int64& Value)
{
	FRWScopeLock ScopedLock(Lock, FRWScopeLockType::SLT_Write);

	if (Guid.Len() > 0)
	{
		Cache.Emplace(Guid, FString::Printf(TEXT("%lld"), Value));
	}
}

void FLoreSourceControlGuidCache::AddOrUpdate(const TArray<FString>& Guids, const TArray<FString>& Values)
{
	FRWScopeLock ScopedLock(Lock, FRWScopeLockType::SLT_Write);

	check(Guids.Num() == Values.Num());

	for (int32 Index = 0; Index < Guids.Num(); ++Index)
	{
		const FString& Guid = Guids[Index];
		const FString& Value = Values[Index];

		if (Guid.Len() > 0)
		{
			Cache.Emplace(Guid, Value);
		}
	}
}

void FLoreSourceControlGuidCache::AddOrUpdate(const TArray<FString>& Guids, const TArray<uint64>& Values)
{
	FRWScopeLock ScopedLock(Lock, FRWScopeLockType::SLT_Write);

	check(Guids.Num() == Values.Num());

	for (int32 Index = 0; Index < Guids.Num(); ++Index)
	{
		const FString& Guid = Guids[Index];
		const uint64&  Value = Values[Index];

		if (Guid.Len() > 0)
		{
			Cache.Emplace(Guid, FString::Printf(TEXT("%llu"), Value));
		}
	}
}

void FLoreSourceControlGuidCache::AddOrUpdate(const TArray<FString>& Guids, const TArray<int64>& Values)
{
	FRWScopeLock ScopedLock(Lock, FRWScopeLockType::SLT_Write);

	check(Guids.Num() == Values.Num());
	
	for (int32 Index = 0; Index < Guids.Num(); ++Index)
	{
		const FString& Guid = Guids[Index];
		const int64&   Value = Values[Index];

		if (Guid.Len() > 0)
		{
			Cache.Emplace(Guid, FString::Printf(TEXT("%lld"), Value));
		}
	}
}

void FLoreSourceControlGuidCache::AddOrUpdate(const TMap<FString, FString>& Entries)
{
	FRWScopeLock ScopedLock(Lock, FRWScopeLockType::SLT_Write);

	for (const TPair<FString, FString>& Entry : Entries)
	{
		const FString& Guid = Entry.Key;
		const FString& Value = Entry.Value;

		if (Guid.Len() > 0)
		{
			Cache.Emplace(Guid, Value);
		}
	}
}

void FLoreSourceControlGuidCache::AddOrUpdate(const TMap<FString, uint64>& Entries)
{
	FRWScopeLock ScopedLock(Lock, FRWScopeLockType::SLT_Write);

	for (const TPair<FString, uint64>& Entry : Entries)
	{
		const FString& Guid = Entry.Key;
		const uint64&  Value = Entry.Value;

		if (Guid.Len() > 0)
		{
			Cache.Emplace(Guid, FString::Printf(TEXT("%llu"), Value));
		}
	}
}

void FLoreSourceControlGuidCache::AddOrUpdate(const TMap<FString, int64>& Entries)
{
	FRWScopeLock ScopedLock(Lock, FRWScopeLockType::SLT_Write);

	for (const TPair<FString, int64>& Entry : Entries)
	{
		const FString& Guid = Entry.Key;
		const int64&   Value = Entry.Value;

		if (Guid.Len() > 0)
		{
			Cache.Emplace(Guid, FString::Printf(TEXT("%lld"), Value));
		}
	}
}

FString FLoreSourceControlGuidCache::Get(const FString& Guid, const FString& Default /* = TEXT("") */)
{
	FRWScopeLock ScopedLock(Lock, FRWScopeLockType::SLT_ReadOnly);

	if (Guid.Len() > 0)
	{
		if (FString* Value = Cache.Find(Guid))
		{
			return *Value;
		}
	}
	return Default;
}

uint64 FLoreSourceControlGuidCache::Get(const FString& Guid, const uint64& Default /* = 0 */)
{
	FRWScopeLock ScopedLock(Lock, FRWScopeLockType::SLT_ReadOnly);

	if (Guid.Len() > 0)
	{
		if (FString* Value = Cache.Find(Guid))
		{
			return FCString::Strtoui64(**Value, nullptr, 10);
		}
	}
	return Default;
}

int64 FLoreSourceControlGuidCache::Get(const FString& Guid, const int64& Default /* = 0 */)
{
	FRWScopeLock ScopedLock(Lock, FRWScopeLockType::SLT_ReadOnly);

	if (Guid.Len() > 0)
	{
		if (FString* Value = Cache.Find(Guid))
		{
			return FCString::Strtoi64(**Value, nullptr, 10);
		}
	}
	return Default;
}
