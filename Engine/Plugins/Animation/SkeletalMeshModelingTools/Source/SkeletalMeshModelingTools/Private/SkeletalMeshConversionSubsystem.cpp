// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SkeletalMeshConversionSubsystem.h"

#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetData.h"
#include "AssetScriptingUtils.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "IAssetTools.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "ReferenceSkeleton.h"
#include "UObject/Package.h"
#include "UObject/Stack.h"
#include "UObject/StrongObjectPtr.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SkeletalMeshConversionSubsystem)

DEFINE_LOG_CATEGORY_STATIC(LogSkeletalMeshConversionSubsystem, Log, All)

namespace UE::SkeletalMeshConversion::Private
{
	namespace ErrorCode
	{
		static const TCHAR* InvalidArgument = TEXT("InvalidArgument");
		static const TCHAR* NotFound = TEXT("NotFound");
		static const TCHAR* ReadOnly = TEXT("ReadOnly");
		static const TCHAR* OperationFailed = TEXT("OperationFailed");
	}

	constexpr int32 MaxNamesInErrorMessage = 40;

	void RaiseError(const TCHAR* Code, const TCHAR* Argument, const FString& Message)
	{
		const FString FullMessage = FString::Printf(TEXT("[%s:%s] %s"), Code, Argument, *Message);
		if (FFrame::GetThreadLocalTopStackFrame())
		{
			UKismetSystemLibrary::RaiseScriptError(FullMessage);
		}
		else
		{
			// RaiseScriptError is silent without a script frame, which is the case when called from C++
			UE_LOGF(LogSkeletalMeshConversionSubsystem, Error, "%ls", *FullMessage);
		}
	}

	/** Checks that the user could see, and edit if bForWrite, the asset in the content browser. */
	bool ValidateAsset(const UObject& Object, const TCHAR* ArgumentName, bool bForWrite)
	{
		// Transient objects have no folder, so the permission lists do not apply to them
		const UObject* Asset = AssetScriptingUtils::GetOwningAsset(&Object);
		if (!Asset)
		{
			return true;
		}
		switch (AssetScriptingUtils::GetAssetAccess(*Asset, bForWrite))
		{
		case AssetScriptingUtils::EAssetAccess::PathNotAllowed:
		case AssetScriptingUtils::EAssetAccess::NotVisible:
			RaiseError(ErrorCode::NotFound, ArgumentName, FString::Printf(TEXT("Asset '%s' is not accessible."), *AssetScriptingUtils::ConvertToVirtualPath(*Asset)));
			return false;
		case AssetScriptingUtils::EAssetAccess::ReadOnly:
			RaiseError(ErrorCode::ReadOnly, ArgumentName, FString::Printf(TEXT("Asset '%s' is read-only."), *AssetScriptingUtils::ConvertToVirtualPath(*Asset)));
			return false;
		default:
			return true;
		}
	}

	/** Loads an asset a user gave the path of, if the user can see it. Raises and returns null otherwise. */
	template<typename ObjectType>
	ObjectType* LoadAsset(const FString& Path, const TCHAR* ArgumentName)
	{
		AssetScriptingUtils::EAssetAccess Access;
		ObjectType* Object = AssetScriptingUtils::LoadAccessibleObject<ObjectType>(Path, &Access);
		if (!Object)
		{
			RaiseError(ErrorCode::NotFound, ArgumentName, Access == AssetScriptingUtils::EAssetAccess::Allowed
				? FString::Printf(TEXT("No %s at '%s'."), *ObjectType::StaticClass()->GetName(), *Path)
				: FString::Printf(TEXT("Asset '%s' is not accessible."), *Path));
		}
		return Object;
	}

