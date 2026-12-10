// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigMapperAssetAccess.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetScriptingUtils.h"
#include "IAssetTools.h"
#include "Misc/NamePermissionList.h"
#include "Misc/PackageName.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"

namespace UE::RigMapper::AssetAccess
{
	namespace Private
	{
		enum class EAccess : uint8
		{
			Allowed,
			/** IAssetTools::IsObjectPathAllowed refuses the path. */
			PathNotAllowed,
			/** The asset or its folder is hidden from the user (class and folder permission lists). */
			NotVisible,
			/** The asset can be seen but not edited (writable folder permission list, or a cooked package). */
			ReadOnly,
		};

		static bool IsTransientPackage(FStringView InPackageName)
		{
			return InPackageName == FNameBuilder(GetTransientPackage()->GetFName()).ToView();
		}

		static bool IsTempPackage(FStringView InPackageName)
		{
			return InPackageName.StartsWith(TEXTVIEW("/Temp/"));
		}

		static bool IsClassVisible(const FString& InClassPath)
		{
			return IAssetTools::Get().GetAssetClassPathPermissionList(EAssetClassAction::ViewAsset)->PassesFilter(FStringView(InClassPath));
		}

		/** OutReason is what a delegate gave as its reason, and is always passed: a delegate may assume it has somewhere to write it. */
		static EAccess GetAssetAccess(const FAssetData& InAsset, bool bRequireWritable, FText& OutReason)
		{
			const FNameBuilder PackageName(InAsset.PackageName);
			if (IsTransientPackage(PackageName.ToView()))
			{
				return EAccess::Allowed;
			}
			const IAssetTools& AssetTools = IAssetTools::Get();
			if (!AssetTools.IsObjectPathAllowed(InAsset.GetObjectPathString(), &OutReason))
			{
				return EAccess::PathNotAllowed;
			}
			if (IsTempPackage(PackageName.ToView()))
			{
				return IsClassVisible(InAsset.AssetClassPath.ToString()) ? EAccess::Allowed : EAccess::NotVisible;
			}
			if (!AssetTools.IsAssetVisible(InAsset))
			{
				return EAccess::NotVisible;
			}
			if (bRequireWritable && AssetTools.IsAssetReadOnly(InAsset))
			{
				return EAccess::ReadOnly;
			}
			return EAccess::Allowed;
		}

		/**
		 * The asset at InAssetPath without loading it: its asset registry entry, or the asset in memory when the registry
		 * does not list it (one created this session). Invalid if there is neither.
		 */
		static FAssetData FindAssetData(const FSoftObjectPath& InAssetPath)
		{
			FAssetData AssetData = IAssetRegistry::GetChecked().GetAssetByObjectPath(InAssetPath);
			if (!AssetData.IsValid())
			{
				if (const UObject* Asset = AssetScriptingUtils::GetOwningAsset(InAssetPath.ResolveObject()))
				{
					// Visibility and writability only consult the class and package path, so registry tags are not needed.
					AssetData = FAssetData(Asset, FAssetData::ECreationFlags::SkipAssetRegistryTagsGathering);
				}
			}
			return AssetData;
		}

		/** GetAssetAccess for an asset given by path, so that it is not loaded. InAssetPath has no sub-object path. */
		static EAccess GetPathAccess(const FSoftObjectPath& InAssetPath, bool bRequireWritable, FText& OutReason)
		{
			const FAssetData AssetData = FindAssetData(InAssetPath);
			if (AssetData.IsValid())
			{
				return GetAssetAccess(AssetData, bRequireWritable, OutReason);
			}

			// Neither in memory nor known to the registry (not scanned yet, or missing), so only the path can be checked.
			// A native class (/Script/...) is not an asset and has no folder.
			const FString PackageName = InAssetPath.GetLongPackageName();
			if (IsTransientPackage(PackageName) || FPackageName::IsScriptPackage(PackageName))
			{
				return EAccess::Allowed;
			}
			IAssetTools& AssetTools = IAssetTools::Get();
			if (!AssetTools.IsObjectPathAllowed(InAssetPath.ToString(), &OutReason))
			{
				return EAccess::PathNotAllowed;
			}
			if (IsTempPackage(PackageName))
			{
				return EAccess::Allowed;
			}
			const FString Folder = FPackageName::GetLongPackagePath(PackageName);
			if (!AssetTools.GetFolderPermissionList()->PassesStartsWithFilter(FStringView(Folder)))
			{
				return EAccess::NotVisible;
			}
			if (bRequireWritable && !AssetTools.AllPassWritableFolderFilter({ Folder }))
			{
				return EAccess::ReadOnly;
			}
			return EAccess::Allowed;
		}

