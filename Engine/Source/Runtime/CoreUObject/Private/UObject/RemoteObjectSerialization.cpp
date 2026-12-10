// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UObject/RemoteObjectSerialization.h"
#include "UObject/RemoteObject.h"
#include "UObject/RemoteObjectTransfer.h"
#include "UObject/RemoteObjectPrivate.h"
#include "UObject/ObjectPtr.h"
#include "UObject/Class.h"
#include "UObject/Field.h"
#include "UObject/PropertyPortFlags.h"
#include "UObject/ObjectHandle.h"
#include "UObject/UObjectAnnotation.h"
#include "UObject/UObjectHash.h"
#include "UObject/UObjectMigrationContext.h"
#include "UObject/UObjectThreadContext.h"
#include "UObject/UnrealType.h"
#include "Serialization/ArchiveUObject.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"
#include "Templates/Casts.h"
#include "Async/Async.h"
#include "UObject/ObjectHandlePrivate.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Serialization/ArchiveSerializedPropertyChain.h"
#include "AutoRTFM.h"
#include <atomic>

int32 GRemoteObjectsMigrateFullHierarchy = 1;
static FAutoConsoleVariableRef CVarRemoteObjectsMigrateFullHierarchy(
	TEXT("ro.MigrateFullHierarchy"),
	GRemoteObjectsMigrateFullHierarchy,
	TEXT("Whether remote objects that are default subobjects should be always migrated with their parent objects"));

int32 GResetBorrowedObjects = 1;
static FAutoConsoleVariableRef CVarResetBorrowedObjects(
	TEXT("ro.ResetBorrowedObjects"),
	GResetBorrowedObjects,
	TEXT("Whether remote objects that were borrowed should be reset upon returning to their owner server instead of being reconstructed"));

int32 GUseImmutableArchetypes = 1;
static FAutoConsoleVariableRef CVarUseImmutableArchetypes(
	TEXT("ro.UseImmutableArchetypes"),
	GUseImmutableArchetypes,
	TEXT("Whether to use immutable archetypes when serializing remote object data"));

int32 GRemoteObjectsExcludeGarbageFromMigration = 1;
static FAutoConsoleVariableRef CVarRemoteObjectsExcludeGarbageFromMigration(
	TEXT("ro.ExcludeGarbageFromMigration"),
	GRemoteObjectsExcludeGarbageFromMigration,
	TEXT("When enabled, garbage subobjects are dropped from an object's migration payload; they stay on the owning server and migrate standalone on demand"));

#ifndef UE_WITH_REMOTEOBJECT_SERIALIZATION_VERIFICATION
#define UE_WITH_REMOTEOBJECT_SERIALIZATION_VERIFICATION DO_CHECK && !(UE_BUILD_TEST || UE_BUILD_SHIPPING)
#endif

#if UE_WITH_REMOTEOBJECTARCHIVE_DEBUGGING

int32 GDebugRemoteObjectSerialization = 0;
static FAutoConsoleVariableRef CVarDebugRemoteObjectSerialization(
	TEXT("ro.DebugRemoteObjectSerialization"),
	GDebugRemoteObjectSerialization,
	TEXT("Whether to dump detailed remote object serialization stats to log"));

#endif // UE_WITH_REMOTEOBJECTARCHIVE_DEBUGGING

const UObject* FindImmutableArchetype(const UObject* InObj);

using FNameIndexType = FRemoteObjectTables::FNameIndexType;

DEFINE_LOG_CATEGORY_STATIC(LogRemoteSerialization, Log, All);

FArchive& operator<<(FArchive& Ar, FRemoteObjectBytes& Chunk)
{
	Ar << Chunk.Bytes;
	return Ar;
}

FArchive& operator<<(FArchive& Ar, FPackedRemoteObjectHeader& Header)
{
	Ar << Header.NameIndex;
	Ar << Header.IdIndex;
	Ar << Header.OuterIdIndex;
	Ar << Header.ClassIndex;

	return Ar;
}

namespace UE::RemoteObject::Serialization::Private
{
	/*
	* The migration serial number is shared between 'Local' server id and 'Database'.
	* The reason for that is that we can't have a globally unique database serial number as it's stored locally
	* and effectively it's the current server that restores the object from the database.
	*/
	std::atomic<uint64> MigrationSerialNumber(1);

	FRemoteObjectId GetNextMigrationId(FRemoteServerId ServerId = FRemoteServerId::GetLocalServerId())
	{
		checkf(ServerId.IsLocal() || ServerId.IsDatabase(), TEXT("Migration id can only be generated for the Local server or Database, requested for %s"), *ServerId.ToString());
		uint64 SerialNumber = 0;
		UE_AUTORTFM_OPEN
		{
			uint64 CurrentSerialNumber = MigrationSerialNumber.load(std::memory_order_relaxed);
			do
			{
				SerialNumber = (CurrentSerialNumber <= MAX_REMOTE_OBJECT_SERIAL_NUMBER) ? CurrentSerialNumber : 1;
			} while (!MigrationSerialNumber.compare_exchange_weak(CurrentSerialNumber, SerialNumber + 1, std::memory_order_relaxed));
		};
		return FRemoteObjectId(ServerId, SerialNumber);
	}
}

namespace UE::RemoteObject::Serialization::Disk
{

enum class ERemoteObjectFileType : int32
{
	Unknown = 0,
	Data = 1,
	Redirector = 2,

	MaxPlusOne,
	Max = MaxPlusOne - 1
};

struct FRemoteObjectFileHeader
{
	ERemoteObjectFileType FileType = ERemoteObjectFileType::Unknown;
	FRemoteObjectId RootObjectId;
};

void SerializeFileHeader(FArchive& Ar, FRemoteObjectFileHeader& InHeader)
{
	int32 SerializedFileType = (int32)InHeader.FileType;
	Ar << SerializedFileType;
	Ar << InHeader.RootObjectId;
}

void DeserializeFileHeader(FArchive& Ar, FRemoteObjectFileHeader& OutHeader)
{
	int32 SerializedFileType = -1;
	Ar << SerializedFileType;
	checkf(SerializedFileType >= (int32)ERemoteObjectFileType::Data && SerializedFileType <= (int32)ERemoteObjectFileType::Max, TEXT("Unknown remote object file type %d"), SerializedFileType);
	
	OutHeader.FileType = (ERemoteObjectFileType)SerializedFileType;
	Ar << OutHeader.RootObjectId;
}

void SerializeNameTables(FArchive& Ar, const FRemoteObjectData& InObjectData)
{
	FRemoteObjectId MigrationId = InObjectData.MigrationId;
	Ar << MigrationId;
	Ar << const_cast<FRemoteObjectTables&>(InObjectData.Tables);
	Ar << const_cast<TArray<FPackedRemoteObjectPathName>&>(InObjectData.PathNames);
	Ar << const_cast<TArray<FPackedRemoteObjectHeader>&>(InObjectData.SerializedObjectHeaders);
}

void DeserializeNameTables(FArchive& Ar, FRemoteObjectData& OutObjectData)
{
	Ar << OutObjectData.MigrationId;
	Ar << OutObjectData.Tables;
	Ar << OutObjectData.PathNames;
	Ar << OutObjectData.SerializedObjectHeaders;
}

FString GenerateRemoteObjectFilename(FRemoteObjectId ObjectId, FRemoteServerId OwnerServerId)
{
	return FPaths::Combine(*FPaths::ProjectSavedDir(), *(FString::Printf(TEXT("%s-%s_%s.remote"), *FRemoteServerId::GetLocalServerId().ToString(), *ObjectId.ToString(ERemoteIdToStringVerbosity::Id), *OwnerServerId.ToString())));
}

void LoadObjectFromDiskInternal(const FUObjectMigrationContext& MigrationContext, FRemoteObjectId RootObjectId, FRemoteObjectData& OutData, ERemoteObjectFileType PreviousFileType)
{
	FString Filename(GenerateRemoteObjectFilename(RootObjectId, MigrationContext.OwnerServerId));
	TUniquePtr<FArchive> FileReader{ IFileManager::Get().CreateFileReader(*Filename) };
	checkf(FileReader.IsValid(), TEXT("Unable to create file reader for remote object %s"), *MigrationContext.ObjectId.ToString());

	FRemoteObjectFileHeader Header;
	DeserializeFileHeader(*FileReader, Header);

	if (Header.FileType == ERemoteObjectFileType::Redirector)
	{
		// We allow only one level of recursion: a redirector must point to an actual data file
		checkf(PreviousFileType != ERemoteObjectFileType::Redirector, TEXT("A remote object file redirector redirected to another redirector (Context Object ID: %s, RootObjectId: %s)"),
			*MigrationContext.ObjectId.ToString(), *RootObjectId.ToString());
		LoadObjectFromDiskInternal(MigrationContext, Header.RootObjectId, OutData, Header.FileType);
	}
	else
	{
		DeserializeNameTables(*FileReader, OutData);
		*FileReader << OutData.Bytes;
	}

	FileReader->Close();
	IFileManager::Get().Delete(*Filename, false, true, true);
}

void LoadObjectFromDisk(const FUObjectMigrationContext& MigrationContext)
{
	FRemoteObjectData ObjectData;
	LoadObjectFromDiskInternal(MigrationContext, MigrationContext.ObjectId, ObjectData, ERemoteObjectFileType::Unknown);

	// Loading the object from disk will restore the MigrationId the data was serialized with but to make things consistent (and not confusing as to where the data came from) 
	// we want a new migration id with the server id set to Database
	ObjectData.MigrationId = UE::RemoteObject::Serialization::Private::GetNextMigrationId(FRemoteServerId(ERemoteServerIdConstants::Database));

	FRemoteObjectId RootObjectId(ObjectData.GetRootSerializedObjectId());
	for (FRemoteObjectId SerializedObjectId : ObjectData)
	{
		if (SerializedObjectId != RootObjectId)
		{
			FString Filename(GenerateRemoteObjectFilename(SerializedObjectId, MigrationContext.OwnerServerId));
			IFileManager::Get().Delete(*Filename, false, true, true);
		}
	}

	// We have transferred ownership from the Database to the local server
	FRemoteServerId LocalServerId = FRemoteServerId::GetLocalServerId();
	const FRemoteServerId& DatabaseId = UE::RemoteObject::Transfer::DatabaseId;
	UE::RemoteObject::Transfer::OnObjectDataReceived(LocalServerId, MigrationContext.ObjectId, DatabaseId, ObjectData);
}

void SaveObjectToDisk(const UE::RemoteObject::Transfer::FMigrateSendParams& Params)
{
	checkf(Params.MigrationContext.ObjectId == Params.ObjectData.GetRootSerializedObjectId(), TEXT("Saving a subobject %s to disk. Only its root %s can be saved directly."),
		*Params.MigrationContext.ObjectId.ToString(), *Params.ObjectData.GetRootSerializedObjectId().ToString());

	{
		TUniquePtr<FArchive> RootFileWriter{ IFileManager::Get().CreateFileWriter(*GenerateRemoteObjectFilename(Params.MigrationContext.ObjectId, Params.MigrationContext.OwnerServerId)) };
		checkf(RootFileWriter.IsValid(), TEXT("Unable to create file writer for remote object %s"), *Params.MigrationContext.ObjectId.ToString());

		FRemoteObjectFileHeader RootHeader{ ERemoteObjectFileType::Data, Params.MigrationContext.ObjectId };
		SerializeFileHeader(*RootFileWriter, RootHeader);
		SerializeNameTables(*RootFileWriter, Params.ObjectData);
		*RootFileWriter << const_cast<TArray<FRemoteObjectBytes>&>(Params.ObjectData.Bytes);
		RootFileWriter->Close();
	}

	FRemoteObjectFileHeader SubobjectHeader{ ERemoteObjectFileType::Redirector, Params.MigrationContext.ObjectId };
	for (FRemoteObjectId SerializedObjectId : Params.ObjectData)
	{
		if (SerializedObjectId != Params.MigrationContext.ObjectId)
		{
			TUniquePtr<FArchive> SubobjectFileWriter{ IFileManager::Get().CreateFileWriter(*GenerateRemoteObjectFilename(SerializedObjectId, Params.MigrationContext.OwnerServerId)) };
			checkf(SubobjectFileWriter.IsValid(), TEXT("Unable to create file writer for remote object redirector %s"), *SerializedObjectId.ToString());
			SerializeFileHeader(*SubobjectFileWriter, SubobjectHeader);
			SubobjectFileWriter->Close();
		}
	}
}

} // namespace UE::RemoteObject::Serialization::Disk

