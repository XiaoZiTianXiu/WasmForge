// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Logging/StructuredLog.h"
#include "Memory/MemoryView.h"
#include "PlainPropsBind.h"
#include "PlainPropsUObjectMetaBindingsInternal.h"
#include "PlainPropsMount.h"
#include "PlainPropsRestoreOverridableInternal.h"
#include "PlainPropsRoundtripTest.h"
#include "PlainPropsUeCoreBindings.h"
#include "PlainPropsUObjectBindingsInternal.h"
#include "PlainPropsUObjectHooks.h"
#include "PlainPropsUObjectLoadSave.h"
#include "PlainPropsUObjectRuntime.h"
#include "PlainPropsVisitSchema.h"
#include "Serialization/MemoryReader.h"
#include "Templates/TupleFwd.h"
#include "UObject/LinkerLoad.h"
#include "UObject/NameBatchSerialization.h"
#include "UObject/OverridableManager.h"
#include "UObject/UObjectThreadContext.h"

namespace PlainProps::UE
{

////////////////////////////////////////////////////////////////////////////////
template<typename T>
static TConstArrayView<T> GrabNumAndArray(/* in-out */ FByteReader& It)
{
	uint32 Num = It.Grab<uint32>();
	return MakeArrayView(reinterpret_cast<const T*>(It.GrabBytes(Num * sizeof(T))), Num);
}

static bool IsStructMeta(FStructSchemaHandle SchemaHandle, TConstArrayView<FStructId> LoadStructIds, /* in-out */ TMap<FBindId, bool>& IsStructMetaCache)
{
	check(LoadStructIds.IsValidIndex(SchemaHandle.Id.Idx));
	const FBindId BindId(LoadStructIds[SchemaHandle.Id.Idx]);
	if (bool* bCachedIsStructMeta = IsStructMetaCache.Find(BindId))
	{
		return *bCachedIsStructMeta;
	}

	if (BindId == GUE.Structs.Struct)
	{
		return IsStructMetaCache.Emplace(BindId, true);
	}

	const FOptionalStructSchemaHandle OptionalSuper = FSchemaVisitor(SchemaHandle).GetDeclSuper();
	if (!OptionalSuper)
	{
		return IsStructMetaCache.Emplace(BindId, false);
	}

	const FStructSchemaId SuperSchemaId = OptionalSuper.Id.Get();
	check(LoadStructIds.IsValidIndex(SuperSchemaId.Idx));
	const bool bIsStructMeta = IsStructMeta({ SuperSchemaId, SchemaHandle.Batch }, LoadStructIds, IsStructMetaCache);
	return IsStructMetaCache.Emplace(BindId, bIsStructMeta);
}

FBatchLoader::FBatchLoader(const FCustomBindings& InCustoms, FMemoryView Data, TPair<FSensitiveName, FSensitiveName> RemapNames)
: Customs(InCustoms)
{
	// Read ids
	FByteReader It(Data);
	verify(It.Grab<uint32>() == Magics[0]);
	ReadStableNames(It);

	// Remap original/saved names to load/instance runtime names,
	// for now if the package name of the batch itself has been saved (e.g. for a blueprint class scope name),
	// then replace it with its load/instance package name
	if (RemapNames.Key != RemapNames.Value)
	{
		if (FSensitiveName* Name = Algo::Find(Names, FSensitiveName(RemapNames.Key)))
		{
			*Name = FSensitiveName(RemapNames.Value);
		}
	}

	// Read and mount schemas
	verify(It.Grab<uint32>() == Magics[1]);
	It.SkipAlignmentPadding<uint32>();
	uint32 SchemasSize = It.Grab<uint32>();
	const FSchemaBatch* SavedSchemas = ValidateSchemas(It.GrabSlice(SchemasSize));

	// Bind saved ids to runtime ids, make new schemas with new ids and mount them
	FIdTranslator RuntimeIds(GUE.Names, MakeConstArrayView(Names), *SavedSchemas);
	TranslatedSchemas = CreateTranslatedSchemas(*SavedSchemas, RuntimeIds.Translation);
	FSchemaBatchId Batch = MountReadSchemas(TranslatedSchemas);
	LoadStructIds = RuntimeIds.Translation.GetStructIds(NumStructSchemas(Batch));

	// Read objects
	verify(It.Grab<uint32>() == Magics[2]);
	while (uint64 NumBytes = It.GrabVarIntU())
	{	
		FByteReader ObjIt(It.GrabSlice(NumBytes));
		verify(ObjIt.Grab<uint32>() == Magics[3]);
		const FStructSchemaId Id = { ObjIt.Grab<uint32>() };
		Objects.Add({ { Id, Batch }, ObjIt});
	}

	verify(It.Grab<uint32>() == Magics[4]);
	ObjectMap = GrabNumAndArray<uint32>(It);
	check(ObjectMap.Num() >= Objects.Num());
	check(!Objects.IsEmpty());

	// Read default instances, keyed by object index
	verify(It.Grab<uint32>() == Magics[5]);
	while (uint64 NumBytes = It.GrabVarIntU())
	{
		FByteReader InstanceIt(It.GrabSlice(NumBytes));
		const int32 ObjectIndex = IntCastChecked<int32>(InstanceIt.Grab<uint32>());
		const FStructSchemaId DefaultInstanceId = { InstanceIt.Grab<uint32>() };
		DefaultInstanceViews.Add(ObjectIndex, { { DefaultInstanceId, Batch }, InstanceIt });
	}

	// Declare and bind meta schemas before creating load plans
	BindStructMetas();

	// Finally create load plans
	Plans = CreateLoadPlans(Batch, Customs, GUE.Schemas, LoadStructIds, ESchemaFormat::StableNames);
}

FBatchLoader::~FBatchLoader()
{
	Plans.Reset();
	if (!Objects.IsEmpty())
	{
		UnmountReadSchemas(Objects[0].Schema.Batch);
	}
	DestroyTranslatedSchemas(TranslatedSchemas);
}

void FBatchLoader::BindStructMetas()
{
	TSet<FStructSchemaId> VisitedSchemas;
	TMap<FBindId, bool> IsStructMetaCache;
	for (const FStructView& StructView : Objects)
	{
		if (VisitedSchemas.Contains(StructView.Schema.Id))
		{
			continue;
		}

		VisitedSchemas.Add(StructView.Schema.Id);
		if (IsStructMeta(StructView.Schema, LoadStructIds, IsStructMetaCache))
		{
			const FBindId BindId(LoadStructIds[StructView.Schema.Id.Idx]);
			BindStructMeta(BindId, StructView.Schema, LoadStructIds);
			++NumMetaBound;
		}
	}
}

void FBatchLoader::ReadStableNames(FByteReader& It)
{
	TConstArrayView64<uint8> NameBatch = GrabNumAndArray<uint8>(It);
	TConstArrayView<int32> NameNumbers = GrabNumAndArray<int32>(It);
	FMemoryReaderView Ar(MakeArrayView(NameBatch.GetData(), NameBatch.Num()));
	TArray<FDisplayNameEntryId> NameEntries = LoadNameBatch(Ar);
	Names.Reserve(NameEntries.Num());
	check(NameEntries.Num() == NameNumbers.Num());
	for (int64 Idx = 0, Num = NameEntries.Num(); Idx < Num; ++Idx)
	{
		Names.Emplace(NameEntries[Idx].ToName(NameNumbers[Idx]));
	}
}

void FBatchLoader::Load(UObject* Dst, int32 ObjectIndex)
{
	if (UStruct* Struct = Cast<UStruct>(Dst))
	{
		LoadMeta(Struct, ObjectIndex);
	}
	else
	{
		LoadObject(Dst, ObjectIndex);
	}
}

void FBatchLoader::LoadObject(UObject* Dst, FStructView In)
{
	if (!HasLoadPlan(In.Schema.Id, *Plans))
	{
		UpdateLoadPlans(*Plans, Customs, GUE.Schemas, LoadStructIds);
		++NumPlansUpdated;
	}

	LoadStruct(Dst, In.Values, In.Schema.Id, *Plans);
	++NumLoaded;
}

void FBatchLoader::LoadObject(UObject* Dst, int32 ObjectIndex)
{
	FStructView In = GetStructView(ObjectIndex);

	if (FOverriddenPropertySet* Overrides = FOverridableManager::Get().GetOverriddenProperties(Dst))
	{
		FScopeRestoreOverrides RestoreScope(Overrides);
		LoadObject(Dst, In);
		RestoreObjectOverrides(Dst, ObjectIndex, *Overrides);
	}
	else
	{
		LoadObject(Dst, In);
	}
}

void FBatchLoader::LoadMeta(UStruct* Struct, int32 ObjectIndex)
{
	LoadObject(Struct, GetStructView(ObjectIndex));

	// Explicitly call Link for all types immediately after loading all named and type-declared meta properties
	Struct->Link(*Struct->GetLinker(), true);

	FBindId BindId = GUE.Names.IndexBindId(PlainProps::UE::IndexStruct(Struct));
	bool bRebind = !!GUE.Schemas.FindStruct(BindId);
	if (bRebind)
	{
		UE::DropStruct(BindId, Struct);
	}
	BindStructOnly(BindId, Struct);
	BindStructDefaultInstance(Struct);

	UE_LOGFMT(LogPlainPropsUObject, Log, " {Action} loaded dynamic struct {BindId}", bRebind ? "Re-binding" : "Binding", GUE.Debug.Print(BindId));

	LoadDefaultInstance(Struct, ObjectIndex);
}

void FBatchLoader::LoadDefaultInstance(UStruct* Struct, int32 ObjectIndex)
{
	const FStructView* DefaultInstanceView = GetDefaultInstanceView(ObjectIndex);
	if (!DefaultInstanceView)
	{
		return;
	}

	UpdateLoadPlans(*Plans, Customs, GUE.Schemas, LoadStructIds);

	LoadStruct(Struct, DefaultInstanceView->Values, DefaultInstanceView->Schema.Id, *Plans);
}

void FBatchLoader::RestoreObjectOverrides(UObject* Object, int32 ObjectIndex, FOverriddenPropertySet& Overrides)
{
	FStructView StructView = GetStructView(ObjectIndex);

	FRestoreContext Ctx{ GUE.Schemas, GUE.Customs, GUE.Metadatas, MakeConstArrayView(LoadStructIds) };

	RestoreStructOverrides(Object->GetClass(), StructView, Overrides, Ctx);
}

FStructView FBatchLoader::GetStructView(int32 ObjectIndex) const
{
	check(ObjectIndex < ObjectMap.Num());
	uint32 Index = ObjectMap[ObjectIndex];

	check(int32(Index) < Objects.Num());
	return Objects[Index];
}

const FStructView* FBatchLoader::GetDefaultInstanceView(int32 ObjectIndex) const
{
	check(ObjectIndex < ObjectMap.Num());
	return DefaultInstanceViews.Find(static_cast<int32>(ObjectMap[ObjectIndex]));
}

} // namespace PlainProps::UE