	/** Checks that a new asset can be created in the package: a valid path, in a folder the user can write to. */
	bool ValidateNewAssetPackage(const FString& PackageName)
	{
		FString ResolvedPackageName;
		FText Reason;
		const FString VirtualPath = AssetScriptingUtils::ConvertToVirtualPath(PackageName);
		const FString Folder = AssetScriptingUtils::ConvertToVirtualPath(FPackageName::GetLongPackagePath(PackageName));
		switch (AssetScriptingUtils::ResolveNewAssetPath(PackageName, ResolvedPackageName, &Reason))
		{
		case AssetScriptingUtils::ENewAssetPath::Invalid:
			RaiseError(ErrorCode::InvalidArgument, TEXT("Options"), FString::Printf(TEXT("Invalid asset path '%s': %s"), *VirtualPath, *Reason.ToString()));
			return false;
		case AssetScriptingUtils::ENewAssetPath::ReadOnly:
			RaiseError(ErrorCode::ReadOnly, TEXT("DestinationPath"), FString::Printf(TEXT("Folder '%s' is read-only."), *Folder));
			return false;
		case AssetScriptingUtils::ENewAssetPath::NotVisible:
			RaiseError(ErrorCode::NotFound, TEXT("DestinationPath"), FString::Printf(TEXT("Folder '%s' is not accessible."), *Folder));
			return false;
		case AssetScriptingUtils::ENewAssetPath::PathNotAllowed:
			RaiseError(ErrorCode::InvalidArgument, TEXT("DestinationPath"), FString::Printf(TEXT("Asset path '%s' is not allowed in this editor."), *VirtualPath));
			return false;
		case AssetScriptingUtils::ENewAssetPath::AlreadyExists:
			// The names are made unique, so this only happens if an asset appears in between
			RaiseError(ErrorCode::OperationFailed, TEXT("DestinationPath"), FString::Printf(TEXT("An asset already exists at '%s'."), *VirtualPath));
			return false;
		default:
			return true;
		}
	}

	/** The asset data of an asset about to be created in the package. */
	FAssetData MakeNewAssetData(const FString& PackageName, const UClass& Class)
	{
		return FAssetData(FName(*PackageName), FName(*FPackageName::GetLongPackagePath(PackageName)), FName(*FPackageName::GetShortName(PackageName)), Class.GetClassPathName());
	}

	/** Checks that an asset may reference another, as the editor's asset pickers do. Either can be an asset about to be created. */
	bool ValidateReference(const FAssetData& ReferencingAsset, const FAssetData& ReferencedAsset, const TCHAR* ArgumentName)
	{
		if (!GEditor)
		{
			return true;
		}
		FAssetReferenceFilterContext FilterContext;
		FilterContext.AddReferencingAsset(ReferencingAsset);
		const TSharedPtr<IAssetReferenceFilter> Filter = GEditor->MakeAssetReferenceFilter(FilterContext);
		FText FailureReason;
		if (Filter && !Filter->PassesFilter(ReferencedAsset, &FailureReason))
		{
			RaiseError(ErrorCode::InvalidArgument, ArgumentName, FString::Printf(TEXT("'%s' cannot reference '%s': %s"),
				*AssetScriptingUtils::ConvertToVirtualPath(ReferencingAsset.GetObjectPathString()),
				*AssetScriptingUtils::ConvertToVirtualPath(ReferencedAsset.GetObjectPathString()), *FailureReason.ToString()));
			return false;
		}
		return true;
	}

	/** ValidateReference for an existing object, which transient objects pass. */
	bool ValidateReference(const FAssetData& ReferencingAsset, const UObject& Referenced, const TCHAR* ArgumentName)
	{
		return !AssetScriptingUtils::GetOwningAsset(&Referenced) || ValidateReference(ReferencingAsset, FAssetData(&Referenced), ArgumentName);
	}

	/** Checks that the project allows creating assets of the class, as the content browser's asset creation menus do. */
	bool ValidateNewAssetClass(const UClass& Class, const TCHAR* ArgumentName)
	{
		if (!IAssetTools::Get().IsAssetClassSupported(&Class))
		{
			RaiseError(ErrorCode::InvalidArgument, ArgumentName, FString::Printf(TEXT("Creating %s assets is not allowed in this editor."), *Class.GetName()));
			return false;
		}
		return true;
	}