namespace UE::RemoteObject::Serialization
{

UObject* FindArchetype(const UObject* InObj)
{
	using namespace UE::CoreUObject::Private;

	if (GUseImmutableArchetypes)
	{
		bool bNativeObject = true;
		// No need to get the immutable CDO for BP class instance or their subobjects as BP classes are assets themselves and although their CDOs can still technically be modified at runtime
		// they never are because they can be GC'd and reset to their original state when they're reloaded so they're not a persistent storage like the native CDOs
		for (const UObject* OuterIt = InObj; OuterIt && bNativeObject; OuterIt = FObjectHandleUtils::GetNonAccessTrackedOuterNoResolve(OuterIt))
		{
			UClass* ObjectClass = OuterIt->GetClass();
			bNativeObject = !ObjectClass->HasAnyClassFlags(CLASS_CompiledFromBlueprint);
		}
		if (bNativeObject)
		{
			return const_cast<UObject*>(FindImmutableArchetype(InObj));
		}
	}
	return InObj->GetArchetype();
}

FRemoteObjectConstructionParams* FRemoteObjectConstructionOverrides::Find(FName InName, UObject* InOuter)
{
	const FRemoteObjectId OuterId(InOuter);
	// At the moment the number of serialized objects is usually pretty low (< 10) so no need for hash table lookups
	for (FRemoteObjectConstructionParams& RemoteObjectParams : Overrides)
	{
		if (RemoteObjectParams.Name == InName && RemoteObjectParams.OuterId == OuterId)
		{
			return &RemoteObjectParams;
		}
	}
	return nullptr;
}

FRemoteObjectConstructionOverridesStack& FRemoteObjectConstructionOverridesStack::Get()
{
	thread_local static FRemoteObjectConstructionOverridesStack Singleton;
	return Singleton;
}

FRemoteObjectConstructionOverridesStack::~FRemoteObjectConstructionOverridesStack()
{
	checkf(Stack.Num() == 0, TEXT("RemoteObjectConstructionOverridesStack still contains overrides"));
}

FRemoteObjectConstructionParams* FRemoteObjectConstructionOverridesStack::Find(FName InName, UObject* InOuter)
{
	FRemoteObjectConstructionParams* Result = nullptr;
	for (int32 StackIndex = Stack.Num() - 1; !Result && StackIndex >= 0; --StackIndex)
	{
		Result = Stack[StackIndex]->Find(InName, InOuter);
	}
	return Result;
}

/**
* Base archive for serializing object data for migration
* Implements serialization debugging functionality (see UE_WITH_REMOTEOBJECTARCHIVE_DEBUGGING)
*/
template <typename T>
class TArchiveRemoteObjectBase : public T
{
protected:

	UObject* RootObject = nullptr;
	FRemoteObjectData& ObjectData;
	const FUObjectMigrationContext* MigrationContext = nullptr;
	TArray<uint8> SerializedBytes;
	FString ArchiveName;

#if UE_WITH_REMOTEOBJECTARCHIVE_DEBUGGING
	struct FMigratedPropertyStats
	{
		int64 Size = 0;
		int64 Count = 0;
	};

	FString SerializationScope;
	TMap<FString, TMap<FProperty*, FMigratedPropertyStats>> ObjectPropertyStats;

	void DumpStatsToLog()
	{
		if (!GDebugRemoteObjectSerialization)
		{
			return;
		}

		int64 NameTableSize = 0;
		{
			TArray<uint8> NameTableData;
			FMemoryWriter NameTableWriter(NameTableData);
			UE::RemoteObject::Serialization::Disk::SerializeNameTables(NameTableWriter, ObjectData);
			NameTableSize = NameTableData.Num();
		}

		const int64 TotalSize = NameTableSize + ObjectData.GetNumBytes();

		UE_LOGF(LogRemoteSerialization, Log, "%ls Object Data stats for %ls %ls (Object Data total: %d, total: %lld):", *GetArchiveName(), *FRemoteObjectId(RootObject).ToString(), *GetFullNameSafe(RootObject), ObjectData.GetNumBytes(), TotalSize);
		UE_LOGF(LogRemoteSerialization, Log, "  Name Table total size: %lld (Names: %d, RemoteIds: %d, Paths: %d)", NameTableSize, (int32)ObjectData.Tables.GetNumNames(), (int32)ObjectData.Tables.GetNumIds(), ObjectData.PathNames.Num());

		TArray<FString> SortedPathNames;
		for (const FPackedRemoteObjectPathName& PathName : ObjectData.PathNames)
		{
			SortedPathNames.Add(PathName.ToString(ObjectData.Tables));
		}
		SortedPathNames.Sort();
		for (const FString& PathName : SortedPathNames)
		{
			UE_LOGF(LogRemoteSerialization, Log, "    %ls", *PathName);
		}

		for (const TPair<FString, TMap<FProperty*, FMigratedPropertyStats>>& ObjectStatsPair : ObjectPropertyStats)
		{
			const FString& Obj = ObjectStatsPair.Key;
			const TMap<FProperty*, FMigratedPropertyStats>& PropStats = ObjectStatsPair.Value;

			int64 Total = 0;
			for (const TPair<FProperty*, FMigratedPropertyStats>& PropertyPair : PropStats)
			{
				const FMigratedPropertyStats& Stats = PropertyPair.Value;
				Total += Stats.Size;
			}

			UE_LOGF(LogRemoteSerialization, Log, "  Data serialized for %ls (Total: %lld):", Obj.Len() ? *Obj : TEXT("Native Serialize"), Total);

			for (const TPair<FProperty*, FMigratedPropertyStats>& PropertyPair : PropStats)
			{
				FProperty* Prop = PropertyPair.Key;
				const FMigratedPropertyStats& Stats = PropertyPair.Value;
				UE_LOGF(LogRemoteSerialization, Log, "    %ls: size: %lld, count: %lld", Prop ? *GetFullNameSafe(Prop) : TEXT("Native Serialize"), Stats.Size, Stats.Count);
			}
		}
	}
#endif // #if UE_WITH_REMOTEOBJECTARCHIVE_DEBUGGING

public:

	TArchiveRemoteObjectBase(FRemoteObjectData& InObjectData, const FUObjectMigrationContext* InContext, const TCHAR* InArchiveName)
		: T(SerializedBytes)
		, ObjectData(InObjectData)
		, MigrationContext(InContext)
		, ArchiveName(InArchiveName)
	{
		T::SetIsPersistent(false);
		T::SetUseUnversionedPropertySerialization(true);
		T::SetPortFlags(PPF_AvoidRemoteObjectMigration|PPF_ForceTaggedSerialization);

		if (T::IsLoading())
		{
			int32 NumSerializedBytes = InObjectData.GetNumBytes();
			SerializedBytes.Reserve(NumSerializedBytes);
			for (const FRemoteObjectBytes& Chunk : ObjectData.Bytes)
			{
				SerializedBytes.Append(Chunk.Bytes);
			}			
		}
	}

	virtual ~TArchiveRemoteObjectBase()
	{
		if (SerializedBytes.Num() > ObjectData.GetNumBytes())
		{
			ObjectData.Bytes.Empty();

			constexpr int32 MaxChunkSize = int32(TNumericLimits<uint16>::Max()) - 1;
			if (SerializedBytes.Num() <= MaxChunkSize)
			{
				// Common case: the whole buffer fits in a single chunk, transfer ownership instead of copying
				FRemoteObjectBytes& Chunk = ObjectData.Bytes.AddDefaulted_GetRef();
				Chunk.Bytes = MoveTemp(SerializedBytes);
			}
			else
			{
				const uint8* RawBytes = SerializedBytes.GetData();
				int32 NumBytes = SerializedBytes.Num();
				int32 NumChunks = (NumBytes + MaxChunkSize - 1) / MaxChunkSize;
				ObjectData.Bytes.AddDefaulted(NumChunks);

				for (FRemoteObjectBytes& Chunk : ObjectData.Bytes)
				{
					int32 ChunkSize = FMath::Min(NumBytes, MaxChunkSize);
					if (ChunkSize > 0)
					{
						Chunk.Bytes.AddUninitialized(ChunkSize);
						FMemory::Memcpy(Chunk.Bytes.GetData(), RawBytes, ChunkSize);
						RawBytes += ChunkSize;
						NumBytes -= ChunkSize;
					}
				}
			}
		}
#if UE_WITH_REMOTEOBJECTARCHIVE_DEBUGGING
		DumpStatsToLog();
#endif
	}