		/**
		 * InAssetPath, and what a redirector at it leads to. That asset is the one loaded or referenced in the end, so a
		 * check of the redirector alone would let through an asset the user cannot see or reference.
		 */
		static TArray<FSoftObjectPath, TInlineAllocator<2>> GetPathAndRedirectedPath(const FSoftObjectPath& InAssetPath)
		{
			TArray<FSoftObjectPath, TInlineAllocator<2>> Paths;
			Paths.Add(InAssetPath);
			const FSoftObjectPath RedirectedPath = IAssetRegistry::GetChecked().GetRedirectedObjectPath(InAssetPath);
			if (RedirectedPath != InAssetPath)
			{
				Paths.Add(RedirectedPath);
			}
			return Paths;
		}

		/** The message for an access other than Allowed. */
		static FString DescribeRefusal(EAccess InAccess, const FString& InVirtualPath, const FText& InReason)
		{
			switch (InAccess)
			{
			case EAccess::PathNotAllowed:
				return InReason.IsEmpty()
					? FString::Printf(TEXT("'%s' is not an allowed asset path."), *InVirtualPath)
					: FString::Printf(TEXT("'%s' is not an allowed asset path: %s"), *InVirtualPath, *InReason.ToString());
			case EAccess::NotVisible:
				return FString::Printf(TEXT("'%s' is not available to the current user."), *InVirtualPath);
			case EAccess::ReadOnly:
				return FString::Printf(TEXT("'%s' is read-only for the current user."), *InVirtualPath);
			default:
				return FString::Printf(TEXT("Access to '%s' was refused."), *InVirtualPath);
			}
		}

		static bool CheckAsset(const UObject& InAsset, bool bRequireWritable, FString& OutError)
		{
			const FAssetData AssetData(&InAsset, FAssetData::ECreationFlags::SkipAssetRegistryTagsGathering);
			FText Reason;
			// Anything but Allowed is refused, so that a value added to the enum later is not let through.
			const EAccess Access = GetAssetAccess(AssetData, bRequireWritable, Reason);
			if (Access == EAccess::Allowed)
			{
				return true;
			}
			OutError = DescribeRefusal(Access, AssetScriptingUtils::ConvertToVirtualPath(InAsset), Reason);
			return false;
		}
	}

	bool CanReadAsset(const UObject& InAsset, FString& OutError)
	{
		return Private::CheckAsset(InAsset, /*bRequireWritable=*/false, OutError);
	}

	bool CanEditAsset(const UObject& InAsset, FString& OutError)
	{
		return Private::CheckAsset(InAsset, /*bRequireWritable=*/true, OutError);
	}