	/** Whether merging the bones of the reference skeleton into the skeleton would leave it as it is: it has all of them, with the same parents. */
	bool HasMatchingBones(const FReferenceSkeleton& SkeletonRefSkeleton, const FReferenceSkeleton& RefSkeleton)
	{
		for (int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetRawBoneNum(); ++BoneIndex)
		{
			const FName BoneName = RefSkeleton.GetBoneName(BoneIndex);
			const int32 SkeletonBoneIndex = SkeletonRefSkeleton.FindRawBoneIndex(BoneName);
			if (SkeletonBoneIndex == INDEX_NONE || !SkeletonRefSkeleton.GetBoneName(SkeletonBoneIndex).IsEqual(BoneName, ENameCase::CaseSensitive))
			{
				return false;
			}
			const int32 ParentIndex = RefSkeleton.GetRawParentIndex(BoneIndex);
			const int32 SkeletonParentIndex = SkeletonRefSkeleton.GetRawParentIndex(SkeletonBoneIndex);
			const FName ParentName = ParentIndex != INDEX_NONE ? RefSkeleton.GetBoneName(ParentIndex) : NAME_None;
			const FName SkeletonParentName = SkeletonParentIndex != INDEX_NONE ? SkeletonRefSkeleton.GetBoneName(SkeletonParentIndex) : NAME_None;
			if (ParentName != SkeletonParentName)
			{
				return false;
			}
		}
		return true;
	}

	FString JoinBoneNames(const FReferenceSkeleton& RefSkeleton)
	{
		TArray<FString> Names;
		const int32 NumListed = FMath::Min(RefSkeleton.GetRawBoneNum(), MaxNamesInErrorMessage);
		for (int32 BoneIndex = 0; BoneIndex < NumListed; ++BoneIndex)
		{
			Names.Add(RefSkeleton.GetBoneName(BoneIndex).ToString());
		}
		const int32 NumOmitted = RefSkeleton.GetRawBoneNum() - NumListed;
		return FString::Join(Names, TEXT(", ")) + (NumOmitted > 0 ? FString::Printf(TEXT(", ... (%d more)"), NumOmitted) : FString());
	}

	FString GetObjectPath(const UObject& Object)
	{
		return AssetScriptingUtils::ConvertToVirtualPath(Object.GetPathName());
	}
}

void USkeletalMeshConversionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ToolsetRegistration = MakeUnique<UE::Toolset::FToolsetRegistration>(StaticClass());
}

void USkeletalMeshConversionSubsystem::Deinitialize()
{
	ToolsetRegistration.Reset();
	Super::Deinitialize();
}

UObject* USkeletalMeshConversionSubsystem::ResolveToolDispatchTarget() const
{
	return GEditor ? GEditor->GetEditorSubsystem<USkeletalMeshConversionSubsystem>() : nullptr;
}