	virtual FString GetArchiveName() const override
	{
		return ArchiveName;
	}

	virtual const FUObjectMigrationContext* GetMigrationContext() const override
	{
		return MigrationContext;
	}

	void SetRootObject(UObject* InRoot)
	{
		RootObject = InRoot;
	}

	UObject* GetRootObject() const
	{
		return RootObject;
	}

#if UE_WITH_REMOTEOBJECTARCHIVE_DEBUGGING
	void SetSerializationScope(const TCHAR* InScope)
	{
		if (GDebugRemoteObjectSerialization)
		{
			SerializationScope = InScope;
		}
	}

	virtual void Serialize(void* Data, int64 Num) override
	{
		if (!GDebugRemoteObjectSerialization)
		{
			T::Serialize(Data, Num);
		}
		else
		{
			FProperty* CurrentProperty = nullptr;
			if (const FArchiveSerializedPropertyChain* PropChain = T::GetSerializedPropertyChain())
			{
				if (PropChain->GetNumProperties())
				{
					CurrentProperty = PropChain->GetPropertyFromRoot(0);
				}
			}

			TMap<FProperty*, FMigratedPropertyStats>& ObjectStats = ObjectPropertyStats.FindOrAdd(SerializationScope);
			FMigratedPropertyStats& PropertyStats = ObjectStats.FindOrAdd(CurrentProperty);

			const int64 StartPos = T::Tell();

			T::Serialize(Data, Num);

			PropertyStats.Size += T::Tell() - StartPos;
			PropertyStats.Count++;
		}
	}
#endif // UE_WITH_REMOTEOBJECTARCHIVE_DEBUGGING
};

/**
 * Helper class used to generate remote object data look up tables containing unique FNames and FRemoteObjectIds
 * used when serializing objects that are being migrated to another server.
 * Look up tables are used to minimize the size of data being serialized by storing a list of unique FNames/FRemoteObjectIds
 * and replacing them with a look up table index (uint16) when serializing the object properties.
 */
class FRemoteObjectTableGenerator
{
protected:

	/** Temporary map for quick access to the index of an already stored FName */
	TMap<FName, FNameIndexType> NameMap;
	/** Temporary map for quick access to the index of an already stored FRemoteObjectId */
	TMap<FRemoteObjectId, FNameIndexType> RemoteIdMap;
	/** Reference to FRemoteObjectData's tables where the unique FNames and FRemoteObjectIds are stored */
	FRemoteObjectTables& Tables;

public:

	explicit FRemoteObjectTableGenerator(FRemoteObjectTables& InTables)
		: Tables(InTables)
	{
	}

	void Reserve(int32 NumNames, int32 NumRemoteIds)
	{
		NameMap.Reserve(NumNames);
		Tables.Reserve(NumNames, NumRemoteIds);
		RemoteIdMap.Reserve(NumRemoteIds);
	}

	FNameIndexType AddNameToNameMap(const FName& Name)
	{
		if (!Name.IsNone())
		{
			FNameIndexType& NameIndex = NameMap.FindOrAdd(Name, FRemoteObjectTables::InvalidIndex);
			if (NameIndex == FRemoteObjectTables::InvalidIndex)
			{
				NameIndex = IntCastChecked<FNameIndexType>(Tables.AddName(Name));
				checkf(NameIndex != FRemoteObjectTables::InvalidIndex, TEXT("Invalid Name (%s) index or out of allowed range"), *Name.ToString());
			}
			return NameIndex;
		}
		return FRemoteObjectTables::InvalidIndex;
	}

	FNameIndexType AddRemoteIdToIdMap(FRemoteObjectId RemoteId)
	{
		if (RemoteId.IsValid())
		{
			FNameIndexType& IdIndex = RemoteIdMap.FindOrAdd(RemoteId, FRemoteObjectTables::InvalidIndex);
			if (IdIndex == FRemoteObjectTables::InvalidIndex)
			{
				IdIndex = IntCastChecked<FNameIndexType>(Tables.AddRemoteObjectId(RemoteId));
				checkf(IdIndex != FRemoteObjectTables::InvalidIndex, TEXT("Invalid Remote Id (%s) index or out of allowed range"), *RemoteId.ToString(ERemoteIdToStringVerbosity::Id));
			}
			return IdIndex;
		}
		return FRemoteObjectTables::InvalidIndex;
	}
};

class FArchiveRemoteObjectWriter : public TArchiveRemoteObjectBase<FMemoryWriter>
{
protected:

	TArray<UObject*> ObjectsToSerialize;
	TSet<UObject*> SerializedObjects;
	FRemoteObjectTableGenerator TableGenerator;
	TMap<UObject*, FNameIndexType> PathNameMap;
	TSet<UObject*>* ReferencedObjectsSet = nullptr;
	ERemoteObjectSerializationFlags RemoteSerializationFlags = ERemoteObjectSerializationFlags::None;
public:

	void PopulateObjectHeader(UObject* Object, FRemoteObjectHeader& OutHeader)
	{
		using namespace UE::RemoteObject;
		using namespace UE::RemoteObject::Private;
		using namespace UE::CoreUObject::Private;

		FRemoteObjectId RemoteId = FRemoteObjectId(Object);
		checkf(!RemoteId.IsAsset(), TEXT("Attempted to serialize %s. Assets can't be migrated"), *RemoteId.ToString(ERemoteIdToStringVerbosity::PathName));

		OutHeader.Name = TableGenerator.AddNameToNameMap(Object->GetFName());
		OutHeader.RemoteId = TableGenerator.AddRemoteIdToIdMap(RemoteId);
		OutHeader.Class = Object->GetClass();
		UObject* Outer = FObjectHandleUtils::GetNonAccessTrackedOuterNoResolve(Object);
		OutHeader.Outer = Outer;
		OutHeader.Archetype = Object->GetArchetype();
		OutHeader.InternalFlags = (int32)(Object->GetInternalFlags() & EInternalObjectFlags::Garbage);
	}

	void CreatePackedObjectHeaders(const TArray<FRemoteObjectHeader>& InHeaders)
	{
		checkf(ObjectData.SerializedObjectHeaders.Num() == 0, TEXT("Packed object headers already created"));

		for (const FRemoteObjectHeader& Header : InHeaders)
		{
			FPackedRemoteObjectHeader& PackedHeader = ObjectData.SerializedObjectHeaders.Emplace_GetRef();
			PackedHeader.NameIndex = Header.Name;
			PackedHeader.IdIndex = Header.RemoteId;
			PackedHeader.OuterIdIndex = TableGenerator.AddRemoteIdToIdMap(Header.Outer.GetRemoteId());
			PackedHeader.ClassIndex = AddPathNameToNameMap(Header.Class);
		}
	}
protected:

	void WriteObjectReference(const FObjectPtr& ObjPtr)
	{
		using namespace UE::CoreUObject::Private;

		const FRemoteObjectId RemoteId = ObjPtr.GetRemoteId();
		FNameIndexType IdIndex = TableGenerator.AddRemoteIdToIdMap(RemoteId);
		*this << IdIndex;
		if (RemoteId.IsAsset())
		{
			checkf(ObjPtr.GetResidence() == EResidence::Local, TEXT("%s asset %s"), EnumToString(ObjPtr.GetResidence()), *RemoteId.ToString(ERemoteIdToStringVerbosity::PathName));

			FNameIndexType PathNameIndex = AddPathNameToNameMap(ObjPtr.Get());
			*this << PathNameIndex;
		}	
	}

	void WriteObjectPtr(const FObjectPtr& ObjPtr)
	{
		using namespace UE::CoreUObject::Private;
		using namespace UE::RemoteObject::Private;
		using namespace UE::RemoteObject::Handle;

		WriteObjectReference(ObjPtr);

		if (ObjPtr && ObjPtr.GetResidence() == EResidence::Local)
		{
			UObject* Object = ObjPtr.Get();

			// Anything can be marked as a remote reference, even assets in which case we rely on this flag to be set so that GC calls
			// StoreObjectToDatabase for any remotely referenced asset (and only for remotely referenced assets) that's about to be GC'd
			if (!IsRemoteReference(Object))
			{
				if (ReferencedObjectsSet)
				{
					UE_AUTORTFM_OPEN
					{
						ReferencedObjectsSet->Add(Object);
					};
				}
			}

#if DO_CHECK
			// Make sure that if we're sending a reference contained within the RootObject, we've serialized it.
			FRemoteObjectId RemoteId = ObjPtr.GetRemoteId();
			if (!RemoteId.IsAsset() && Object->IsIn(RootObject))
			{
				// A reference to a deliberately excluded garbage subobject is allowed to dangle; it resolves on
				// the destination as a remote reference and migrates only on explicit demand (dereference).
				const bool bExcludeGarbageFromMigration = GRemoteObjectsExcludeGarbageFromMigration &&
					UE::RemoteObject::Handle::IsOwned(RemoteId) && !IsValid(Object);

				checkf(bExcludeGarbageFromMigration || ObjectsToSerialize.Contains(Object), TEXT("Serializing an object reference (%s) that is not in the ObjectsToSerialize list for root %s"), *GetPathNameSafe(Object), *GetPathNameSafe(RootObject));
			}
#endif
		}
	}

public:

