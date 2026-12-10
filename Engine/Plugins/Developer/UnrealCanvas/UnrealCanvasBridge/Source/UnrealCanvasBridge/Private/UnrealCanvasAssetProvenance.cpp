// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasAssetProvenance.h"

#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "IAssetProvenanceModule.h"
#include "Interfaces/Interface_AssetUserData.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Provenance/Data/Embed/SidecarFileInfo.h"
#include "Provenance/Data/ProvenanceStandardRef.h"
#include "Provenance/Errors/AttachProvenanceError.h"
#include "Provenance/Errors/RemoveProvenanceError.h"
#include "Provenance/Interface/Asset/IUnrealAssetProvenance.h"
#include "Provenance/Interface/Asset/IUnrealAssetProvenanceManager.h"
#include "Provenance/Interface/IDataProvenance.h"
#include "Provenance/Interface/IProvenanceStandard.h"
#include "Templates/Casts.h"
#include "Templates/UniquePtr.h"
#include "Templates/ValueOrError.h"
#include "UnrealCanvasBridgeModule.h"
#include "UObject/Object.h"

namespace UE::UnrealCanvasBridge::Provenance::Private
{
	/**
	 * @return The provenance ManifestFile holds for ContentFile, or null if it holds none that binds it.
	 *
	 * Opens both files afresh on every call: ImportSidecar reads each in full from the start, and the data it returns is
	 * consumed by the asset it is attached to, so every asset needs its own.
	 */
	static TUniquePtr<UE::AssetProvenance::IDataProvenance> ImportManifest(
		UE::AssetProvenance::IProvenanceStandard& Standard,
		const FString& ManifestFile,
		const FString& ContentFile,
		FStringView Format
		)
	{
		IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
		const TUniquePtr<IFileHandle> Content(PlatformFile.OpenRead(*ContentFile));
		const TUniquePtr<IFileHandle> Manifest(PlatformFile.OpenRead(*ManifestFile));
		if (!Content || !Manifest)
		{
			return nullptr;
		}
		return Standard.ImportSidecar(*Content, *Manifest, Format);
	}

	/** @return Where AssetProvenance puts File's sidecar, or empty when no provenance standard is registered. */
	static FString SidecarPathOf(const FString& File)
	{
		using namespace UE::AssetProvenance;

		const TOptional<FProvenanceStandardRef> Standard = IAssetProvenanceModule::Get().GetDefaultStandard();
		return Standard ? FPaths::SetExtension(File, Standard->Standard->GetSidecarInfo().FileExtension) : FString();
	}

	static int32 AttachFromManifest(
		const FString& ManifestFile,
		const FString& ContentFile,
		FStringView Format,
		TConstArrayView<UObject*> Assets,
		UE::AssetProvenance::EProvenanceSaveFlags Flags
		)
	{
		using namespace UE::AssetProvenance;

		IAssetProvenanceModule& Module = IAssetProvenanceModule::Get();
		const TOptional<FProvenanceStandardRef> Standard = Module.GetDefaultStandard();
		if (!Standard)
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning,
				"[UnrealCanvasProvenance] No provenance standard is registered (ProvenanceC2PA is off or its library did not load), so the assets made from '%ls' carry no provenance.",
				*ContentFile);
			return 0;
		}

		IUnrealAssetProvenanceManager& Manager = Module.GetProvenanceAccess();
		int32 Attached = 0;
		for (UObject* Asset : Assets)
		{
			if (!IsValid(Asset) || !Cast<IInterface_AssetUserData>(Asset))
			{
				continue;
			}

			TUniquePtr<IDataProvenance> Imported = ImportManifest(*Standard->Standard, ManifestFile, ContentFile, Format);
			if (!Imported)
			{
				// Every asset would get the same answer.
				UE_LOGF(LogUnrealCanvasBridge, Warning,
					"[UnrealCanvasProvenance] '%ls' holds no provenance that binds '%ls', so the assets made from it carry none.",
					*ManifestFile, *ContentFile);
				return Attached;
			}

			// An import gives its asset whatever the copy it imported embeds. The app's manifest describes the file's
			// whole history, so it replaces that.
			if (Manager.RemoveProvenance(*Asset, EProvenanceSaveFlags::None).HasError())
			{
				UE_LOGF(LogUnrealCanvasBridge, Warning,
					"[UnrealCanvasProvenance] Could not replace the provenance of '%ls'.", *Asset->GetPathName());
				continue;
			}
			if (Manager.AttachToUObject(*Asset, *Standard, MoveTemp(Imported), Flags).HasError())
			{
				UE_LOGF(LogUnrealCanvasBridge, Warning,
					"[UnrealCanvasProvenance] Could not attach provenance to '%ls'.", *Asset->GetPathName());
				continue;
			}
			++Attached;
		}

		UE_LOGF(LogUnrealCanvasBridge, Log,
			"[UnrealCanvasProvenance] Attached the provenance of '%ls' to %d of %d assets.", *ContentFile, Attached, Assets.Num());
		return Attached;
	}
}

