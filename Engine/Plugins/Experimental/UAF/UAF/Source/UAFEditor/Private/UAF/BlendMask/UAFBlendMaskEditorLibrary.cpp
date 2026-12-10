// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/BlendMask/UAFBlendMaskEditorLibrary.h"

#include "Animation/Skeleton.h"
#include "AssetToolsModule.h"
#include "BlendMaskFactory.h"
#include "EditorScriptingHelpers.h"
#include "HierarchyTable.h"
#include "IAssetTools.h"
#include "MaskProfile/HierarchyTableTypeMask.h"
#include "Misc/PackageName.h"
#include "ScopedTransaction.h"
#include "SkeletonHierarchyTableType.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/BlendMask/UAFSkeletonBlendMask.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFBlendMaskEditorLibrary)

#define LOCTEXT_NAMESPACE "UAFBlendMaskEditorLibrary"

DEFINE_LOG_CATEGORY_STATIC(LogUAFBlendMaskEditorScripting, Log, All);

// Every function validates everything it can before opening a transaction or modifying anything, so that a failed call has no side effects.

namespace UE::UAF::BlendMaskEditor::ScriptingPrivate
{
	void Warn(const UObject* Asset, const TCHAR* Function, const FString& Message)
	{
		UE_LOGF(LogUAFBlendMaskEditorScripting, Warning, "%ls(%ls): %ls", Function, Asset ? *Asset->GetPathName() : TEXT("None"), *Message);
	}

	// Records the table and the mask's runtime weights for undo.
	// Rebuilds the runtime weights from the table on destruction, as saving the mask does.
	class FWeightEditScope
	{
	public:
		FWeightEditScope(UUAFSkeletonBlendMask* InBlendMask, UHierarchyTable* InTable, const FText& Description)
			: Transaction(Description)
			, BlendMask(InBlendMask)
			, Table(InTable)
		{
			// The factory creates the table without RF_Transactional, so Modify() would record nothing for undo.
			Table->SetFlags(RF_Transactional);
			BlendMask->Modify();
			Table->Modify();
		}

		~FWeightEditScope()
		{
			Table->RegenerateEntriesGuid();
			BlendMask->UpdateCachedData();
		}

	private:
		FScopedTransaction Transaction;
		UUAFSkeletonBlendMask* BlendMask;
		UHierarchyTable* Table;
	};
}

using namespace UE::UAF::BlendMaskEditor::ScriptingPrivate;

UUAFSkeletonBlendMask* UUAFBlendMaskEditorLibrary::CreateSkeletonBlendMask(const FString& PackagePath, const FString& AssetName, USkeleton* Skeleton)
{
	static const TCHAR* Function = TEXT("CreateSkeletonBlendMask");

	if (!Skeleton)
	{
		Warn(nullptr, Function, TEXT("Skeleton is null"));
		return nullptr;
	}

	if (AssetName.IsEmpty())
	{
		Warn(nullptr, Function, TEXT("AssetName is empty"));
		return nullptr;
	}

	const FString PackageName = PackagePath / AssetName;
	FText Reason;
	if (!FPackageName::IsValidLongPackageName(PackageName, false, &Reason))
	{
		Warn(nullptr, Function, FString::Printf(TEXT("'%s' is not a valid package name: %s"), *PackageName, *Reason.ToString()));
		return nullptr;
	}

	const FString ObjectPath = PackageName + TEXT(".") + AssetName;
	FString FailureReason;
	if (!EditorScriptingHelpers::IsAValidPathForCreateNewAsset(ObjectPath, FailureReason))
	{
		Warn(nullptr, Function, FString::Printf(TEXT("Can't create '%s': %s"), *ObjectPath, *FailureReason));
		return nullptr;
	}

	// The asset registry doesn't list an asset that exists only in memory.
	if (FSoftObjectPath(ObjectPath).ResolveObject())
	{
		Warn(nullptr, Function, FString::Printf(TEXT("An asset named '%s' already exists"), *ObjectPath));
		return nullptr;
	}

	UUAFBlendMaskFactory* Factory = NewObject<UUAFBlendMaskFactory>(GetTransientPackage());
	if (!Factory->ConfigureForSkeleton(Skeleton))
	{
		Warn(nullptr, Function, TEXT("Couldn't find the skeleton hierarchy table handler"));
		return nullptr;
	}

	UObject* NewAsset = FAssetToolsModule::GetModule().Get().CreateAsset(AssetName, PackagePath, UUAFSkeletonBlendMask::StaticClass(), Factory, FName("UAFBlendMaskEditorLibrary"));
	UUAFSkeletonBlendMask* NewBlendMask = Cast<UUAFSkeletonBlendMask>(NewAsset);
	if (!NewBlendMask)
	{
		Warn(nullptr, Function, FString::Printf(TEXT("Failed to create '%s'"), *ObjectPath));
		return nullptr;
	}

	// The factory leaves the runtime weights empty until the first save.
	NewBlendMask->UpdateCachedData();
	return NewBlendMask;
}