	FArchiveRemoteObjectWriter(
		UObject* InRootObject, 
		FRemoteObjectData& OutObjectData, 
		const FUObjectMigrationContext* InMigrationContext, 
		const TCHAR* ArchiveName = nullptr, TSet<UObject*>* OutReferencedObjectsSet = nullptr,
		ERemoteObjectSerializationFlags Flags = ERemoteObjectSerializationFlags::None)
		: TArchiveRemoteObjectBase<FMemoryWriter>(OutObjectData, InMigrationContext, ArchiveName ? ArchiveName : TEXT("RemoteObjectWriter"))		
		, TableGenerator(OutObjectData.Tables)
		, RemoteSerializationFlags(Flags)
	{
		static_assert(sizeof(FNameIndexType) == sizeof(FRemoteObjectTables::FNameIndexType), "Name Index type must match the type used for storing remote object path name indices");

		SetRootObject(InRootObject);
		ObjectsToSerialize.Add(InRootObject);

		ReferencedObjectsSet = OutReferencedObjectsSet;
	}

	virtual UObject* GetArchetypeFromLoader(const UObject* Obj) override
	{
		return FindArchetype(Obj);
	}

	FNameIndexType AddPathNameToNameMap(UObject* Object)
	{
		FNameIndexType& PathNameIndex = PathNameMap.FindOrAdd(Object, TNumericLimits<FNameIndexType>::Max());
		if (PathNameIndex == TNumericLimits<FNameIndexType>::Max())
		{
			PathNameIndex = IntCastChecked<FNameIndexType>(ObjectData.PathNames.AddDefaulted());

			FPackedRemoteObjectPathName& NewPathName = ObjectData.PathNames[PathNameIndex];

			// Store individual indices of FNames of every object in this object's outer chain
			for (UObject* OuterChain = Object; OuterChain; OuterChain = UE::CoreUObject::Private::FObjectHandleUtils::GetNonAccessTrackedOuterNoResolve(OuterChain))
			{
				NewPathName.RemoteIds.Add(TableGenerator.AddRemoteIdToIdMap(FRemoteObjectId(OuterChain)));
				NewPathName.Names.Add(TableGenerator.AddNameToNameMap(OuterChain->GetFName()));
			}
		}
		return PathNameIndex;
	}

	virtual FArchive& operator<<(UObject*& Obj) override
	{
		WriteObjectPtr(FObjectPtr(Obj));
		return *this;
	}

	virtual FArchive& operator<<(FName& Name) override
	{
		FNameIndexType NameIndex = TableGenerator.AddNameToNameMap(Name);
		*this << NameIndex;
		return *this;
	}

	virtual FArchive& operator<<(FLazyObjectPtr& Value) override { return FArchiveUObject::SerializeLazyObjectPtr(*this, Value); }
	virtual FArchive& operator<<(FObjectPtr& Value) override 
	{ 
		WriteObjectPtr(Value);
		return *this;
	}
	virtual FArchive& operator<<(FSoftObjectPtr& Value) override { return FArchiveUObject::SerializeSoftObjectPtr(*this, Value); }
	virtual FArchive& operator<<(FSoftObjectPath& Value) override { return FArchiveUObject::SerializeSoftObjectPath(*this, Value); }
	virtual FArchive& operator<<(FWeakObjectPtr& Value) override
	{
		using namespace UE::RemoteObject::Handle;
		FObjectPtr Ptr;
#if UE_WITH_REMOTE_OBJECT_HANDLE
		const FRemoteObjectId WeakPtrId = Value.GetRemoteId();
		if (GetResidence(WeakPtrId) != EResidence::Local)
		{
			Ptr = FObjectPtr(WeakPtrId);
		}
		else
#endif
		{
			Ptr = Value.Get(/** bEvenIfGarbage */ true);
		}
		WriteObjectPtr(Ptr);

		return *this;
	}

	TArray<UObject*>& GetObjectsToSerialize()
	{
		return ObjectsToSerialize;
	}

	// Pre-size the lookup tables and serialization buffer once the object count is known
	void Reserve(int32 NumObjects)
	{
		TableGenerator.Reserve(NumObjects * 8, NumObjects * 2);
		PathNameMap.Reserve(NumObjects);
		ObjectData.PathNames.Reserve(NumObjects);
		ObjectData.SerializedObjectHeaders.Reserve(NumObjects);
		SerializedBytes.Reserve(NumObjects * 256);
	}

	virtual void SerializeRemoteObject(UObject* Object, const FRemoteObjectHeader& Header)
	{		
		Object->Serialize(*this);
	}

	UE_REWRITE FRemoteObjectId GetRemoteObjectId(FNameIndexType IdIndex) const
	{
		return ObjectData.GetRemoteObjectId(IdIndex);
	}
};

template <typename T>
struct TRemoteObjectArchiveScope
{
	TArchiveRemoteObjectBase<T>& Ar;

	TRemoteObjectArchiveScope(TArchiveRemoteObjectBase<T>& InAr, const TCHAR* InScope)
		: Ar(InAr)
	{
#if UE_WITH_REMOTEOBJECTARCHIVE_DEBUGGING
		Ar.SetSerializationScope(InScope);
#endif
	}
	TRemoteObjectArchiveScope(TArchiveRemoteObjectBase<T>& InAr, UObject* InObjectScope)
		: Ar(InAr)
	{
#if UE_WITH_REMOTEOBJECTARCHIVE_DEBUGGING
		UObject* Root = Ar.GetRootObject();
		UObject* RootOuter = UE::CoreUObject::Private::FObjectHandleUtils::GetNonAccessTrackedOuterNoResolve(Root);
		Ar.SetSerializationScope(*InObjectScope->GetFullName(RootOuter));
#endif
	}
	~TRemoteObjectArchiveScope()
	{
#if UE_WITH_REMOTEOBJECTARCHIVE_DEBUGGING
		Ar.SetSerializationScope(nullptr);
#endif
	}
};

using FRemoteObjectWriterScope = TRemoteObjectArchiveScope<FMemoryWriter>;
using FRemoteObjectReaderScope = TRemoteObjectArchiveScope<FMemoryReader>;

FArchive& operator<<(FArchive& Ar, FRemoteObjectHeader& Header)
{
	Ar << Header.Name;
	Ar << Header.RemoteId;
	// Header.Class is intentionally NOT serialized. It duplicates FPackedRemoteObjectHeader::ClassIndex
	Ar << Header.Outer;
	Ar << Header.Archetype;
	Ar << Header.InternalFlags;
	Ar << Header.StartOffset;

	return Ar;
}

class FArchiveRemoteObjectReader : public TArchiveRemoteObjectBase<FMemoryReader>
{
	TArray<UObject*> ResolvedPathNameObjects;
	const ERemoteObjectSerializationFlags DeserializeFlags = ERemoteObjectSerializationFlags::None;

	void ResolvePathNames(const FRemoteObjectData& InObjectData, TArray<UObject*>& OutResolvedObjects)
	{
		OutResolvedObjects.Reset(InObjectData.PathNames.Num());
		for (const FPackedRemoteObjectPathName& PathName : InObjectData.PathNames)
		{
			UObject* Object = PathName.Resolve(InObjectData.Tables);
			OutResolvedObjects.Add(Object);
		}
	}

	void ReadObjectReference(FObjectPtr& Value)
	{
		using namespace UE::RemoteObject::Private;
		using namespace UE::RemoteObject::Handle;

		// See WriteObjectReference to see what gets serialized when serializing references to objects
		FObjectPtr NewValue;
		FNameIndexType IdIndex;
		*this << IdIndex;

		FRemoteObjectId ObjId = ObjectData.GetRemoteObjectId(IdIndex);
		if (ObjId.IsAsset())
		{
			FNameIndexType PathNameIndex = TNumericLimits<FNameIndexType>::Max(); // deliberatly setting to the max value to assert if something goes wrong
			*this << PathNameIndex;

			// Try to resolve path name immediately as we expect the object to exist in memory.
			UObject* Obj = ResolvedPathNameObjects[PathNameIndex];
			if (Obj)
			{
				MarkAsRemoteReference(Obj);
				NewValue = FObjectPtr(Obj);
			}
			else
			{
				// ResolvePathNames() should have loaded the referenced asset even if it was not present on this server so something went wrong
				UE_LOGF(LogRemoteSerialization, Warning, "Received an asset reference %ls (%ls) but it's not currently loaded.", *ObjectData.GetPathName(PathNameIndex), *ObjId.ToString(ERemoteIdToStringVerbosity::Id));
			}
		}
		else if (ObjId.IsValid())
		{
#if UE_WITH_REMOTE_OBJECT_HANDLE
			FObjectHandle Handle = FObjectHandle::FromIdNoResolve(ObjId);
			NewValue = FObjectPtr(Handle);
#endif // UE_WITH_REMOTE_OBJECT_HANDLE
		}

		SetObjectReference(Value, NewValue);
	}

protected:

	virtual void SetObjectReference(FObjectPtr& CurrentValue, FObjectPtr NewValue)
	{
		CurrentValue = NewValue;
	}

public:

	/**
	 * @param InObjectData:  The serialized object data we are should deserialize
	 * @param InResolvedPathNames:  The existing Resolved Objects that corresponds to InObjectData.PathNames
	 * @param bInAssignedOwnership:  We must take ownership of the objects we deserialize. We could already have ownership of those objects.
	 * @param InDeserializeFlags:  The flags for how we should treat references during deserialization.
	 */
	FArchiveRemoteObjectReader(FRemoteObjectData& InObjectData, const FUObjectMigrationContext* InMigrationContext, ERemoteObjectSerializationFlags InDeserializeFlags, const TCHAR* ArchiveName = nullptr)
		: TArchiveRemoteObjectBase<FMemoryReader>(InObjectData, InMigrationContext, ArchiveName ? ArchiveName : TEXT("RemoteObjectReader"))
		, DeserializeFlags(InDeserializeFlags)
	{
		ResolvePathNames(InObjectData, ResolvedPathNameObjects);
	}

	UObject* GetResolvedPathNameObject(FNameIndexType PathNameIndex) const
	{
		return ResolvedPathNameObjects[PathNameIndex];
	}

	virtual FArchive& operator<<(UObject*& Obj) override
	{
		FObjectPtr Value;
		ReadObjectReference(Value);
		check(Value.GetResidence() == EResidence::Local);
		Obj = Value.Get();
		return *this;
	}

	virtual FArchive& operator<<(FName& Name) override
	{
		FNameIndexType NameIndex = 0;
		*this << NameIndex;
		Name = ObjectData.GetName(NameIndex);
		return *this;
	}

