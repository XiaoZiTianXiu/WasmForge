// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PlainPropsLinker.h"
#include "Logging/StructuredLog.h"
#include "PlainPropsSpecify.h"
#include "PlainPropsUObjectBindingsInternal.h"
#include "UObject/LinkerLoad.h"
#include "UObject/LinkerSave.h"
#include "UObject/TextProperty.h"

namespace UE::Private::Serialization
{

COREUOBJECT_API bool IsUnsaveable(const FLinkerSave&, UObject*);
COREUOBJECT_API UObject* ResolveResource(FLinkerLoad&, FPackageIndex);

}

namespace PlainProps::UE
{

template <> bool DiffProperty(const FName& A, const FName& B) { return !A.IsEqual(B, ENameCase::CaseSensitive); }
template <> bool DiffProperty(const FText& A, const FText& B) { return !FTextProperty::Identical_Implementation(A, B, 0); }
template <> bool DiffProperty(const FObjectHandle& A, const FObjectHandle& B) { return A != B; }
template <> bool DiffProperty(const FSoftObjectPath& A, const FSoftObjectPath& B) { return A != B; }
template <> bool DiffProperty(const FWeakObjectPtr& A, const FWeakObjectPtr& B) { return A != B; }
template <> bool DiffProperty(const FSoftObjectPtr& A, const FSoftObjectPtr& B) { return A != B; }
template <> bool DiffProperty(const FLazyObjectPtr& A, const FLazyObjectPtr& B) { return A != B; }



FLinkerPropertyBatch::FLinkerPropertyBatch(const FLinkerSave& InLinkerSave)
: LinkerSave(&InLinkerSave)
{
}

FLinkerPropertyBatch::FLinkerPropertyBatch(FLinkerLoad& InLinkerLoad)
: LinkerLoad(&InLinkerLoad)
{
}

FSoleMemberSpec FLinkerPropertyBatch::Spec(FName*, FDeclId Id)
{
	return {Id, GUE.Members.Id, Specify<uint64>()};
}

void FLinkerPropertyBatch::Save(FMemberBuilder& Out, FName In, const FSaveContext&)
{
	// see FLinkerSave::MapName
	int32 Index = LinkerSave->NameIndices.FindRef(In.GetDisplayIndex(), INDEX_NONE);
	int32 Number = In.GetNumber();
	uint64 Id;
	if (Index == INDEX_NONE)
	{
		UE_LOGFMT(LogPlainPropsUObject, Warning, "FName '{Name}' has not been harvested during save.", In);
		Id = 6666666; // temp: make these names easy to identify when looking at text output
	}
	else
	{
		Id = ((uint64(Number) << 32) | Index);
	}
	Out.Add(GUE.Members.Id, Id);
}

void FLinkerPropertyBatch::Load(FName& Out, FStructLoadView In)
{
	uint64 Id;
	LoadSole<uint64>(&Id, In);
	if (Id != 6666666) // todo: 6666666 is prototype code
	{
		int32 Index = Id & 0xFFFFFFFF;
		int32 Number = Id >> 32;
		FNameEntryId Entry = LinkerLoad->NameMap[Index];
		FName Name = FName::CreateFromDisplayId(Entry, Number);
		Out = Name;
	}
	else
	{
		Out = FName();
	}
}

FSoleMemberSpec FLinkerPropertyBatch::Spec(FText*, FDeclId Id)
{
	return {Id, GUE.Members.Id, Specify<int32>()};
}

void FLinkerPropertyBatch::Save(FMemberBuilder& Out, const FText& In, const FSaveContext&)
{
	Out.Add(GUE.Members.Id, Texts.Num());
	Texts.Add(In);
}

void FLinkerPropertyBatch::Load(FText& Out, FStructLoadView In) const
{
	//
	// TODO: custom binds for FText are required. after which this if-guard should be removed.
	//
	if (uint32 Index = LoadSole<int32>(In); Index < uint32(Texts.Num()))
	{
		Out = Texts[Index];
	}
}

FSoleMemberSpec FLinkerPropertyBatch::Spec(FObjectHandle*, FDeclId Id)
{
	return {Id, GUE.Members.Id, Specify<int32>()};
}

void FLinkerPropertyBatch::Save(FMemberBuilder& Out, const FObjectHandle& In, const FSaveContext&)
{
	// see FLinkerSave::MapObject
	UObject* Object = FObjectPtr(In).Get();
	FPackageIndex Index = LinkerSave->ObjectIndicesMap.FindRef(Object);
	int32 Idx = *reinterpret_cast<int32*>(&Index);
	if (Object && Index.IsNull())
	{
		if (!::UE::Private::Serialization::IsUnsaveable(*LinkerSave, Object))
		{
			UE_LOGFMT(LogPlainPropsUObject, Warning, "UObject '{Object}' reference has not been harvested during save.", Object->GetFullName());
			Idx = 9999999; // temp: make these objects easy to identify when looking at text output
		}
	}
	Out.Add(GUE.Members.Id, Idx);
}

void FLinkerPropertyBatch::Load(FObjectHandle& Out, FStructLoadView In)
{
	int32 Idx;
	LoadSole<int32>(&Idx, In);
	Idx = (Idx == 9999999) ? 0 : Idx; // todo: 9999999 is prototype code
	FPackageIndex& PackageIdx = *reinterpret_cast<FPackageIndex*>(&Idx);
	if (PackageIdx.IsImport())
	{
		UObject* Object = LinkerLoad->ImportMap[PackageIdx.ToImport()].XObject;
		Object = Object ? Object : ::UE::Private::Serialization::ResolveResource(*LinkerLoad, PackageIdx);
		Out = ::UE::CoreUObject::Private::MakeObjectHandle(Object);
	}
	else if (PackageIdx.IsExport())
	{
		UObject* Object = LinkerLoad->ExportMap[PackageIdx.ToExport()].Object;
		Object = Object ? Object : ::UE::Private::Serialization::ResolveResource(*LinkerLoad, PackageIdx);
		Out = ::UE::CoreUObject::Private::MakeObjectHandle(Object);
	}
	else
	{
		check(PackageIdx.IsNull());
		Out = FObjectHandle();
	}
}

FSoleMemberSpec FLinkerPropertyBatch::Spec(FWeakObjectPtr*, FDeclId Id)
{
	return {Id, GUE.Members.Id, Specify<int32>()};
}

void FLinkerPropertyBatch::Save(FMemberBuilder& Out, const FWeakObjectPtr& In, const FSaveContext& Ctx)
{
	UObject* Object = In.Get(true);
	Save(Out, ::UE::CoreUObject::Private::MakeObjectHandle(Object), Ctx);
}

void FLinkerPropertyBatch::Load(FWeakObjectPtr& Out, FStructLoadView In)
{
	FObjectHandle Handle;
	Load(Handle, In);
	Out = ::UE::CoreUObject::Private::ResolveObjectHandle(Handle);
}

FSoleMemberSpec FLinkerPropertyBatch::Spec(FSoftObjectPath*, FDeclId Id)
{
	return {Id, GUE.Members.Id, Specify<int32>()};
}

void FLinkerPropertyBatch::Save(FMemberBuilder& Out, const FSoftObjectPath& In, const FSaveContext& Ctx)
{
	// see FLinkerSave::MapSoftObjectPath
	int32 Idx = LinkerSave->SoftObjectPathIndices.FindRef(In, INDEX_NONE);
	if (Idx == INDEX_NONE)
	{
		UE_LOGFMT(LogPlainPropsUObject, Warning, "SoftObjectPath {Path} is not mapped.", In);
	}
	Out.Add(GUE.Members.Id, Idx);
}

void FLinkerPropertyBatch::Load(FSoftObjectPath& Out, FStructLoadView In)
{
	int32 Idx;
	LoadSole<int32>(&Idx, In);
	if (Idx != INDEX_NONE)
	{
		check(Idx < LinkerLoad->SoftObjectPathList.Num());
		Out = LinkerLoad->SoftObjectPathList[Idx];
	}
	else
	{
		Out.Reset();
	}
}

FSoleMemberSpec FLinkerPropertyBatch::Spec(FSoftObjectPtr*, FDeclId Id)
{
	return Spec((FSoftObjectPath*)nullptr, Id);
}

void FLinkerPropertyBatch::Save(FMemberBuilder& Out, const FSoftObjectPtr& In, const FSaveContext& Ctx)
{
	return Save(Out, In.ToSoftObjectPath(), Ctx);
}

void FLinkerPropertyBatch::Load(FSoftObjectPtr& Out, FStructLoadView In)
{
	FSoftObjectPath Temp;
	Load(Temp, In);
	Out = Temp;
}

FSoleMemberSpec FLinkerPropertyBatch::Spec(FLazyObjectPtr*, FDeclId Id)
{
	return {Id, GUE.Members.Id, FMemberSpec(GUE.Structs.Guid)};
}

void FLinkerPropertyBatch::Save(FMemberBuilder& Out, const FLazyObjectPtr& In, const FSaveContext& Ctx)
{
	FBuiltStruct* Guid = SaveStruct(&In.GetUniqueID(), GUE.Structs.Guid, Ctx);
	Out.AddStruct(GUE.Members.Id, GUE.Structs.Guid, Guid);
}

void FLinkerPropertyBatch::Load(FLazyObjectPtr& Out, FStructLoadView In)
{
	Out.ResetWeakPtr();
	LoadSoleStruct(&Out.GetUniqueID(), In);
}

TArray<FText>& FLinkerPropertyBatch::GrabTexts()
{
	return Texts;
}

void FLinkerPropertyBatch::GiveTexts(TArray<FText>&& InTexts)
{
	Texts = MoveTemp(InTexts);
}

} // namespace PlainProps::UE