namespace UE::UnrealCanvasBridge::Provenance
{
	FJsonDomBuilder::FObject MakeProvenancePathProperty(const TCHAR* ContentArgument)
	{
		FJsonDomBuilder::FObject Property;
		Property.Set(TEXT("type"), TEXT("string"));
		Property.Set(TEXT("description"), FString::Printf(
			TEXT("Optional: a detached C2PA manifest (.c2pa) the app signed for the content of %s. Its provenance is attached to every asset the tool makes from that content."),
			ContentArgument));
		return Property;
	}

	bool CopySidecar(const FString& SourceFile, const FString& CopiedFile)
	{
		// Named as AssetProvenance names a sidecar, so its import listener finds the copy's.
		const FString Sidecar = Private::SidecarPathOf(SourceFile);
		IFileManager& FileManager = IFileManager::Get();
		if (Sidecar.IsEmpty() || !FileManager.FileExists(*Sidecar))
		{
			return false;
		}
		if (FileManager.Copy(*Private::SidecarPathOf(CopiedFile), *Sidecar) != COPY_OK)
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning,
				"[UnrealCanvasProvenance] Could not copy the sidecar '%ls' for its import, so its provenance is not attached from it.",
				*Sidecar);
			return false;
		}
		return true;
	}

	void RemoveSidecar(const FString& File)
	{
		const FString Sidecar = Private::SidecarPathOf(File);
		IFileManager& FileManager = IFileManager::Get();
		if (Sidecar.IsEmpty() || !FileManager.FileExists(*Sidecar))
		{
			return;
		}

		const FString Stem = FPaths::GetBaseFilename(File);
		const FString FileName = FPaths::GetCleanFilename(File);
		const FString SidecarName = FPaths::GetCleanFilename(Sidecar);
		TArray<FString> SameName;
		FileManager.FindFiles(SameName, *FPaths::Combine(FPaths::GetPath(File), Stem + TEXT(".*")), /*Files*/ true, /*Directories*/ false);
		const bool bHasSibling = SameName.ContainsByPredicate([&Stem, &FileName, &SidecarName](const FString& Name)
		{
			return FPaths::GetBaseFilename(Name).Equals(Stem, ESearchCase::IgnoreCase)
				&& !Name.Equals(FileName, ESearchCase::IgnoreCase)
				&& !Name.Equals(SidecarName, ESearchCase::IgnoreCase);
		});
		if (!bHasSibling && !FileManager.Delete(*Sidecar, /*bRequireExists*/ false, /*bEvenReadOnly*/ true, /*bQuiet*/ true))
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning,
				"[UnrealCanvasProvenance] Could not delete the sidecar '%ls' of an earlier export, so it stays beside '%ls', whose new bytes it does not bind.",
				*Sidecar, *File);
		}
	}

	int32 AttachFromManifest(
		const FString& ManifestFile,
		const FString& ContentFile,
		TConstArrayView<UObject*> Assets,
		UE::AssetProvenance::EProvenanceSaveFlags Flags
		)
	{
		if (ManifestFile.IsEmpty())
		{
			return 0;
		}
		return Private::AttachFromManifest(ManifestFile, ContentFile, FPaths::GetExtension(ContentFile), Assets, Flags);
	}

	int32 AttachFromManifest(
		const FString& ManifestFile,
		TConstArrayView<uint8> ContentBytes,
		FStringView Format,
		TConstArrayView<UObject*> Assets,
		UE::AssetProvenance::EProvenanceSaveFlags Flags
		)
	{
		if (ManifestFile.IsEmpty())
		{
			return 0;
		}

		// The standard reads content through a file handle, so the bytes go to a file for as long as that takes.
		const FString ContentFile = FPaths::ProjectSavedDir() / TEXT("UnrealCanvasProvenance")
			/ FString::Printf(TEXT("%s.%.*s"), *FGuid::NewGuid().ToString(EGuidFormats::Short), Format.Len(), Format.GetData());
		if (!FFileHelper::SaveArrayToFile(ContentBytes, *ContentFile))
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning,
				"[UnrealCanvasProvenance] Could not stage the content '%ls' describes, so its assets carry no provenance.", *ManifestFile);
			return 0;
		}

		const int32 Attached = Private::AttachFromManifest(ManifestFile, ContentFile, Format, Assets, Flags);
		IFileManager::Get().Delete(*ContentFile, /*bRequireExists*/ false, /*bEvenReadOnly*/ true, /*bQuiet*/ true);
		return Attached;
	}
}