	virtual FArchive& operator<<(FLazyObjectPtr& Value) override { return FArchiveUObject::SerializeLazyObjectPtr(*this, Value); }
	virtual FArchive& operator<<(FObjectPtr& Value) override 
	{
		ReadObjectReference(Value);
		return *this;
	}

	virtual FArchive& operator<<(FSoftObjectPtr& Value) override { return FArchiveUObject::SerializeSoftObjectPtr(*this, Value); }
	virtual FArchive& operator<<(FSoftObjectPath& Value) override { return FArchiveUObject::SerializeSoftObjectPath(*this, Value); }
	virtual FArchive& operator<<(FWeakObjectPtr& Value) override 
	{
		using namespace UE::RemoteObject::Handle;

		FObjectPtr Ptr;
		ReadObjectReference(Ptr);

		if (Ptr.GetResidence() == EResidence::Local)
		{
			Value = Ptr.Get();
		}
#if UE_WITH_REMOTE_OBJECT_HANDLE
		else
		{
			Value = FWeakObjectPtr(Ptr.GetRemoteId());
		}
#endif // UE_WITH_REMOTE_OBJECT_HANDLE

		return *this;
	}

	virtual void SerializeRemoteObject(UObject* Object)
	{
		Object->Serialize(*this);
	}
};

FRemoteObjectConstructionOverrides::FRemoteObjectConstructionOverrides(const FRemoteObjectData& ObjectData, const TArray<FRemoteObjectHeader>& InObjectHeaders)
{
	using namespace UE::RemoteObject::Handle;
	using namespace UE::RemoteObject::Private;

	Overrides.Reserve(InObjectHeaders.Num());
	for (const FRemoteObjectHeader& Header : InObjectHeaders)
	{
		FRemoteObjectConstructionParams& Params = Overrides.Emplace_GetRef();
		Params.Name = ObjectData.GetName(Header.Name);
#if UE_WITH_REMOTE_OBJECT_HANDLE
		Params.OuterId = ::GetRemoteObjectId(Header.Outer.GetHandle());
#endif
		Params.RemoteId = ObjectData.GetRemoteObjectId(Header.RemoteId);
		Params.SerialNumber = Header.SerialNumber;
	}
}

UObject* ConstructRemoteObject(const FRemoteObjectData& ObjectData, const FRemoteObjectHeader& Header, ERemoteObjectSerializationFlags DeserializeFlags, const FUObjectMigrationContext* MigrationContext, FRemoteObjectConstructionOverrides& Overrides)
{
	using namespace UE::RemoteObject::Handle;
	using namespace UE::RemoteObject::Private;

	UClass* Class = CastChecked<UClass>(Header.Class.Get());
	UObject* Outer = nullptr;
#if UE_WITH_REMOTE_OBJECT_HANDLE
	// On the transactional deserialize path the Outer may not be resident yet. Resolving through the handle
	// pulls a remote Outer (the .Get() aborts so the executor requests it before retrying) and deserializes a
	// parked Outer in place. The eager path runs outside a transaction and cannot pull, so it only dereferences
	// an already-Local Outer and otherwise requires the Outer to exist in memory.
	if (AutoRTFM::IsClosed() || Header.Outer.GetResidence() == EResidence::Local)
	{
		Outer = Header.Outer.Get();
	}
	else
	{
		Outer = StaticFindObjectFastInternal(Header.Outer.GetRemoteId());
		UE_CLOGF(!Outer, LogRemoteSerialization, Fatal, "Failed to resolve an Outer when constructing remote object")
	}
#endif
	FName Name = ObjectData.GetName(Header.Name);
	FRemoteObjectId SerializedObjectId = ObjectData.GetRemoteObjectId(Header.RemoteId);

	UObject* Object = nullptr;
	bool bAlreadyConstructed = false;
	if (FRemoteObjectConstructionParams* ParamOverrides = Overrides.Find(Name, Outer))
	{
		Object = ParamOverrides->ConstructedObject;
		bAlreadyConstructed = !!Object;
	}
	// The object may already exist in memory (it could be a default subobject of an object we've just created)
	if (!Object)
	{
		Object = StaticFindObjectFast(Class, Outer, Name);
	}
	if (Object)
	{
		if (FRemoteObjectId(Object) != SerializedObjectId)
		{
			Name = FName();
			Object = nullptr;
		}
	}
	else
	{
		Object = StaticFindObjectFastInternal(SerializedObjectId);
		if (Object)
		{
			// The object already exists on this server but has been renamed
			Name = Object->GetFName();
		}
	}

	// Note that although we expect all deserialized objects to be remote or to not exist, we might be deserializing a default subobject (component) created in it's owner (Outer) constructor 
	// in which case it would not be marked as remote. In this case we don't need to re-construct an object that was created in one of the previous calls to ConstructRemoteObject.
	const bool bIsRemote = (MigrationContext ? MigrationContext->GetResidence(SerializedObjectId) : GetResidence(Object)) == EResidence::Remote;
	// If not or the object is marked as remote (which means we brought it back before it was GC'd) (re)construct it.	
	// Unless we explcitly want to re-use existing (valid / not marked as garbage) objects and skip re-construction to avoid side-effects
	// Note that even then an object may not exist on this server (it could've been constructed on a different server when its owner was migrated or was simply GC'd)
	const bool bSkipConstruction = bAlreadyConstructed || (IsValid(Object) && (!bIsRemote || EnumHasAnyFlags(DeserializeFlags, ERemoteObjectSerializationFlags::UseExistingObjects)));
	if (!bSkipConstruction)
	{
		FStaticConstructObjectParameters Params(Class);
		Params.Outer = Outer;
		Params.Name = Name;
		Params.SerialNumber = Header.SerialNumber;
		Params.Template = Header.Archetype.Get();
#if UE_WITH_REMOTE_OBJECT_HANDLE
		Params.RemoteId = SerializedObjectId;
#endif

		{
			// In case we're allocating on top of existing object that's marked as remote don't try to resolve any of its references since they all are going to be destroyed anyway
			FUnsafeToMigrateScope UnsafeToMigrateScope;

			// Using StaticConstructObject_Internal to pass the extra parameters (RemoteId and SubobjectOverrides) which are not exposed to normal APIs
			Object = StaticConstructObject_Internal(Params);
		}
	}
	else if (MigrationContext && !bAlreadyConstructed)
	{
		UE_CLOGF(MigrationContext->GetObjectMigrationRecvType(SerializedObjectId) == EObjectMigrationRecvType::Borrowed,
			LogRemoteSerialization, Warning, "Received a borrowed object that was not reconstructed %ls (IsValid: %ls, Residence: %ls, UseExistingObjects: %ls)", *SerializedObjectId.ToString(),
			IsValid(Object) ? TEXT("yes") : TEXT("no"),
			EnumToString(MigrationContext->GetResidence(SerializedObjectId)),
			EnumHasAnyFlags(DeserializeFlags, ERemoteObjectSerializationFlags::UseExistingObjects) ? TEXT("yes") : TEXT("no")
		);
	}

	if (!Object)
	{
		return nullptr;
	}

	checkf(FRemoteObjectId(Object) == SerializedObjectId, TEXT("Created an object with a different ID:%s than requested:%s"), *FRemoteObjectId(Object).ToString(), *SerializedObjectId.ToString());

	if (UE::RemoteObject::Handle::FRemoteObjectStub* Stub = UE::RemoteObject::Private::FindRemoteObjectStub(SerializedObjectId))
	{
		// If we don't reset the migrated data immediatetly we will enter an infinite recursion when trying to resolve this object's inner object's outer (this Object)
		Stub->MigratedData = nullptr;
	}
	SetResidence(Object, EResidence::Local, FRemoteServerId::GetLocalServerId());

	// Update internal flags on the migrated object. It's possible the object being migrated already existed in memory on this server and had the EInternalObjectFlags::Garbage flag set.
	// Unless the migrated version also had this flag set we need to clear it.
	// It's also possible that the local object didn't have this flag set but the migrated one has so we need to set it on this server too (it's not impossible to migrate objects marked as garbage)
	EInternalObjectFlags InternalFlags = (EInternalObjectFlags)Header.InternalFlags;
	// Clearing and setting the garbage flag needs to happen through dedicated functions
	if (!(InternalFlags & EInternalObjectFlags::Garbage))
	{
		Object->ClearGarbage();
	}
	else
	{
		Object->MarkAsGarbage();
		InternalFlags &= ~EInternalObjectFlags::Garbage;
	}
	// Any other internal flags can be set with SetInternalFlags 
	if (InternalFlags != EInternalObjectFlags::None)
	{
		Object->SetInternalFlags(InternalFlags);
	}

	return Object;
}

FORCENOINLINE void SortRemoteObjectHeadersByOuter(FArchiveRemoteObjectWriter& Ar, TArray<FRemoteObjectHeader>& ObjectHeaders)
{
	using namespace UE::CoreUObject::Private;

	struct FOuterSortPredicate
	{
		TMap<UObject*, int32> OuterLevelMap;

		bool operator()(const FRemoteObjectHeader& A, const FRemoteObjectHeader& B) const
		{
			int32 OuterALevel = OuterLevelMap.FindChecked(NoResolveObjectHandleNoRead(A.Outer.GetHandle()));
			int32 OuterBLevel = OuterLevelMap.FindChecked(NoResolveObjectHandleNoRead(B.Outer.GetHandle()));
			return OuterALevel > OuterBLevel;
		}
	} Predicate;

	// Assign a level index to each of the Serialized Objects' Outers. Indices grow from the Innermost to the Outermost Outer
	// e.g.                     World (3)
	//                             |
	//                      PersistentLevel (2)
	//                             |
	//                          Actor (1)
	//                         /         \
	//                ComponentA (0)    ComponentB (0)
	//                    |                  |
	//                SubobjectA        SubobjectB (leaf = no index)

	for (FRemoteObjectHeader& Header : ObjectHeaders)
	{
		int32 CurrentObjectOuterLevel = 0;
		for (UObject* Outer = NoResolveObjectHandleNoRead(Header.Outer.GetHandle()); Outer; Outer = FObjectHandleUtils::GetNonAccessTrackedOuterNoResolve(Outer))
		{
			int32& OuterIndex = Predicate.OuterLevelMap.FindOrAdd(Outer, CurrentObjectOuterLevel);
			if (OuterIndex < CurrentObjectOuterLevel)
			{
				OuterIndex = CurrentObjectOuterLevel;
			}
			CurrentObjectOuterLevel++;
		}
	}

	// Sort object headers from the outermost to the innermost object
	if (Predicate.OuterLevelMap.Num() > 1)
	{
		ObjectHeaders.Sort<FOuterSortPredicate>(Predicate);
	}

	// Make sure the root object header is still the first header in the array
	checkf(FRemoteObjectId(Ar.GetRootObject()) == Ar.GetRemoteObjectId(ObjectHeaders[0].RemoteId), TEXT("Root object id (%s) does not match the first object header id (%s)."),
		*FRemoteObjectId(Ar.GetRootObject()).ToString(), *Ar.GetRemoteObjectId(ObjectHeaders[0].RemoteId).ToString());

#if UE_WITH_REMOTEOBJECT_SERIALIZATION_VERIFICATION && UE_WITH_REMOTE_OBJECT_HANDLE
	// Make sure the header array is sorted. Build a RemoteId->index map once so this verification is O(N) instead of O(N^2).
	TMap<FRemoteObjectId, int32> HeaderIndexByRemoteId;
	HeaderIndexByRemoteId.Reserve(ObjectHeaders.Num());
	for (int32 HeaderIndex = 0; HeaderIndex < ObjectHeaders.Num(); ++HeaderIndex)
	{
		HeaderIndexByRemoteId.Add(Ar.GetRemoteObjectId(ObjectHeaders[HeaderIndex].RemoteId), HeaderIndex);
	}
	for (int32 HeaderIndex = 0; HeaderIndex < ObjectHeaders.Num(); ++HeaderIndex)
	{
		FRemoteObjectHeader& Header = ObjectHeaders[HeaderIndex];
		FRemoteObjectId OuterId = Header.Outer.GetRemoteId();
		const int32* OuterHeaderIndexPtr = HeaderIndexByRemoteId.Find(OuterId);
		const int32 OuterHeaderIndex = OuterHeaderIndexPtr ? *OuterHeaderIndexPtr : INDEX_NONE;
		checkf(OuterHeaderIndex < HeaderIndex, TEXT("Serialized object's[%d] %s Outer[%d] %s is serialized after the object"),
			HeaderIndex, *Ar.GetRemoteObjectId(Header.RemoteId).ToString(ERemoteIdToStringVerbosity::PathName), OuterHeaderIndex, *OuterId.ToString(ERemoteIdToStringVerbosity::PathName));
	}
#endif // UE_WITH_REMOTEOBJECT_SERIALIZATION_VERIFICATION
}

void SerializeObjectDataInternal(FArchiveRemoteObjectWriter& Ar, UObject* RequestedObject, FRemoteObjectId RequestedObjectId, TSet<UObject*>& OutObjects, ERemoteObjectSerializationFlags SerializationFlags)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(SerializeRemoteObjectDataInternal);