FSkeletalMeshConversionResult USkeletalMeshConversionSubsystem::ConvertStaticMeshToSkeletalMesh(UStaticMesh* StaticMesh, const FSkeletalMeshConversionOptions& Options)
{
	using namespace UE::SkeletalMeshConversion::Private;
	constexpr bool bForRead = false;
	constexpr bool bForWrite = true;
	if (!StaticMesh)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("StaticMesh"), TEXT("StaticMesh is null."));
		return {};
	}
	// The new assets are named after the package of the static mesh
	if (!StaticMesh->IsAsset())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("StaticMesh"), FString::Printf(TEXT("'%s' is not an asset."), *StaticMesh->GetPathName()));
		return {};
	}
	if (!ValidateAsset(*StaticMesh, TEXT("StaticMesh"), bForRead))
	{
		return {};
	}
	constexpr int32 FirstLODIndex = 0;
	if (StaticMesh->GetNumSourceModels() == 0 || !StaticMesh->IsMeshDescriptionValid(FirstLODIndex))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("StaticMesh"), TEXT("The static mesh has no source geometry to convert."));
		return {};
	}

	TStrongObjectPtr<UStaticMeshToSkeletalMeshConvertOptions> ConvertOptions(NewObject<UStaticMeshToSkeletalMeshConvertOptions>(GetTransientPackage(), NAME_None, RF_Transient));
	FString& DestinationPath = ConvertOptions->DestinationPath.Path;
	DestinationPath = FPackageName::GetLongPackagePath(StaticMesh->GetPackage()->GetName());
	if (!Options.DestinationPath.IsEmpty())
	{
		const bool bConverted = AssetScriptingUtils::TryConvertToInternalPath(Options.DestinationPath, DestinationPath);
		DestinationPath.RemoveFromEnd(TEXT("/"));
		if (!bConverted || !FPackageName::IsValidLongPackageName(DestinationPath))
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("DestinationPath"), FString::Printf(TEXT("Invalid folder '%s'."), *Options.DestinationPath));
			return {};
		}
	}
	const TPair<const TCHAR*, const FString*> NameParts[] = {
		{ TEXT("SkeletalMeshPrefixToAdd"), &Options.SkeletalMeshPrefixToAdd },
		{ TEXT("SkeletalMeshSuffixToAdd"), &Options.SkeletalMeshSuffixToAdd },
		{ TEXT("SkeletonPrefixToAdd"), &Options.SkeletonPrefixToAdd },
		{ TEXT("SkeletonSuffixToAdd"), &Options.SkeletonSuffixToAdd },
	};
	for (const TPair<const TCHAR*, const FString*>& NamePart : NameParts)
	{
		FText FailureReason;
		if (!IsValidConvertedAssetNamePart(*NamePart.Value, NamePart.Key, &FailureReason))
		{
			RaiseError(ErrorCode::InvalidArgument, NamePart.Key, FailureReason.ToString());
			return {};
		}
	}

	// The options object starts from the dialog's last settings, so every setting is replaced
	ConvertOptions->SkeletonImportOption = Options.SkeletonImportOption;
	ConvertOptions->RootBonePlacement = Options.RootBonePlacement;
	ConvertOptions->Skeleton.Reset();
	ConvertOptions->SkeletalMesh.Reset();
	ConvertOptions->BindingBoneName.Reset();
	ConvertOptions->PrefixToRemove = Options.PrefixToRemove;
	ConvertOptions->SkeletalMeshPrefixToAdd = Options.SkeletalMeshPrefixToAdd;
	ConvertOptions->SkeletalMeshSuffixToAdd = Options.SkeletalMeshSuffixToAdd;
	ConvertOptions->SkeletonPrefixToAdd = Options.SkeletonPrefixToAdd;
	ConvertOptions->SkeletonSuffixToAdd = Options.SkeletonSuffixToAdd;

	USkeleton* ExistingSkeleton = nullptr;
	const FReferenceSkeleton* ExistingRefSkeleton = nullptr;
	bool bSetsPreviewMesh = false;
	const TCHAR* ExistingArgumentName = TEXT("Skeleton");
	switch (Options.SkeletonImportOption)
	{
	case EReferenceSkeletonImportOption::UseExistingSkeleton:
		ExistingSkeleton = LoadAsset<USkeleton>(Options.Skeleton, ExistingArgumentName);
		if (!ExistingSkeleton)
		{
			return {};
		}
		ExistingRefSkeleton = &ExistingSkeleton->GetReferenceSkeleton();
		ConvertOptions->Skeleton = FSoftObjectPath(ExistingSkeleton);
		break;
	case EReferenceSkeletonImportOption::UseExistingSkeletalMesh:
		{
			ExistingArgumentName = TEXT("SkeletalMesh");
			USkeletalMesh* ExistingMesh = LoadAsset<USkeletalMesh>(Options.SkeletalMesh, ExistingArgumentName);
			if (!ExistingMesh)
			{
				return {};
			}
			ExistingSkeleton = ExistingMesh->GetSkeleton();
			if (!ExistingSkeleton)
			{
				RaiseError(ErrorCode::InvalidArgument, ExistingArgumentName, FString::Printf(TEXT("'%s' has no skeleton."), *GetObjectPath(*ExistingMesh)));
				return {};
			}
			ExistingRefSkeleton = &ExistingMesh->GetRefSkeleton();
			ConvertOptions->SkeletalMesh = FSoftObjectPath(ExistingMesh);
		}
		break;
	default:
		break;
	}

	if (ExistingSkeleton && ExistingRefSkeleton)
	{
		if (ExistingRefSkeleton->GetRawBoneNum() == 0)
		{
			RaiseError(ErrorCode::InvalidArgument, ExistingArgumentName, TEXT("The skeleton has no bones."));
			return {};
		}
		if (!Options.BindingBoneName.IsEmpty())
		{
			const FName BoneName(*Options.BindingBoneName);
			if (ExistingRefSkeleton->FindRawBoneIndex(BoneName) == INDEX_NONE)
			{
				RaiseError(ErrorCode::NotFound, TEXT("BindingBoneName"), FString::Printf(TEXT("No bone '%s'. Bones: %s."), *Options.BindingBoneName, *JoinBoneNames(*ExistingRefSkeleton)));
				return {};
			}
			ConvertOptions->BindingBoneName.BoneName = BoneName;
		}
		// The conversion edits the skeleton when the new mesh becomes its preview mesh, replacing none or one of another
		// skeleton, and when it merges in bones of the mesh the skeleton does not have. The const accessor leaves the
		// preview mesh as it is.
		const USkeletalMesh* PreviewMesh = static_cast<const USkeleton*>(ExistingSkeleton)->GetPreviewMesh();
		bSetsPreviewMesh = !PreviewMesh || !ExistingSkeleton->IsCompatibleForEditor(PreviewMesh->GetSkeleton());
		const bool bEditsSkeleton = bSetsPreviewMesh || !HasMatchingBones(ExistingSkeleton->GetReferenceSkeleton(), *ExistingRefSkeleton);
		if (!ValidateAsset(*ExistingSkeleton, ExistingArgumentName, bEditsSkeleton ? bForWrite : bForRead))
		{
			return {};
		}
	}

	FString SkeletonPackageName;
	FString SkeletalMeshPackageName;
	GetConvertedAssetPackageNames(ConvertOptions.Get(), StaticMesh, SkeletonPackageName, SkeletalMeshPackageName);
	// The checks below would miss the package the conversion numbers the skeletal mesh into
	if (SkeletalMeshPackageName == SkeletonPackageName)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Options"), FString::Printf(TEXT("The skeleton and the skeletal mesh would both be named '%s'. Give them different prefixes or suffixes."),
			*FPackageName::GetShortName(SkeletalMeshPackageName)));
		return {};
	}
	if (!ValidateNewAssetClass(*USkeletalMesh::StaticClass(), TEXT("StaticMesh"))
		|| (!SkeletonPackageName.IsEmpty() && !ValidateNewAssetClass(*USkeleton::StaticClass(), TEXT("SkeletonImportOption"))))
	{
		return {};
	}
	if (!ValidateNewAssetPackage(SkeletalMeshPackageName) || (!SkeletonPackageName.IsEmpty() && !ValidateNewAssetPackage(SkeletonPackageName)))
	{
		return {};
	}
	// Checked before any asset is created, so that a refused reference creates nothing
	const FAssetData NewMeshData = MakeNewAssetData(SkeletalMeshPackageName, *USkeletalMesh::StaticClass());
	if (ExistingSkeleton && !ValidateReference(NewMeshData, *ExistingSkeleton, ExistingArgumentName))
	{
		return {};
	}
	if (bSetsPreviewMesh && AssetScriptingUtils::GetOwningAsset(ExistingSkeleton) && !ValidateReference(FAssetData(ExistingSkeleton), NewMeshData, ExistingArgumentName))
	{
		return {};
	}
	for (const FStaticMaterial& Material : StaticMesh->GetStaticMaterials())
	{
		if (Material.MaterialInterface && !ValidateReference(NewMeshData, *Material.MaterialInterface, TEXT("StaticMesh")))
		{
			return {};
		}
	}

	TArray<UObject*> ObjectsAdded;
	const USkeletalMesh* NewMesh = nullptr;
	if (ConvertSingleMeshToSkeletalMesh(ConvertOptions.Get(), StaticMesh, ObjectsAdded))
	{
		for (const UObject* Object : ObjectsAdded)
		{
			if (const USkeletalMesh* AddedMesh = Cast<USkeletalMesh>(Object))
			{
				NewMesh = AddedMesh;
				break;
			}
		}
	}
	if (!NewMesh || !NewMesh->GetSkeleton())
	{
		DeleteConvertedAssets(ObjectsAdded);
		RaiseError(ErrorCode::OperationFailed, TEXT("StaticMesh"), FString::Printf(TEXT("Could not convert '%s'."), *GetObjectPath(*StaticMesh)));
		return {};
	}

	FSkeletalMeshConversionResult Result;
	Result.SkeletalMesh = GetObjectPath(*NewMesh);
	Result.Skeleton = GetObjectPath(*NewMesh->GetSkeleton());
	return Result;
}