int32 UUAFBlendMaskEditorLibrary::FindBoneIndex(const UUAFSkeletonBlendMask* BlendMask, FName BoneName, const TCHAR* Function)
{
	if (!BlendMask)
	{
		Warn(nullptr, Function, TEXT("BlendMask is null"));
		return INDEX_NONE;
	}

	const UHierarchyTable* Table = BlendMask->Table;
	if (!Table || !Table->IsTableType<FHierarchyTable_TableType_Skeleton>() || !Table->IsElementType<FHierarchyTable_ElementType_Mask>())
	{
		Warn(BlendMask, Function, TEXT("The blend mask has no skeleton weights table"));
		return INDEX_NONE;
	}

	// Rebuilding the runtime weights reads the skeleton, so a mask whose skeleton was deleted fails here instead of crashing later.
	if (!Table->GetTableMetadata<FHierarchyTable_TableType_Skeleton>().Skeleton)
	{
		Warn(BlendMask, Function, TEXT("The blend mask has no skeleton"));
		return INDEX_NONE;
	}

	const int32 Index = Table->GetTableEntryIndex(BoneName);
	const FHierarchyTableEntryData* Entry = Table->GetTableEntry(Index);
	if (!Entry || Entry->GetMetadata<FHierarchyTable_TablePayloadType_Skeleton>().EntryType != ESkeletonHierarchyTable_TablePayloadEntryType::Bone)
	{
		Warn(BlendMask, Function, FString::Printf(TEXT("'%s' is not a bone in the mask's skeleton"), *BoneName.ToString()));
		return INDEX_NONE;
	}

	return Index;
}

bool UUAFBlendMaskEditorLibrary::SetBoneWeight(UUAFSkeletonBlendMask* BlendMask, FName BoneName, float Weight)
{
	static const TCHAR* Function = TEXT("SetBoneWeight");

	const int32 Index = FindBoneIndex(BlendMask, BoneName, Function);
	if (Index == INDEX_NONE)
	{
		return false;
	}

	// The negated range test also rejects NaN.
	if (!(Weight >= 0.0f && Weight <= 1.0f))
	{
		Warn(BlendMask, Function, FString::Printf(TEXT("Weight %f for '%s' is outside [0, 1]"), Weight, *BoneName.ToString()));
		return false;
	}

	UHierarchyTable* Table = BlendMask->Table;
	FWeightEditScope EditScope(BlendMask, Table, LOCTEXT("SetBoneWeight", "Set Blend Mask Bone Weight"));
	FHierarchyTable_ElementType_Mask MaskValue;
	MaskValue.Value = Weight;
	Table->GetMutableTableEntry(Index)->Payload = FInstancedStruct::Make(MaskValue);
	return true;
}

bool UUAFBlendMaskEditorLibrary::ClearBoneWeight(UUAFSkeletonBlendMask* BlendMask, FName BoneName)
{
	static const TCHAR* Function = TEXT("ClearBoneWeight");

	const int32 Index = FindBoneIndex(BlendMask, BoneName, Function);
	if (Index == INDEX_NONE)
	{
		return false;
	}

	UHierarchyTable* Table = BlendMask->Table;
	FHierarchyTableEntryData* Entry = Table->GetMutableTableEntry(Index);
	if (!Entry->HasParent())
	{
		Warn(BlendMask, Function, FString::Printf(TEXT("'%s' is the root bone, which always has its own weight"), *BoneName.ToString()));
		return false;
	}

	if (Entry->IsOverridden())
	{
		FWeightEditScope EditScope(BlendMask, Table, LOCTEXT("ClearBoneWeight", "Clear Blend Mask Bone Weight"));
		Entry->Payload.Reset();
	}
	return true;
}

bool UUAFBlendMaskEditorLibrary::GetBoneWeight(const UUAFSkeletonBlendMask* BlendMask, FName BoneName, float& OutWeight)
{
	OutWeight = 0.0f;

	const int32 Index = FindBoneIndex(BlendMask, BoneName, TEXT("GetBoneWeight"));
	if (Index == INDEX_NONE)
	{
		return false;
	}

	OutWeight = BlendMask->Table->GetTableEntry(Index)->GetValue<FHierarchyTable_ElementType_Mask>()->Value;
	return true;
}

bool UUAFBlendMaskEditorLibrary::HasOwnBoneWeight(const UUAFSkeletonBlendMask* BlendMask, FName BoneName)
{
	const int32 Index = FindBoneIndex(BlendMask, BoneName, TEXT("HasOwnBoneWeight"));
	return Index != INDEX_NONE && BlendMask->Table->GetTableEntry(Index)->IsOverridden();
}

#undef LOCTEXT_NAMESPACE
