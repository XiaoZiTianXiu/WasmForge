// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PlainPropsLinker.h"
#include "PlainPropsRestoreOverridableInternal.h"
#include "PlainPropsUObjectLoadSave.h"
#include "UObject/LinkerLoad.h"
#include "UObject/LinkerSave.h"
#include "UObject/PackageOffsetTable.h"
#include "UObject/OverridableManager.h"

namespace PlainProps::UE
{

////////////////////////////////////////////////////////////////////////////////
FType			IndexStruct(const UStruct*);
FType			IndexStructMeta(const UStruct*);
const UStruct*	SkipEmptyBases(const UStruct*);



////////////////////////////////////////////////////////////////////////////////
enum EPlainPropsMarker : uint32
{
	Open	= 0x524d524d,
	Close	= 0x726d726d,
};

////////////////////////////////////////////////////////////////////////////////
FUObjectPacket CreateUObjectPacket(const FLinkerSave& LinkerSave, TArray<FText>* OutTexts)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(CreateUObjectPacket);

	FLinkerPropertyBatch Properties(LinkerSave);
	FLinkerPropertyBindings Customs(Properties, GUE.Customs);
	FBatchSaver BatchSaver(Customs.Overlay, LinkerSave.ExportMap.Num());

	for (const FObjectExport& Export : LinkerSave.ExportMap)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(SaveExport);

		const UStruct* Struct;

		if ((Struct = Cast<UStruct>(Export.Object)))
		{
			// Save data defined UStructs as meta structs (_C_META)
			check(!FOverridableManager::Get().GetOverriddenProperties(Export.Object));
			FBindId Id = GUE.Names.IndexBindId(PlainProps::UE::IndexStructMeta(Struct));
			if (GUE.Customs.FindStruct(Id))
			{
				BatchSaver.SaveMeta(Id, Struct);
				continue;
			}
		}

		Struct = SkipEmptyBases(Export.Object->GetClass());
		FBindId Id = GUE.Names.IndexBindId(PlainProps::UE::IndexStruct(Struct));
		if (const FOverriddenPropertySet* Overriddes = FOverridableManager::Get().GetOverriddenProperties(Export.Object))
		{
			BatchSaver.SaveObjectWithOverrides(Id, Export.Object, *Overriddes, Export.Object->GetArchetype());
		}
		else if (GUE.Schemas.FindStruct(Id))
		{
			BatchSaver.Save(Id, Export.Object, Export.Object->GetArchetype());
		}
		else
		{
			BatchSaver.Skip(Id, Export.Object);
		}
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(BatchWrite);
	FUObjectPacket Ret = BatchSaver.Write();

	if (OutTexts != nullptr)
	{
		*OutTexts = MoveTemp(Properties.GrabTexts());
	}

	return Ret;
}

////////////////////////////////////////////////////////////////////////////////
void WriteUObjectPacket(FArchive& Archive, const FUObjectPacket& Packet)
{
	FMemoryView View(Packet);

	uint32 Markers[] = { EPlainPropsMarker::Open, EPlainPropsMarker::Close };
	uint32 BlobSize = uint32(View.GetSize());
	void* WriteOnlyPtr = (void*)(View.GetData());

	Archive << Markers[0];
	Archive << BlobSize;
	Archive.Serialize(WriteOnlyPtr, BlobSize);
	Archive << Markers[1];
}

////////////////////////////////////////////////////////////////////////////////
int64 FindUObjectPacket(const FLinkerLoad& Linker)
{
	const FPackageOffsetTable& OffsetTable = Linker.OffsetTable;
	FPackageOffsetTable::FSpan AuxSpan = OffsetTable.Find("ness");
	if (!AuxSpan)
	{
		return -1;
	}

	return AuxSpan.Offset;
}

////////////////////////////////////////////////////////////////////////////////
FUObjectPacket ReadUObjectPacket(FArchive& Archive)
{
	uint32 Marker, Size;

	Archive << Marker;
	check(Marker == EPlainPropsMarker::Open);

	Archive << Size;

	TArray64<uint8> Data;
	Data.SetNumUninitialized(Size);
	Archive.Serialize(Data.GetData(), Size);

	Archive << Marker;
	check(Marker == EPlainPropsMarker::Close);

	return FUObjectPacket(MoveTemp(Data));
}

////////////////////////////////////////////////////////////////////////////////
FUObjectPacket ReadUObjectPacket(FLinkerLoad& Linker, int64 Pos)
{
	if (Pos < 0)
	{
		Pos = FindUObjectPacket(Linker);
		if (Pos < 0)
		{
			return {};
		}
	}

	FArchive* Loader = Linker.GetLoader_Unsafe();
	check(Loader != nullptr);

	int64 RestorePos = Loader->Tell();
	Loader->Seek(Pos);
	FUObjectPacket Packet = ReadUObjectPacket(*Loader);
	Loader->Seek(RestorePos);
	return Packet;
}

} // namespace PlainProps::UE
