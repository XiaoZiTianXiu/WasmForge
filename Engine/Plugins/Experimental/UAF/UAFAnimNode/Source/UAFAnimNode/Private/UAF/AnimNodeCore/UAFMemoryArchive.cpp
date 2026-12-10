// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFMemoryArchive.h"

#include "Containers/UnrealString.h"
#include "CoreGlobals.h"
#include "HAL/UnrealMemory.h"
#include "Logging/LogMacros.h"
#include "Serialization/Archive.h"
#include "Serialization/ArchiveUObject.h"
#include "Serialization/CustomVersion.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/LazyObjectPtr.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtr.h"

namespace UE::UAF
{
	namespace Private
	{
		// Mirrors FObjectAndNameAsStringProxyArchive: a path name, or an empty string for null
		static void SerializeObjectPathName(FArchive& Ar, UObject*& Value)
		{
			if (Ar.IsLoading())
			{
				FString PathName;
				Ar << PathName;

				Value = PathName.IsEmpty() ? nullptr : FindObject<UObject>(nullptr, *PathName, EFindObjectFlags::None);
			}
			else
			{
				FString PathName = Value != nullptr ? Value->GetPathName() : FString();
				Ar << PathName;
			}
		}

		// Deliberately not FSoftObjectPath::SerializePath, whose layout depends on package and custom
		// versions. A snapshot is versioned as a whole by UAFAnimNodeSnapshotVersion instead.
		static void SerializeSoftObjectPathAsString(FArchive& Ar, FSoftObjectPath& Value)
		{
			if (Ar.IsLoading())
			{
				FString PathName;
				Ar << PathName;
				Value.SetPath(MoveTemp(PathName));
			}
			else
			{
				FString PathName = Value.ToString();
				Ar << PathName;
			}
		}
	}

	FUAFMemoryArchive::FUAFMemoryArchive(TArray<uint8>& InBytes, bool bInIsSaving)
		: Bytes(InBytes)
	{
		if (bInIsSaving)
		{
			SetIsSaving(true);
		}
		else
		{
			SetIsLoading(true);

			// The buffer carries no custom version table, and a loading archive without one reports every custom
			// version as the oldest, while the writer registered the current ones. Anything version-gated, such
			// as a desc holding a TInstancedStruct, would read a different layout than was written.
			SetCustomVersions(FCurrentCustomVersions::GetAll());
		}

		// The same bound either way, so a snapshot that could be written can always be read back
		ArMaxSerializeSize = UAFAnimNodeSnapshotMaxStringLength;
	}

	void FUAFMemoryArchive::Serialize(void* Data, int64 Num)
	{
		if (Num == 0)
		{
			return;
		}

		if (IsSaving())
		{
			const int64 NumBytesToAdd = Offset + Num - Bytes.Num();
			if (NumBytesToAdd > 0)
			{
				if (Bytes.Num() + NumBytesToAdd > MAX_int32)
				{
					UE_LOGF(LogSerialization, Fatal, "%ls does not support data larger than %d bytes.", *GetArchiveName(), MAX_int32);
				}

				Bytes.AddUninitialized(static_cast<int32>(NumBytesToAdd));
			}

			FMemory::Memcpy(&Bytes[static_cast<int32>(Offset)], Data, Num);
			Offset += Num;
		}
		else if (!IsError())
		{
			// Only serialize if we have the requested amount of data
			if (Offset + Num <= TotalSize())
			{
				FMemory::Memcpy(Data, &Bytes[static_cast<int32>(Offset)], Num);
				Offset += Num;
			}
			else
			{
				SetError();
			}
		}
	}

	int64 FUAFMemoryArchive::TotalSize()
	{
		return Bytes.Num();
	}

	FArchive& FUAFMemoryArchive::operator<<(UObject*& Value)
	{
		Private::SerializeObjectPathName(*this, Value);
		return *this;
	}

	FArchive& FUAFMemoryArchive::operator<<(FWeakObjectPtr& Value)
	{
		return FArchiveUObject::SerializeWeakObjectPtr(*this, Value);
	}

	FArchive& FUAFMemoryArchive::operator<<(FObjectPtr& Value)
	{
		return FArchiveUObject::SerializeObjectPtr(*this, Value);
	}

	FArchive& FUAFMemoryArchive::operator<<(FLazyObjectPtr& Value)
	{
		return FArchiveUObject::SerializeLazyObjectPtr(*this, Value);
	}

	FArchive& FUAFMemoryArchive::operator<<(FSoftObjectPtr& Value)
	{
		return FArchiveUObject::SerializeSoftObjectPtr(*this, Value);
	}

	FArchive& FUAFMemoryArchive::operator<<(FSoftObjectPath& Value)
	{
		Private::SerializeSoftObjectPathAsString(*this, Value);
		return *this;
	}

	FString FUAFMemoryArchive::GetArchiveName() const
	{
		return TEXT("FUAFMemoryArchive");
	}
}
