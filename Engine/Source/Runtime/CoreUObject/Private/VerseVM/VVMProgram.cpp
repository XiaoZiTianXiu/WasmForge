// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_VERSE_VM || defined(__INTELLISENSE__)
#include "VerseVM/VVMProgram.h"
#include "VerseVM/Inline/VVMMarkStackVisitorInline.h"
#include "VerseVM/Inline/VVMPackageInline.h"
#include "VerseVM/VVMCppClassInfo.h"
#include "VerseVM/VVMFunction.h"
#include "VerseVM/VVMIntrinsics.h"
#include "VerseVM/VVMVerseClass.h"

namespace Verse
{

DEFINE_DERIVED_VCPPCLASSINFO(VProgram);
TGlobalTrivialEmergentTypePtr<&VProgram::StaticCppClassInfo> VProgram::GlobalTrivialEmergentType;

void VProgram::AddPackage(FAllocationContext Context, VUniqueString& Name, VPackage& Package)
{
	{
		// Lock while modifying PackageMap from the async loading thread
		FCellUniqueLock Lock(Mutex);
		PackageMap.AddValue(Context, Name, VValue(Package));
	}

	// Register tuple types used by the added package
	Package.ForEachUsedTupleType([Context, this](VTupleType* UsedTupleType) {
		AddTupleType(Context, UsedTupleType->GetMangledName(), *UsedTupleType);
	});

	// Register imports used by the added package
	Package.ForEachUsedImport([Context, this](VNamedType* TypeWithImport) {
		AddImport(Context, *TypeWithImport); // Will overwrite existing entry if exists
	});
}

void VProgram::RemovePackage(FAccessContext Context, FUtf8StringView VersePackageName)
{
	// Lock while modifying PackageMap/LoadingImportMap/ImportMap/ShapeMap from the main thread
	FCellUniqueLock Lock(Mutex);

	TOptional<VValue> RemovedValue = PackageMap.RemoveValue(Context, VersePackageName);
	if (RemovedValue)
	{
		VPackage& RemovedPackage = RemovedValue->StaticCast<VPackage>();
		RemovedPackage.ResetRedirects();

		// Note: The TupleTypeMap will weed out now unused tuple types during the next GC census
		// TODO(SOL-8667): The import and shape maps should be a weak maps so we don't have to iterate through every import and remove them.
		RemovedPackage.ForEachUsedImport([this](VNamedType* TypeWithImport) {
			UField* ImportedType = TypeWithImport->GetUETypeChecked<UField>();
			LoadingImportMap.Remove(FTopLevelAssetPath(ImportedType));
			ImportMap.Remove(ImportedType);
			ShapeMap.Remove(ImportedType);
		});
	}
}

void VProgram::AddTupleType(FAllocationContext Context, VUniqueString& MangledName, VTupleType& TupleType)
{
	// Lock while modifying TupleTypeMap from the main thread or async loading thread
	FCellUniqueLock Lock(Mutex);

	if (!TupleTypeMap)
	{
		TupleTypeMap.Set(Context, VWeakCellMap::New(Context));
	}

	TupleTypeMap->Add(Context, &MangledName, &TupleType);
}

VTupleType* VProgram::LookupTupleType(FAccessContext Context, VUniqueString& MangledName) const
{
	// Lock while reading TupleTypeMap from the main thread or async loading thread
	FCellUniqueLock Lock(Mutex);

	if (!TupleTypeMap)
	{
		return nullptr;
	}

	return static_cast<VTupleType*>(TupleTypeMap->Find(Context, &MangledName));
}

template <typename TVisitor>
void VProgram::VisitReferencesImpl(TVisitor& Visitor)
{
	// Lock while reading PackageMap/LoadingImportMap/ImportMap/ShapeMap from the GC thread
	FCellUniqueLock Lock(Mutex);

	Visitor.Visit(PackageMap, TEXT("PackageMap"));
	Visitor.Visit(TupleTypeMap, TEXT("TupleTypeMap"));
	for (TPair<FTopLevelAssetPath, VValue>& Entry : LoadingImportMap)
	{
		Visitor.Visit(Entry.Value, TEXT("LoadingImportMap"));
	}
	Visitor.Visit(ImportMap.begin(), ImportMap.end(), TEXT("ImportMap"));
	Visitor.Visit(ShapeMap.begin(), ShapeMap.end(), TEXT("ShapeMap"));
	Visitor.Visit(Intrinsics, TEXT("Intrinsics"));
	Visitor.Visit(UpdatePersistentWeakMapPlayer, TEXT("UpdatePersistentWeakMapPlayer"));
}

void VProgram::Reset(FAllocationContext Context)
{
	// Lock while reading and modifying PackageMap/TupleTypeMap/LoadingImportMap/ImportMap/ShapeMap from the main thread
	FCellUniqueLock Lock(Mutex);

	for (int32 Index = 0; Index < PackageMap.Num(); ++Index)
	{
		VPackage& VersePackage = GetPackage(Index);
		VersePackage.ResetUETypes();
	}
	PackageMap.Reset(Context);
	TupleTypeMap.Reset();
	LoadingImportMap.Empty();
	ImportMap.Empty();
	ShapeMap.Empty();
}

void VProgram::PrepareImport(FAllocationContext Context, FTopLevelAssetPath ImportPath, VNamedType& TypeWithImport)
{
	// Lock while modifying LoadingImportMap from the main thread
	FCellUniqueLock Lock(Mutex);
	LoadingImportMap.Add(ImportPath, TypeWithImport);
}

void VProgram::AddImport(FAllocationContext Context, VNamedType& TypeWithImport)
{
	UField* ImportedType = TypeWithImport.GetUETypeChecked<UField>();
	if (UStruct* Struct = Cast<UStruct>(ImportedType); Struct && !Cast<UVerseClass>(ImportedType))
	{
		VClass& Class = TypeWithImport.StaticCast<VClass>();
		VShape* StructShape = Class.CreateShapeForExistingUStruct(Context);

		// Lock while modifying ShapeMap from the main thread
		FCellUniqueLock Lock(Mutex);
		ShapeMap.Add(ImportedType, VValue(*StructShape));
	}

	// Lock while modifying ImportMap from the main thread
	FCellUniqueLock Lock(Mutex);
	LoadingImportMap.Remove(FTopLevelAssetPath(ImportedType));
	ImportMap.Add(ImportedType, TypeWithImport);
}

VNamedType* VProgram::LookupImport(FAllocationContext Context, UField* ImportedType) const
{
	// Lock while reading ImportMap/LoadingImportMap from the main thread or async loading thread
	FCellUniqueLock Lock(Mutex);

	if (const VValue* FoundImport = ImportMap.Find(ImportedType))
	{
		return &FoundImport->StaticCast<VNamedType>();
	}
	else if (const VValue* FoundLoadingImport = LoadingImportMap.Find(FTopLevelAssetPath(ImportedType)))
	{
		return &FoundLoadingImport->StaticCast<VNamedType>();
	}
	return nullptr;
}

VShape* VProgram::LookupShape(FAllocationContext Context, UField* ImportedType) const
{
	// Lock while reading ShapeMap from the main thread
	FCellUniqueLock Lock(Mutex);

	const VValue* FoundShape = ShapeMap.Find(ImportedType);
	if (!FoundShape)
	{
		return nullptr;
	}

	return &FoundShape->StaticCast<VShape>();
}

VPackage* VProgram::LookupPackage(FAllocationContext Context, UPackage* Package)
{
	// Lock while reading PackageMap from the main thread
	FCellUniqueLock Lock(Mutex);

	for (int32 Index = 0; Index < PackageMap.Num(); ++Index)
	{
		VPackage& VersePackage = GetPackage(Index);
		if (VersePackage.GetUPackage() == Package)
		{
			return &VersePackage;
		}
	}
	return nullptr;
}

} // namespace Verse
#endif // WITH_VERSE_VM || defined(__INTELLISENSE__)
