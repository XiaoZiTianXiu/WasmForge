// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Array.h"
#include "PlainPropsBuild.h"
#include "PlainPropsLoad.h"
#include "PlainPropsSave.h"

class FArchive;
class FLinkerSave;
class FText;
class UClass;
class UStruct;
struct FOverriddenPropertySet;

namespace PlainProps::UE
{

class FSensitiveName;
class FUObjectPacket;

////////////////////////////////////////////////////////////////////////////////
inline constexpr uint32 Magics[] = {
	0xFEEDF00D,
	0xABCD1234,
	0xDADADAAA,
	0x99887766,
	0xF0F1F2F3,
	0xDEFA17DE
};



////////////////////////////////////////////////////////////////////////////////
FUObjectPacket	CreateUObjectPacket(const FLinkerSave& LinkerSave, TArray<FText>* OutTexts=nullptr);
void			WriteUObjectPacket(FArchive&, const FUObjectPacket&);
int64			FindUObjectPacket(const FLinkerLoad&);
FUObjectPacket	ReadUObjectPacket(FArchive&);
FUObjectPacket	ReadUObjectPacket(FLinkerLoad&, int64 Pos=-1);



////////////////////////////////////////////////////////////////////////////////
class FUObjectPacket
{
public:
	using FBufferType = TArray64<uint8>;

					FUObjectPacket() = default;
					FUObjectPacket(FBufferType&& Rhs) : Data(MoveTemp(Rhs)) {}
					FUObjectPacket(FUObjectPacket&& Rhs) = default;
	FUObjectPacket& operator = (FUObjectPacket&& Rhs) = default;
	bool			IsValid() const			{ return !Data.IsEmpty(); }
	operator		FBufferType& ()			{ return Data; }
	operator		FMemoryView () const	{ return FMemoryView(Data); }

private:
					FUObjectPacket(const FUObjectPacket&) = delete;
					FUObjectPacket& operator = (const FUObjectPacket&) = delete;
	FBufferType		Data;
};



////////////////////////////////////////////////////////////////////////////////
class FBatchSaver
{
public:
	~FBatchSaver();
	FBatchSaver(FCustomBindings& Customs, int32 NumReserve);
	void Save(FBindId Id, const UObject* Object, const UObject* Arch);
	void SaveMeta(FBindId Id, const UStruct* Struct);
	void SaveObjectWithOverrides(FBindId Id, const UObject* Object, const FOverriddenPropertySet& Overriddes, const UObject* Arch);
	void Skip(FBindId Id, const UObject* Object);
	TArray64<uint8>	Write(TArray<FStructId>* OutRuntimeIds = nullptr) const;

private:
	struct FSavedObject;
	struct FSavedDefault;

	FBuiltStruct* SaveImpl(FBindId Id, const UStruct* Class, const UObject* Object, const UStruct* ArchClass, const UObject* Arch);
	void WriteStableNames(TArray64<uint8>& Out, TConstArrayView<FNameId> UsedNames) const;

	TArray<FSavedObject>		SavedObjects;
	TArray<uint32>				ObjectMap;
	TArray<FSavedDefault>		SavedDefaults;
	mutable FScratchAllocator	Scratch;
	FSaveContext				FlatCtx;
	FSaveContext				DeltaCtx;
};



////////////////////////////////////////////////////////////////////////////////
class FBatchLoader
{
public:
	static inline int32 NumMetaBound = 0;
	static inline int32 NumLoaded = 0;
	static inline int32 NumPlansUpdated = 0;

	FBatchLoader(const FCustomBindings& InCustoms, FMemoryView Data, TPair<FSensitiveName, FSensitiveName> RemapNames);
	~FBatchLoader();
	void Load(UObject* Dst, int32 ObjectIndex);

private:
	void BindStructMetas();
	void LoadObject(UObject* Dst, int32 ObjectIndex);
	void LoadMeta(UStruct* Dst, int32 ObjectIndex);
	void LoadObject(UObject* Dst, FStructView StructView);
	void LoadDefaultInstance(UStruct* Struct, int32 ObjectIndex);
	void RestoreObjectOverrides(UObject* Object, int32 ObjectIndex, FOverriddenPropertySet& Overrides);
	FStructView GetStructView(int32 ObjectIndex) const;
	const FStructView* GetDefaultInstanceView(int32 ObjectIndex) const;
	void ReadStableNames(FByteReader& It);

	const FCustomBindings&		Customs;
	const FSchemaBatch*			TranslatedSchemas = nullptr;
	TArray<FSensitiveName>		Names;
	TArray<FStructId>			LoadStructIds;
	TArray<FStructView>			Objects;
	TConstArrayView<uint32>		ObjectMap;
	TMap<int32, FStructView>	DefaultInstanceViews;
	FLoadBatchPtr				Plans;
};

} // namespace PlainProps::UE