	bool CanCreateAsset(const FString& InObjectPath, const UClass& InClass, FString& OutError)
	{
		using namespace Private;

		IAssetTools& AssetTools = IAssetTools::Get();
		const FString PackageName = FPackageName::ObjectPathToPackageName(InObjectPath);
		const FString VirtualPath = AssetScriptingUtils::ConvertToVirtualPath(PackageName);

		FText Reason;
		if (!AssetTools.IsObjectPathAllowed(InObjectPath, &Reason))
		{
			OutError = DescribeRefusal(EAccess::PathNotAllowed, VirtualPath, Reason);
			return false;
		}

		// Both lists: an asset of a class the user may create but not see would be refused by every later edit and save.
		const FString ClassPath = InClass.GetClassPathName().ToString();
		if (!IsClassVisible(ClassPath)
			|| !AssetTools.GetAssetClassPathPermissionList(EAssetClassAction::CreateAsset)->PassesFilter(FStringView(ClassPath)))
		{
			OutError = FString::Printf(TEXT("%s assets cannot be created by the current user."), *InClass.GetName());
			return false;
		}

		if (IsTempPackage(PackageName))
		{
			return true;
		}

		// The folder the package is in, as for an asset that exists (IAssetTools::IsAssetReadOnly). The package name
		// itself would pass an allow list that names a folder of the same name, and the asset would then be read-only.
		const FString Folder = FPackageName::GetLongPackagePath(PackageName);
		if (!AssetTools.GetFolderPermissionList()->PassesStartsWithFilter(FStringView(Folder)))
		{
			OutError = DescribeRefusal(EAccess::NotVisible, VirtualPath, Reason);
			return false;
		}
		if (!AssetTools.AllPassWritableFolderFilter({ Folder }))
		{
			OutError = DescribeRefusal(EAccess::ReadOnly, VirtualPath, Reason);
			return false;
		}
		return true;
	}

	bool CanReferenceAsset(const UObject* InReferencingAsset, const FSoftObjectPath& InReferencedPath, FString& OutError)
	{
		using namespace Private;

		if (InReferencedPath.IsNull())
		{
			return true;
		}

		// Without the sub-object path: a sub-object is not in the registry, and counts as the asset it belongs to.
		for (const FSoftObjectPath& AssetPath : GetPathAndRedirectedPath(InReferencedPath.GetWithoutSubPath()))
		{
			const FString VirtualPath = AssetScriptingUtils::ConvertToVirtualPath(AssetPath.GetLongPackageName());

			FText Reason;
			const EAccess Access = GetPathAccess(AssetPath, /*bRequireWritable=*/false, Reason);
			if (Access != EAccess::Allowed)
			{
				OutError = DescribeRefusal(Access, VirtualPath, Reason);
				return false;
			}

			// An asset neither in memory nor known to the registry gives the filter nothing to judge, as in the editor's pickers.
			const FAssetData ReferencedAsset = FindAssetData(AssetPath);
			if (ReferencedAsset.IsValid() && !AssetScriptingUtils::PassesAssetReferenceFilter(InReferencingAsset, ReferencedAsset, &Reason))
			{
				OutError = Reason.IsEmpty()
					? FString::Printf(TEXT("'%s' cannot be referenced from this asset."), *VirtualPath)
					: FString::Printf(TEXT("'%s' cannot be referenced from this asset: %s"), *VirtualPath, *Reason.ToString());
				return false;
			}
		}
		return true;
	}

	bool IsAssetVisible(const FAssetData& InAsset)
	{
		FText UnusedReason;
		return Private::GetAssetAccess(InAsset, /*bRequireWritable=*/false, UnusedReason) == Private::EAccess::Allowed;
	}

	UObject* LoadVisibleAsset(const FSoftObjectPath& InPath, ELoadFlags InLoadFlags)
	{
		using namespace Private;

		if (InPath.IsNull())
		{
			return nullptr;
		}

		// Checked before loading: a load runs PostLoad and keeps the package resident.
		for (const FSoftObjectPath& AssetPath : GetPathAndRedirectedPath(InPath.GetWithoutSubPath()))
		{
			FText UnusedReason;
			if (GetPathAccess(AssetPath, /*bRequireWritable=*/false, UnusedReason) != EAccess::Allowed)
			{
				return nullptr;
			}
		}

		UObject* Loaded = InPath.TryLoad(nullptr, InLoadFlags);
		if (!Loaded)
		{
			return nullptr;
		}

		// Checked again on the object: the registry does not list every loadable object. A sub-object counts as
		// the asset it belongs to, and an object that belongs to none is in memory only.
		const UObject* OwningAsset = AssetScriptingUtils::GetOwningAsset(Loaded);
		FString UnusedError;
		return (!OwningAsset || CanReadAsset(*OwningAsset, UnusedError)) ? Loaded : nullptr;
	}
}