	using namespace UE::RemoteObject::Handle;

	TArray<FRemoteObjectHeader> ObjectHeaders;
	int32 HeaderOffset = 0;

	int32 OffsetOfHeaderOffset = 0;
	{
		FRemoteObjectWriterScope Scope(Ar, TEXT("Header"));
		Ar << RequestedObjectId;
		OffsetOfHeaderOffset = IntCastChecked<int32>(Ar.Tell());
		Ar << HeaderOffset;
	}

	// do/while loop was removed here. Previously we serialized the root object and discovered new objects to serialize
	// while serializing the root object and then its subobjects. Now  we find the entire hierarchy of objects
	// to serialize in SerializeObjectData() with GetObjectWithOuter() so no new objects to serialize will ever be discovered 
	// while serializing the prefetched hierarchy. Also previously we could skip a subobject (which could've been the requested object)
	// if it was not directly referenced by the root object. We no longer have this problem with GetObjectWithOuter().
	for (int32 SerializedObjectIndex = 0; SerializedObjectIndex < Ar.GetObjectsToSerialize().Num(); ++SerializedObjectIndex)
	{
		UObject* ObjectToSerialize = Ar.GetObjectsToSerialize()[SerializedObjectIndex];

		FRemoteObjectWriterScope Scope(Ar, ObjectToSerialize);
		FRemoteObjectHeader Header;
		Ar.PopulateObjectHeader(ObjectToSerialize, Header);

		FRemoteObjectHeader& SerializedHeader = ObjectHeaders.Emplace_GetRef(Header);
		OutObjects.Add(ObjectToSerialize);

		SerializedHeader.StartOffset = IntCastChecked<int32>(Ar.Tell());

		Ar.SerializeRemoteObject(ObjectToSerialize, SerializedHeader);
	}

	checkf(OutObjects.Contains(RequestedObject), TEXT("Requested object %s was NOT serialized"), *RequestedObject->GetPathName());

	HeaderOffset = IntCastChecked<int32>(Ar.Tell());
	Ar.Seek(OffsetOfHeaderOffset);
	Ar << HeaderOffset;
	Ar.Seek(HeaderOffset);

	// Sort objects from the outermost to the innermost. 
	// Skip sorting if there's just one object or we're resetting a borrowed object because CDO delta serialization substitutes serialized objects (archetypes) with their instances and the outers don't match
	if (OutObjects.Num() > 1)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(SerializeRemoteObjectDataSortHeaders);
		SortRemoteObjectHeadersByOuter(Ar, ObjectHeaders);
	}

	Ar.CreatePackedObjectHeaders(ObjectHeaders);

	{
		FRemoteObjectWriterScope Scope(Ar, TEXT("ObjectHeaders"));
		Ar << ObjectHeaders;
	}
}

FRemoteObjectData SerializeObjectData(UObject* InObject, TSet<UObject*>& OutObjects, TSet<UObject*>& OutReferencedObjects, const FUObjectMigrationContext* MigrationContext, ERemoteObjectSerializationFlags InFlags)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(SerializeRemoteObjectData);

	UObject* Object = InObject;
	if (GRemoteObjectsMigrateFullHierarchy && !EnumHasAnyFlags(InFlags, ERemoteObjectSerializationFlags::SkipCanonicalRootSearch))
	{
		Object = FindMigrationRootForSerialization(Object);
	}

	FRemoteObjectData ObjectData;
	ObjectData.MigrationId = UE::RemoteObject::Serialization::Private::GetNextMigrationId();
	FRemoteObjectId RequestedObjectId(InObject);

	{
		FArchiveRemoteObjectWriter Ar(Object, ObjectData, MigrationContext, nullptr, &OutReferencedObjects);
		Ar.SetMigratingRemoteObjects(true);

		EGetObjectsFlags GetObjectsFlags = EGetObjectsFlags::IncludeNestedObjects;
		EObjectFlags ExclusionFlags = EObjectFlags::RF_NoFlags;

		const bool bSavingToDatabase = MigrationContext && MigrationContext->RemoteServerId.IsDatabase();

		// Prune garbage only under a live root. A garbage root migrates whole so its state rides intact; pruning it
		// would ship a partial subtree the receiver could mistake for deliberate subobject removal.
		const bool bExcludeGarbage = MigrationContext && !bSavingToDatabase && GRemoteObjectsExcludeGarbageFromMigration
			&& !Ar.GetRootObject()->HasAnyFlags(EObjectFlags::RF_MirroredGarbage);

		if (bSavingToDatabase)
		{
			GetObjectsFlags |= EGetObjectsFlags::EvenIfUnreachable;
		}
		else if (bExcludeGarbage)
		{
			// Finished garbage (e.g. completed AbilityTasks) otherwise re-serializes on every hop of its owner. Prune
			// the whole garbage subtree from the gather; the carve-outs that must still travel are added back below.
			ExclusionFlags |= EObjectFlags::RF_MirroredGarbage;
		}

		GetObjectsWithOuter(Ar.GetRootObject(), Ar.GetObjectsToSerialize(), GetObjectsFlags, ExclusionFlags);

		// Re-add the garbage that must still travel. Only a Loan's garbage may stay behind (this server keeps and serves
		// it upon demand only); garbage whose ownership leaves with the migration would be stranded under a Remote root
		// (Outermost), so it rides along with the requested object itself. Include those Outer chains up to the root.
		if (bExcludeGarbage)
		{
			TArray<UObject*>& ObjectsToSerialize = Ar.GetObjectsToSerialize();
			auto AddWithOuterChain = [&ObjectsToSerialize, RootObject = Ar.GetRootObject()](UObject* Obj)
			{
				for (UObject* Cursor = Obj; Cursor && Cursor != RootObject; Cursor = UE::CoreUObject::Private::FObjectHandleUtils::GetNonAccessTrackedOuterNoResolve(Cursor))
				{
					ObjectsToSerialize.AddUnique(Cursor);
				}
			};

			AddWithOuterChain(InObject);

			TArray<UObject*> AllSubobjects;
			GetObjectsWithOuter(Ar.GetRootObject(), AllSubobjects, GetObjectsFlags);
			for (UObject* Sub : AllSubobjects)
			{
				if (Sub->HasAnyFlags(ExclusionFlags)
					&& MigrationContext->GetObjectMigrationSendType(Sub) != EObjectMigrationSendType::Loan)
				{
					AddWithOuterChain(Sub);
				}
			}
		}

		Ar.Reserve(Ar.GetObjectsToSerialize().Num());

		SerializeObjectDataInternal(Ar, InObject, RequestedObjectId, OutObjects, InFlags);
	}
	checkf(ObjectData.SerializedObjectHeaders.Num(), TEXT("Serialized object data for object %s is empty"), *RequestedObjectId.ToString());

#if UE_WITH_REMOTEOBJECT_SERIALIZATION_VERIFICATION
	// We are doing an aggressive warning log here because these missing reference issues are hard to track down:
	TArray<UObject*> AllSubobjects;
	GetObjectsWithOuter(InObject, AllSubobjects);
	AllSubobjects.RemoveAll([OutObjects](UObject* SubObj) { return OutObjects.Contains(SubObj); });

	auto WrappedGetNameSafe = [](const UObject* O) { return FString::Printf(TEXT("%s (%s)"), *GetNameSafe(O), *(FObjectPtr{ const_cast<UObject*>(O) }.GetRemoteId().ToString())); };
	UE_CLOGF(!AllSubobjects.IsEmpty(), LogRemoteSerialization, Warning, "SerializeObjectData for %ls did not serialize all of its SubObjects. Missed:\n  %ls", *GetNameSafe(InObject), *FString::JoinBy(AllSubobjects, TEXT(", "), WrappedGetNameSafe));
