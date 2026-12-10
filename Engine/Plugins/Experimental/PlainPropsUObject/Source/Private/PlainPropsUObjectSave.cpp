// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PlainPropsBuildSchema.h"
#include "PlainPropsLinker.h"
#include "PlainPropsUeCoreBindings.h"
#include "PlainPropsUObjectLoadSave.h"
#include "PlainPropsUObjectRuntime.h"
#include "PlainPropsWrite.h"
#include "Serialization/BufferWriter.h"
#include "UObject/LinkerSave.h"
#include "UObject/NameBatchSerialization.h"
#include "UObject/OverridableManager.h"

namespace PlainProps::UE
{

const UStruct* SkipEmptyBases(const UStruct*);
bool ShouldBind(const UStruct*);
FType IndexStruct(const UStruct*);
FType IndexStructMeta(const UStruct*);
FType IndexStructDefaultInstance(const UStruct*);
bool HasStructDefaultInstance(const UStruct*);
FBuiltStruct* SaveStructOverrides(const FOverriddenPropertySet&, FBaseline, FBindId, const FSaveContext&);

template<typename ArrayType>
static void WriteNumAndArray(TArray64<uint8>& Out, const ArrayType& Items)
{
	WriteInt(Out, IntCastChecked<uint32>(Items.Num()));
	WriteArray(Out, Items);
}

struct FBatchSaver::FSavedObject
{
	FBindId			Id;
	FBuiltStruct*	Built;
};

struct FBatchSaver::FSavedDefault
{
	uint32			ObjectIndex;
	FBindId			Id;
	FBuiltStruct*	Built;
};

FBatchSaver::~FBatchSaver() = default;

FBatchSaver::FBatchSaver(FCustomBindings& Customs, int32 NumReserve)
: FlatCtx{{GUE.Schemas, Customs}, Scratch, nullptr}
, DeltaCtx{{GUE.Schemas, Customs}, Scratch, &GUE.Defaults}
{
	SavedObjects.Reserve(NumReserve);
	ObjectMap.Reserve(NumReserve);
}

FBuiltStruct* FBatchSaver::SaveImpl(FBindId Id, const UStruct* Class, const UObject* Object, const UStruct* ArchClass, const UObject* Arch)
{
	// If Arch, delta-serialize the matching part of the object inheritance chain

	if (ArchClass == nullptr || Class == ArchClass)
	{
		return SaveStructDelta(Object, FBaseline(Arch), Id, DeltaCtx);
	}

	// Archetype is some super class, save derived part(s) with null archetype
	check(Class->IsChildOf(ArchClass));
	TArray<FDefaultLink, TInlineAllocator<4>> Chain;
	const UStruct* SuperIt = Class;
	while ((SuperIt = SkipEmptyBases(SuperIt->GetInheritanceSuper())))
	{
		Chain.Emplace(nullptr);
		if (SuperIt == ArchClass)
		{
			Chain.Emplace(Arch);
			check(Object->HasAllFlags(RF_ClassDefaultObject));
			check(!Object->GetClass()->HasAllClassFlags(CLASS_Native));
			return SaveStructDelta(Object, FBaseline(Chain.GetData(), Chain.Num()), Id, DeltaCtx);
		}
	}

	checkf(!SkipEmptyBases(ArchClass), TEXT("Code missing for skipped ArchClass without skipping all ArchClass's supers"));

	// ArchClass was skipped so skip delta serialization, but use
	// DeltaCtx for IDefaultStructs lookup of range-of-structs
	return SaveStruct(Object, Id, DeltaCtx);
}

void FBatchSaver::Save(FBindId Id, const UObject* Object, const UObject* Arch)
{
	FBuiltStruct* Built;
	if (Arch)
	{
		const UStruct* Class = SkipEmptyBases(Object->GetClass());
		const UStruct* ArchClass = SkipEmptyBases(Arch->GetClass());
		Arch = ArchClass ? Arch : nullptr;
		check(Class);
		Built = SaveImpl(Id, Class, Object, ArchClass, Arch);
	}
	else
	{
		Built = SaveImpl(Id, Object->GetClass(), Object, nullptr, nullptr);
	}
	ObjectMap.Add(SavedObjects.Num());
	SavedObjects.Emplace(Id, Built);
}

void FBatchSaver::SaveMeta(FBindId Id, const UStruct* Struct)
{
	const int32 ObjectIndex = SavedObjects.Num();
	Save(Id, Struct, Struct->GetClass()->GetDefaultObject());
	check(ObjectIndex == SavedObjects.Num() - 1);

	if (HasStructDefaultInstance(Struct))
	{
		const FBindId DefaultId = GUE.Names.IndexBindId(IndexStructDefaultInstance(Struct));
		if (GUE.Customs.FindStruct(DefaultId))
		{
			FBuiltStruct* BuiltDefault = SaveStruct(Struct, DefaultId, DeltaCtx);
			SavedDefaults.Emplace(ObjectIndex, DefaultId, BuiltDefault);
		}
	}
}

void FBatchSaver::SaveObjectWithOverrides(FBindId Id, const UObject* Object, const FOverriddenPropertySet& Overriddes, const UObject* Arch)
{
	FBuiltStruct* Built = SaveStructOverrides(Overriddes, FBaseline(Arch), Id, DeltaCtx);
	
	ObjectMap.Add(SavedObjects.Num());
	SavedObjects.Emplace(Id, Built); 
}

void FBatchSaver::Skip(FBindId Id, const UObject* Object)
{
	ObjectMap.Add(~0u);
}

void FBatchSaver::WriteStableNames(TArray64<uint8>& Out, TConstArrayView<FNameId> UsedNames) const
{
	// Use existing SaveNameBatch() API for now, can be optimized later

	TArray<FDisplayNameEntryId> Entries;
	TArray<int32> Numbers;
	Entries.Reserve(UsedNames.Num());
	Numbers.Reserve(UsedNames.Num());
	for (FNameId NameId : UsedNames)
	{
		FSensitiveName SensitiveName = GUE.Names.ResolveName(NameId);
		FName Name = SensitiveName.ToName();
		Entries.Add(FDisplayNameEntryId(Name));
		Numbers.Add(Name.GetNumber());
	}

	FBufferWriter NameMapArchive(nullptr, 0, EBufferWriterFlags::AllowResize | EBufferWriterFlags::TakeOwnership);
	SaveNameBatch(Entries, NameMapArchive);

	WriteNumAndArray(Out, TArrayView<uint8>(static_cast<uint8*>(NameMapArchive.GetWriterData()), static_cast<int32>(NameMapArchive.Tell())));
	WriteNumAndArray(Out, Numbers);
}

TArray64<uint8>	FBatchSaver::Write(TArray<FStructId>* OutRuntimeIds) const
{
	ESchemaFormat Format = OutRuntimeIds ? ESchemaFormat::InMemoryNames : ESchemaFormat::StableNames;

	// Build partial schemas
	const FBindDeclarations Types(GUE.Enums, FlatCtx.Customs, GUE.Schemas);
	FSchemasBuilder SchemaBuilders(GUE.Names, Types, Scratch, Format);
	for (const FSavedObject& Object : SavedObjects)
	{
		SchemaBuilders.NoteStructAndMembers(Object.Id, *Object.Built);
	}
	for (const FSavedDefault& Default : SavedDefaults)
	{
		SchemaBuilders.NoteStructAndMembers(Default.Id, *Default.Built);
	}
	FBuiltSchemas Schemas = SchemaBuilders.Build();

	// Save schema ids on the side when using InMemoryNames
	if (OutRuntimeIds)
	{
		*OutRuntimeIds = ExtractRuntimeIds(Schemas);
	}

	FWriter Writer(GUE.Names, Types, Schemas, Format);
	TArray64<uint8> Out;

	WriteInt(Out, Magics[0]);
	// Write out FNames when using StableNames
	if (!OutRuntimeIds)
	{
		WriteStableNames(Out, Writer.GetUsedNames());
	}

	// Write schemas
	WriteInt(Out, Magics[1]);
	WriteAlignmentPadding<uint32>(Out);
	TArray64<uint8> Tmp;
	Writer.WriteSchemas(/* Out */ Tmp);
	WriteNumAndArray(Out, TArrayView<const uint8, int64>(Tmp));
	Tmp.Reset();

	// Write objects
	WriteInt(Out, Magics[2]);
	for (const FSavedObject& Object : SavedObjects)
	{
		WriteInt(/* out */ Tmp, Magics[3]);
		WriteInt(/* out */ Tmp, Writer.GetWriteId(Object.Id).Get().Idx);
		Writer.WriteMembers(/* out */ Tmp, Object.Id, *Object.Built);
		WriteSkippableSlice(Out, Tmp);
		Tmp.Reset();
	}

	// Write object terminator
	WriteSkippableSlice(Out, TConstArrayView64<uint8>());
	WriteInt(Out, Magics[4]);

	// Write object map that allows for empty objects/(indices) without built data
	WriteNumAndArray(Out, ObjectMap);

	// Write default instances on the side, keyed by object index (only objects that have one)
	WriteInt(Out, Magics[5]);
	for (int32 DefaultIndex = 0; DefaultIndex < SavedDefaults.Num(); ++DefaultIndex)
	{
		const FSavedDefault& Default = SavedDefaults[DefaultIndex];
		WriteInt(/* out */ Tmp, Default.ObjectIndex);
		WriteInt(/* out */ Tmp, Writer.GetWriteId(Default.Id).Get().Idx);
		Writer.WriteMembers(/* out */ Tmp, Default.Id, *Default.Built);
		WriteSkippableSlice(Out, Tmp);
		Tmp.Reset();
	}

	// Write default instance terminator
	WriteSkippableSlice(Out, TConstArrayView64<uint8>());

	return Out;
}

} // namespace PlainProps::UE
