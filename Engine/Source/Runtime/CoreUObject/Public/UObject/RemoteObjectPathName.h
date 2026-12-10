// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RemoteObjectTypes.h"
#include "Math/NumericLimits.h"

/**
* Structure that holds unique Names and RemoteIds associated with remote object data or pathnames (noexport type)
*/
struct FRemoteObjectTables
{
private:
	TArray<FName> Names;
	TArray<FRemoteObjectId> RemoteIds;

public:

	using FNameIndexType = uint16;

	static constexpr FNameIndexType InvalidIndex = TNumericLimits<FNameIndexType>::Max();

	/**
     * Compare function instead of operator== so that it's not used accidentally for performance reasons
	 */
	bool Compare(const FRemoteObjectTables& InOtherTables) const
	{
		return Names == InOtherTables.Names && RemoteIds == InOtherTables.RemoteIds;
	}

	UE_REWRITE FNameIndexType GetNumNames() const
	{
		return IntCastChecked<FNameIndexType>(Names.Num());
	}

	UE_REWRITE FNameIndexType GetNumIds() const
	{
		return IntCastChecked<FNameIndexType>(RemoteIds.Num());
	}

	UE_REWRITE void Empty()
	{
		Names.Empty();
		RemoteIds.Empty();
	}

	UE_REWRITE void Reserve(int32 NameCapacity, int32 RemoteIdCapacity)
	{
		Names.Reserve(NameCapacity);
		RemoteIds.Reserve(RemoteIdCapacity);
	}

	FNameIndexType AddUniqueName(const FName& Name)
	{
		if (!Name.IsNone())
		{
			int32 NameIndex = Names.IndexOfByKey(Name);
			if (NameIndex == INDEX_NONE)
			{
				NameIndex = Names.Add(Name);
			}
			FNameIndexType NewIndex = IntCastChecked<FNameIndexType>(NameIndex);
			check(NewIndex != InvalidIndex);
			return NewIndex;
		}
		return InvalidIndex;
	}

	inline FRemoteObjectId GetRemoteObjectId(FNameIndexType IdIndex) const
	{
		if (IdIndex != InvalidIndex)
		{
			return RemoteIds[IdIndex];
		}
		return FRemoteObjectId();
	}

	inline FName GetName(FNameIndexType NameIndex) const
	{
		if (NameIndex != InvalidIndex)
		{
			return Names[NameIndex];
		}
		return FName();
	}

	UE_REWRITE FNameIndexType AddName(const FName& InName)
	{
		checkf(!InName.IsNone(), TEXT("\"None\" name should not be in the remote object tables"));
		return IntCastChecked<FNameIndexType>(Names.Add(InName));
	}

	UE_REWRITE FNameIndexType AddRemoteObjectId(FRemoteObjectId InRemoteId)
	{
		checkf(InRemoteId.IsValid(), TEXT("Invalid remote id should not be in the remote object tables"));
		return IntCastChecked<FNameIndexType>(RemoteIds.Add(InRemoteId));
	}

	COREUOBJECT_API void Serialize(FArchive& Ar);
};

inline FArchive& operator<<(FArchive& Ar, FRemoteObjectTables& Tables)
{
	Tables.Serialize(Ar);
	return Ar;
}


/**
* Structure that represents remote object pathname (noexport type)
* Stores pathnames as an array of indices (into a sidecar FRemoteObjectTables object) of FNames and associated FRemoteObjectIds
* Names and Ids are stored from the innermost object first to the outermost object last
*/
struct FPackedRemoteObjectPathName
{
	using FNameIndexType = FRemoteObjectTables::FNameIndexType;
	TArray<FNameIndexType> RemoteIds;
	TArray<FNameIndexType> Names;

	UE_REWRITE FRemoteObjectTables::FNameIndexType Num() const
	{
		check(Names.Num() == RemoteIds.Num());
		return IntCastChecked<FNameIndexType>(Names.Num());
	}

	/**
     * Compare function instead of operator== so that it's not used accidentally for performance reasons
	 */
	bool Compare(const FPackedRemoteObjectPathName& InOtherPathName) const
	{
		return RemoteIds == InOtherPathName.RemoteIds && Names == InOtherPathName.Names;
	}

	UE_REWRITE FName GetSegmentName(int32 InSegmentIndex, const FRemoteObjectTables& InTables) const
	{
		return InTables.GetName(Names[InSegmentIndex]);
	}

	UE_REWRITE FRemoteObjectId GetSegmentId(int32 InSegmentIndex, const FRemoteObjectTables& InTables) const
	{
		return InTables.GetRemoteObjectId(RemoteIds[InSegmentIndex]);
	}

	COREUOBJECT_API UObject* Resolve(const FRemoteObjectTables& InTables) const;
	COREUOBJECT_API FString ToString(const FRemoteObjectTables& InTables, int32 InMinPathSegmentIndex = 0) const;
	COREUOBJECT_API void Serialize(FArchive& Ar);
};

inline FArchive& operator<<(FArchive& Ar, FPackedRemoteObjectPathName& PathName)
{
	PathName.Serialize(Ar);
	return Ar;
}

/**
* Structure that represents remote object pathname (noexport type)
* Stores pathnames as an array of FNames and associated FRemoteObjectIds
* Names and Ids are stored from the innermost object first to the outermost object last
*/
struct FRemoteObjectPathName : public FRemoteObjectTables
{
	FRemoteObjectPathName() = default;
	FRemoteObjectPathName(FRemoteObjectPathName&&) = default;
	COREUOBJECT_API explicit FRemoteObjectPathName(UObject* InObject);
	COREUOBJECT_API explicit FRemoteObjectPathName(FRemoteObjectId RemoteId);
	FRemoteObjectPathName& operator=(FRemoteObjectPathName&&) = default;

	FRemoteObjectPathName(const FRemoteObjectPathName&) = default;
	FRemoteObjectPathName& operator=(const FRemoteObjectPathName&) = default;

	UE_REWRITE FName GetSegmentName(FRemoteObjectTables::FNameIndexType InSegmentIndex, const FRemoteObjectTables&) const
	{
		return GetName(InSegmentIndex);
	}

	UE_REWRITE FRemoteObjectId GetSegmentId(FRemoteObjectTables::FNameIndexType InSegmentIndex, const FRemoteObjectTables&) const
	{
		return GetRemoteObjectId(InSegmentIndex);
	}

	UE_FORCEINLINE_HINT FName GetObjectName() const
	{
		if (GetNumNames())
		{
			return GetName(0);
		}
		return FName();
	}

	UE_REWRITE FRemoteObjectTables::FNameIndexType Num() const
	{
		check(GetNumNames() == GetNumIds());
		return GetNumNames();
	}

	COREUOBJECT_API UObject* Resolve() const;
	COREUOBJECT_API FString ToString(int32 InMinPathSegmentIndex = 0) const;
};