#endif

	return MoveTemp(ObjectData);
}

FORCENOINLINE void ResetRemoteObjects(const TArray<UObject*>& ObjectHierarchy)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ResetRemoteObjects)

	for (UObject* ObjectToReset : ObjectHierarchy)
	{
		// This code is copying properties from the archetype to its instance (ObjectToReset) so that the instance (ObjectToReset) is identical to the archetype.
		// At the end of this operation ObjectToReset will be referencing the archetype's subobjects but that's ok because references to the instances of subobjects
		// will be restored when deserializing the migrated data from another server.
		UObject* Archetype = FindArchetype(ObjectToReset);
		UClass* ObjectToResetClass = ObjectToReset->GetClass();
		for (TFieldIterator<FProperty> It(ObjectToReset->GetClass()); It; ++It)
		{
			FProperty* Property = *It;
			if (!Property->HasAnyPropertyFlags(CPF_Deprecated))
			{
				Property->CopyCompleteValue_InContainer(ObjectToReset, Archetype);
			}
		}
	}
}

int32 DeserializeObjectDataInternal(FArchiveRemoteObjectReader& Ar,
							FRemoteObjectData& ObjectData,
							const FUObjectMigrationContext* MigrationContext,
							TArray<FRemoteObjectId>& OutObjectRemoteIds,
							TArray<UObject*>& OutObjects,
							ERemoteObjectSerializationFlags DeserializeFlags)
{
	using namespace UE::RemoteObject::Handle;
	using namespace UE::RemoteObject::Private;
	TRACE_CPUPROFILER_EVENT_SCOPE(DeserializeObjectData);

	FRemoteObjectId RequestedObjectId;
	int32 HeaderOffset = 0;
	TArray<FRemoteObjectHeader> ObjectHeaders;
	TArray<UObject*> ResolvedPathNameObjects;
	int32 RequestedObjectIndex = -1;

	{
		FRemoteObjectReaderScope Scope(Ar, TEXT("Header"));
		Ar << RequestedObjectId;
		Ar << HeaderOffset;
	}

	const int32 ObjectDataOffset = IntCastChecked<int32>(Ar.Tell());

	Ar.Seek(HeaderOffset);
	{
		FRemoteObjectReaderScope Scope(Ar, TEXT("ObjectHeaders"));
		Ar << ObjectHeaders;
	}
	// Class is omitted from the wire because the same info lives in ObjectData.SerializedObjectHeaders[i].ClassIndex.
	// Populate it now from the resolved path-name table so the rest of the pipeline can use Header.Class directly.
	checkf(ObjectHeaders.Num() == ObjectData.SerializedObjectHeaders.Num(),
		TEXT("Header count mismatch between deserialized headers (%d) and packed headers (%d)"),
		ObjectHeaders.Num(), ObjectData.SerializedObjectHeaders.Num());
	for (int32 HeaderIndex = 0; HeaderIndex < ObjectHeaders.Num(); ++HeaderIndex)
	{
		const FNameIndexType ClassPathNameIndex = ObjectData.SerializedObjectHeaders[HeaderIndex].ClassIndex;
		ObjectHeaders[HeaderIndex].Class = CastChecked<UClass>(Ar.GetResolvedPathNameObject(ClassPathNameIndex));
	}
	Ar.Seek(ObjectDataOffset);

	if (ObjectHeaders.Num())
	{
		const FRemoteServerId LocalServerId = FRemoteServerId::GetLocalServerId();

		// Try to find any existing WeakObject serial numbers for the objects that are about to be constructed
		for (FRemoteObjectHeader& ObjectHeader : ObjectHeaders)
		{
			FRemoteObjectId SerializedObjectId = ObjectData.GetRemoteObjectId(ObjectHeader.RemoteId);
			if (FRemoteObjectStub* Stub = FindRemoteObjectStub(SerializedObjectId))
			{
				ObjectHeader.SerialNumber = Stub->SerialNumber;
				if (!Stub->Name.IsNone())
				{
					// Remote object could've been renamed when it was migrated so always make sure that it has the same name locally
					ObjectHeader.Name = ObjectData.Tables.AddUniqueName(Stub->Name);
				}
			}
		}

		const bool bReturningBorrowedObject = GResetBorrowedObjects && (MigrationContext && MigrationContext->IsOwned(ObjectData.GetRootSerializedObjectId()));
		if (bReturningBorrowedObject)
		{
			// Root object is owned by this server so we're receiving an object that was borrowed by another server.
			// In this case we don't need to reconstruct anything and we can re-use the objects that are already in memory.
			DeserializeFlags |= ERemoteObjectSerializationFlags::UseExistingObjects;
		}

		// Construct all objects first
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(ConstructRemoteObjects);

			FRemoteObjectConstructionOverrides ConstructionOverrides(ObjectData, ObjectHeaders);
			FRemoteObjectConstructionOverridesScope OverridesScope(&ConstructionOverrides);

			OutObjectRemoteIds.Reserve(ObjectHeaders.Num());
			OutObjects.Reserve(ObjectHeaders.Num());
			for (FRemoteObjectHeader& ObjectHeader : ObjectHeaders)
			{
				FRemoteObjectId SerializedObjectId = ObjectData.GetRemoteObjectId(ObjectHeader.RemoteId);
				OutObjectRemoteIds.Add(SerializedObjectId);
				OutObjects.Add(ConstructRemoteObject(ObjectData, ObjectHeader, DeserializeFlags, MigrationContext, ConstructionOverrides));
			}

			checkf(OutObjectRemoteIds.Num() == ObjectData.SerializedObjectHeaders.Num(), TEXT("The number of constructed object ids (%d) does not match the number of serialized object headers (%d)"), OutObjectRemoteIds.Num(), ObjectData.SerializedObjectHeaders.Num());
#if UE_WITH_REMOTEOBJECT_SERIALIZATION_VERIFICATION
			for (int32 ObjectIndex = 0; ObjectIndex < OutObjectRemoteIds.Num(); ++ObjectIndex)
			{
				FRemoteObjectId ConstructedObjectId = OutObjectRemoteIds[ObjectIndex];
				FRemoteObjectId SerializedObjectId = ObjectData.GetSerializedObjectId(ObjectIndex);
				checkf(ConstructedObjectId == SerializedObjectId, TEXT("Constructed object id[%d] (%s) does not match the serialized object id (%s)"), ObjectIndex, *ConstructedObjectId.ToString(), *SerializedObjectId.ToString());
			}
			for (FSerializedRemoteObjectIterator It(ObjectData); It; ++It)
			{
				UObject* SerializedObject = OutObjects[It.GetIndex()];
				UClass* HeaderClass = It.GetClass();
				checkf(SerializedObject->GetClass() == HeaderClass, TEXT("Constructed object's [%d] (%s) class does not match the serialized object header class (%s)"), It.GetIndex(), *SerializedObject->GetFullName(), *HeaderClass->GetPathName());
			}
#endif
		}

		UObject* RootObject = OutObjects.Num() ? OutObjects[0] : nullptr;
		if (!ensureMsgf(RootObject, TEXT("%hs had objects to construct but could not reconstruct them"), __func__))
		{
			return RequestedObjectIndex;
		}

		// If we are being assigned ownership, we *must* take ownership of the objects.  Note: We also may already have ownership of those objects. 
		{
			TArray<UObject*> CreatedObjects;
			CreatedObjects.Reserve(OutObjects.Num());
			CreatedObjects.Add(RootObject);
			GetObjectsWithOuter(RootObject, CreatedObjects);

			// ensure remote object stubs are created (ownership will be assigned after PostMigrate)
			for (UObject* Object : CreatedObjects)
			{
				FRemoteObjectId ObjectId(Object);

				// Garbage subobjects can be excluded from a migration payload yet remain hashed under the root
				// from a prior residence, so the outer walk above re-gathers them even though they did not arrive
				// in this bundle. They are not part of this migration and we have no authoritative knowledge of
				// where they now reside, so leave their residence/ownership untouched rather than claiming them local.
				if (!OutObjectRemoteIds.Contains(ObjectId) && Object->HasAnyInternalFlags(EInternalObjectFlags::Garbage))
				{
					continue;
				}

				// Call FindOrAddRemoteObjectStub instead of RegisterRemoteObjectId to always update the resident server id
				if (FRemoteObjectStub* Stub = FindOrAddRemoteObjectStub(ObjectId, LocalServerId))
				{
					// It's possible we created more objects than we received (maybe one of the subobjects has already been GC'd on the other side)
					// In this case make sure to assign the new object ownership to the server that owns the root object
					if (MigrationContext && !MigrationContext->TryGetOwningServerId(ObjectId).IsValid())
					{
						Stub->OwningServerId = MigrationContext->TryGetOwningServerId(OutObjectRemoteIds[0]);
					}
				}
			}

#if UE_WITH_REMOTEOBJECT_SERIALIZATION_VERIFICATION
			for (UObject* DeserializedObject : OutObjects)
			{
				checkf(!DeserializedObject || CreatedObjects.Contains(DeserializedObject), TEXT("Deserialized an object (%s) that's outside of the root object hierarchy"), *GetPathNameSafe(DeserializedObject));
			}
#endif

			if (bReturningBorrowedObject)
			{
				checkf(RootObject == OutObjects[0], TEXT("Wrong RootObject: %s, expected: %s"), *GetPathNameSafe(RootObject), *GetPathNameSafe(OutObjects[0]));
				ResetRemoteObjects(CreatedObjects);
			}
		}

		// Deserialize all objects
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(DeserializeIntoCreatedObjects);

			Ar.SetRootObject(RootObject);
			for (int32 ObjectIndex = 0; ObjectIndex < OutObjects.Num(); ++ObjectIndex)
			{
				if (UObject* Object = OutObjects[ObjectIndex])
				{
					FRemoteObjectReaderScope Scope(Ar, Object);
					Ar.Seek(ObjectHeaders[ObjectIndex].StartOffset);
					Ar.SerializeRemoteObject(Object);
					if (RequestedObjectIndex == -1 && RequestedObjectId == FRemoteObjectId(Object))
					{
						RequestedObjectIndex = ObjectIndex;
					}
				}
			}
		}
	}
	checkf(RequestedObjectIndex >= 0, TEXT("Received remote object data but the requested object (%s) was not deserialized"), *RequestedObjectId.ToString());
	return RequestedObjectIndex;
}

int32 DeserializeObjectData(FRemoteObjectData& ObjectData,
	const FUObjectMigrationContext* MigrationContext,
	TArray<FRemoteObjectId>& OutObjectRemoteIds,
	TArray<UObject*>& OutObjects,
	ERemoteObjectSerializationFlags DeserializeFlags)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(DeserializeRemoteObjectData);

	FArchiveRemoteObjectReader Ar(ObjectData, MigrationContext, DeserializeFlags);
	Ar.SetMigratingRemoteObjects(true);
	return DeserializeObjectDataInternal(Ar, ObjectData, MigrationContext, OutObjectRemoteIds, OutObjects, DeserializeFlags);
}

UObject* FindMigrationRootForSerialization(UObject* Object)
{
	// find the outermost migration root
	UObject* Cursor = Object;

	// if we walk the outer chain and don't happen to find
	// any migration roots, default to using the object itself
	UObject* Result = Object;

#if UE_WITH_REMOTE_OBJECT_HANDLE
	// walk the cursor up the entire Outer chain and update
	// Result with the outermost Outer that is a migration root
	// (this covers the case where we find a migration root
	// nested in another, we pick the outermost one)
	while (Cursor)
	{
		// We cannot serialize from a root this server does not hold, so halt before ascending into an Outer
		// that resides on another server (LocalNotReady ancestors are still walked). Residence is read before
		// the IsMigrationRoot() virtual call so a remote Outer's memory is never touched.
		if (UE::RemoteObject::Handle::GetResidence(Cursor) == EResidence::Remote)
		{
			break;
		}

		if (Cursor->IsMigrationRoot())
		{
			Result = Cursor;
		}

		Cursor = Cursor->GetOuter();
	}
#endif

	return Result;
}

} // namespace UE::RemoteObject::Serialization

namespace UE::RemoteObject::Serialization::Network
{
	// List of RPCs while borrowed per-object (Annotations are temporary data you can attach to UObjects)
	COREUOBJECT_API FUObjectAnnotationSparse<FBorrowedRpcAnnotations, /*bAutoRemove=*/true> RemoteObjects_QueuedRPCs;

	class FRemoteObjectReferenceWriter : public FMemoryWriter
	{
	public:
		FRemoteObjectReferenceWriter(TArray<uint8>& InBytes)
			: FMemoryWriter(InBytes)
		{
		}

		virtual FArchive& operator<<(UObject*& Obj) override
		{
			FRemoteObjectReference RemoteReference { FObjectPtr(Obj) };
			RemoteReference.Serialize(*this);
			return *this;
		}

		virtual FArchive& operator<<(FObjectPtr& Value) override 
		{
			FRemoteObjectReference RemoteReference(Value);
			RemoteReference.Serialize(*this);
			return *this;
		}

		virtual FArchive& operator<<(FWeakObjectPtr& Value) override
		{
			FRemoteObjectReference RemoteReference(Value);
			RemoteReference.Serialize(*this);
			return *this;
		}

		virtual FArchive& operator<<(FLazyObjectPtr& Value) override { return FArchiveUObject::SerializeLazyObjectPtr(*this, Value); }
		virtual FArchive& operator<<(FSoftObjectPtr& Value) override { return FArchiveUObject::SerializeSoftObjectPtr(*this, Value); }
		virtual FArchive& operator<<(FSoftObjectPath& Value) override { return FArchiveUObject::SerializeSoftObjectPath(*this, Value); }
	};

	class FRemoteObjectReferenceReader : public FMemoryReader
	{
	public:
		FRemoteObjectReferenceReader(TArray<uint8>& InBytes)
			: FMemoryReader(InBytes)
		{
		}

		virtual FArchive& operator<<(UObject*& Obj) override
		{
			FRemoteObjectReference RemoteReference;
			RemoteReference.Serialize(*this);
			Obj = RemoteReference.Resolve();
			return *this;
		}

		virtual FArchive& operator<<(FObjectPtr& Value) override 
		{
			FRemoteObjectReference RemoteReference;
			RemoteReference.Serialize(*this);
			Value = RemoteReference.ToObjectPtr();
			return *this;
		}

		virtual FArchive& operator<<(FWeakObjectPtr& Value) override
		{
			FRemoteObjectReference RemoteReference;
			RemoteReference.Serialize(*this);
			Value = RemoteReference.ToWeakPtr();
			return *this;
		}

		virtual FArchive& operator<<(FLazyObjectPtr& Value) override { return FArchiveUObject::SerializeLazyObjectPtr(*this, Value); }
		virtual FArchive& operator<<(FSoftObjectPtr& Value) override { return FArchiveUObject::SerializeSoftObjectPtr(*this, Value); }
		virtual FArchive& operator<<(FSoftObjectPath& Value) override { return FArchiveUObject::SerializeSoftObjectPath(*this, Value); }
	};

	void EnqueueRPC(UObject* RootObject, UObject* SubObject, UFunction* Function, void* Parameters)
	{
		// Serialize Parameters, taking into account objects need to be stored as remote object references
		TArray<uint8> SerializedParams;
		{
			FRemoteObjectReferenceWriter RemoteObjectReferenceWriter(SerializedParams);
			FStructuredArchiveFromArchive StructuredRemoteObjectReferenceArchive(RemoteObjectReferenceWriter);

			for (TFieldIterator<FProperty> PropertyIt(Function); PropertyIt && PropertyIt->HasAnyPropertyFlags(CPF_Parm); ++PropertyIt)
			{
				uint8* Param = PropertyIt->ContainerPtrToValuePtr<uint8>(Parameters);
				PropertyIt->SerializeItem(StructuredRemoteObjectReferenceArchive.GetSlot(), Param);
			}
		}

		// Append the data to the existing annotation (or create a new one)
		FBorrowedRpcAnnotations AnnotationInstance = RemoteObjects_QueuedRPCs.GetAndRemoveAnnotation(RootObject);
		FBorrowedRpcAnnotations::FBorrowedSerializedRPC& BorrowedRPC = AnnotationInstance.SerializedRPCs.Emplace_GetRef();

		// Create an entry in the annotations for this RPC
		BorrowedRPC.SubObject = SubObject;
		BorrowedRPC.FunctionName = Function->GetFName();
		BorrowedRPC.Params = MoveTemp(SerializedParams);

		// Store the modified annotation back
		RemoteObjects_QueuedRPCs.AddAnnotation(RootObject, MoveTemp(AnnotationInstance));

		UE_LOGF(LogRemoteSerialization, Verbose, "Enqueing RPC %ls on root object %ls and sub-object %ls", *Function->GetName(), *GetNameSafe(RootObject), *GetNameSafe(SubObject));
	}

	void SerializeRPCQueue(UObject* RootObject, FArchive& Ar)
	{
		// Remove if saving (or create if none exists / loading).
		FBorrowedRpcAnnotations AnnotationInstance = RemoteObjects_QueuedRPCs.GetAndRemoveAnnotation(RootObject);
		AnnotationInstance.Serialize(Ar);

		// If we're loading, add our annotation back for PostMigrate to handle it correctly
		if (Ar.IsLoading() && !AnnotationInstance.IsDefault())
		{
			RemoteObjects_QueuedRPCs.AddAnnotation(RootObject, MoveTemp(AnnotationInstance));
		}
	}

	void ProcessRPC(UObject* TargetObject, FBorrowedRpcAnnotations::FBorrowedSerializedRPC& RPC)
	{
		UFunction* Function = TargetObject->FindFunction(RPC.FunctionName);
		if (!Function)
		{
			UE_LOGF(LogRemoteSerialization, Warning, "Cannot find function %ls on object %ls", *RPC.FunctionName.ToString(), *TargetObject->GetName());
			return;
		}

		uint8* Params = static_cast<uint8*>(FMemory_Alloca(Function->ParmsSize));
		FMemory::Memzero(Params, Function->ParmsSize);

		for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			It->InitializeValue_InContainer(Params);
		}

		// Deserailize RPC arguments into memory.
		FRemoteObjectReferenceReader RemoteObjectReferenceReader(RPC.Params);
		FStructuredArchiveFromArchive StructuredRemoteObjectReferenceArchive(RemoteObjectReferenceReader);

		for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			uint8* PropertyMemory = It->ContainerPtrToValuePtr<uint8>(Params);
			It->SerializeItem(StructuredRemoteObjectReferenceArchive.GetSlot(), PropertyMemory);
		}

		// Call the RPC function.
		UE_LOGF(LogRemoteSerialization, Verbose, "Processing queued RPC %ls on %ls", *Function->GetName(), *TargetObject->GetName());
		ensureMsgf(UE::RemoteObject::Handle::IsOwned(TargetObject), TEXT("%hs: %s is Not Owned so we cannot process the RPC!"), __FUNCTION__, *GetNameSafe(TargetObject));
		TargetObject->ProcessEvent(Function, Params);

		for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			It->DestroyValue_InContainer(Params);
		}
	}

	void ProcessRPCQueue(UObject* RootObject)
	{
		FBorrowedRpcAnnotations AnnotationInstance = RemoteObjects_QueuedRPCs.GetAndRemoveAnnotation(RootObject);

		for (FBorrowedRpcAnnotations::FBorrowedSerializedRPC& RPC : AnnotationInstance.SerializedRPCs)
		{
			UObject* SubObject = RPC.SubObject.Get();
			UObject* TargetObject = SubObject ? SubObject : RootObject;

			if (!TargetObject)
			{
				UE_LOGF(LogRemoteSerialization, Error, "Cannot find the target object for function %ls on root object %ls", *RPC.FunctionName.ToString(), *GetNameSafe(RootObject));
				continue;
			}

			ProcessRPC(TargetObject, RPC);
		}
	}
}