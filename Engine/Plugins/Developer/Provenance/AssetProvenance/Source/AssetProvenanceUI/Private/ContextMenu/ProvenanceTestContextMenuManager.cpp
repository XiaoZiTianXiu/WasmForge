// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ContextMenu/ProvenanceTestContextMenuManager.h"

#include "AssetRegistry/AssetData.h"
#include "Containers/ArrayView.h"
#include "Containers/StringView.h"
#include "ContentBrowserMenuContexts.h"
#include "ContentBrowserModule.h"
#include "ContextMenu/ErrorTextUtils.h"
#include "Describe/ProvenanceDescribeUtils.h"
#include "DesktopPlatformModule.h"
#include "Dialog/SCustomDialog.h"
#include "EditorDirectories.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/UIAction.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformFileManager.h"
#include "IAssetProvenanceModule.h"
#include "IContentBrowserSingleton.h"
#include "IDesktopPlatform.h"
#include "Internationalization/Internationalization.h"
#include "LogAssetProvenanceUI.h"
#include "Misc/AssertionMacros.h"
#include "Misc/Char.h"
#include "Misc/MessageDialog.h"
#include "Misc/Optional.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Provenance/Interface/Asset/IUnrealAssetProvenance.h"
#include "Provenance/Interface/Asset/IUnrealAssetProvenanceManager.h"
#include "Provenance/Interface/Asset/IUnrealAssetEditScope.h"
#include "Provenance/Data/Generic/AI/AIUsageDisclosure.h"
#include "Provenance/Data/Generic/AI/Prompt.h"
#include "Provenance/Data/Generic/GenericIngredientData.h"
#include "Provenance/Data/Generic/SourceTypes/ECreationSourceType.h"
#include "Provenance/Data/Generic/SourceTypes/EGenerativeEditType.h"
#include "Provenance/Data/Generic/SourceTypes/EHumanEditType.h"
#include "Provenance/Data/Generic/SourceTypes/EPlacedSourceType.h"
#include "Provenance/Data/Options/EProvenanceEditScopeFlags.h"
#include "Provenance/Data/Options/EProvenanceSaveFlags.h"
#include "Provenance/Data/Options/UnrealAssetSignToSidecarOptions.h"
#include "Provenance/Data/Embed/SidecarFileInfo.h"
#include "Provenance/Data/ProvenanceStandardRef.h"
#include "Provenance/Data/Unreal/ICapturedIngredient.h"
#include "Provenance/Data/Unreal/IngredientFile.h"
#include "Provenance/Data/Unreal/UnrealAssetInfo.h"
#include "Provenance/Data/Unreal/UnrealIngredientData.h"
#include "Provenance/Errors/AddIngredientError.h"
#include "Provenance/Errors/AttachProvenanceError.h"
#include "Provenance/Errors/CaptureAsIngredientUnrealAssetError.h"
#include "Provenance/Errors/FindProvenanceDataError.h"
#include "Provenance/Errors/RecordThumbnailError.h"
#include "Provenance/Errors/SignAndEmbedUnrealAssetError.h"
#include "Provenance/Errors/SignToSidecarUnrealAssetError.h"
#include "Provenance/Errors/SignUnrealAssetError.h"
#include "Provenance/Interface/IProvenanceStandard.h"
#include "Provenance/Interface/IDataProvenance.h"
#include "Provenance/Interface/Read/IGenericManifestReader.h"
#include "Provenance/Interface/Read/IProvenanceReader.h"
#include "Provenance/Interface/Read/IUnrealManifestReader.h"
#include "Provenance/Interface/Write/IActionBuilder.h"
#include "Provenance/Interface/Write/IActionMetaDataBuilder.h"
#include "Provenance/Interface/Write/IManifestBuilder.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"
#include "ToolMenu.h"
#include "ToolMenuSection.h"
#include "ToolMenus.h"
#include "UObject/Class.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "ProvenanceTestContextMenu"

namespace UE::AssetProvenanceUI::ProvenanceTestMenuDetail
{
/** Identifies everything this manager adds to UToolMenus, so it can all be removed in one call. */
constexpr const TCHAR* MenuOwnerName = TEXT("ProvenanceTestContextMenu");

/**
 * Off by default: these entries drive the provenance API by hand, bypassing an importer or any other production code
 * path, so they have no business showing up outside of testing.
 */
static TAutoConsoleVariable<bool> CVarEnableTestContextActions(
	TEXT("c2pa.EnableTestContextActions"),
	false,
	TEXT("Whether the developer-only \"Provenance Test\" context menu actions, which create, edit and sign provenance by hand, appear on assets in the content browser. Viewing provenance does not need this.")
	);

/**
 * @param InLastDirectory Which remembered directory the dialog opens in and writes back to, so that importing and
 * exporting do not drag each other around the file system.
 * @return The file the user picked, or unset if they cancelled.
 */
static TOptional<FString> PromptForContentFile(const FText& InDialogTitle, ELastDirectory::Type InLastDirectory)
{
	IDesktopPlatform* const DesktopPlatform = FDesktopPlatformModule::Get();
	if (!DesktopPlatform)
	{
		return {};
	}

	const FString FileTypes = TEXT("Content files|*.png;*.jpg;*.jpeg;*.tif;*.tiff;*.webp;*.avif;*.heic;*.heif;*.gif;*.svg;*.mp4;*.mov;*.m4a;*.mp3;*.wav;*.pdf|All files (*.*)|*.*");

	TArray<FString> SelectedFiles;
	const bool bPickedFile = DesktopPlatform->OpenFileDialog(
		FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr),
		InDialogTitle.ToString(),
		FEditorDirectories::Get().GetLastDirectory(InLastDirectory),
		TEXT(""),
		FileTypes,
		EFileDialogFlags::None,
		SelectedFiles);
	if (!bPickedFile || SelectedFiles.IsEmpty())
	{
		return {};
	}

	FEditorDirectories::Get().SetLastDirectory(InLastDirectory, FPaths::GetPath(SelectedFiles[0]));
	return SelectedFiles[0];
}

/** @return The message for the one failure every entry here shares: nothing registered to record provenance with. */
static FText GetNoStandardText()
{
	return LOCTEXT("Error.NoStandard", "No provenance standard is registered, so there is nothing able to record provenance.\n\nCheck that the ProvenanceC2PA plugin is enabled.");
}

/**
 * @return Whether the asset level already reported InErrorCode, as the project's UnstorableSensitiveData setting asks
 * (a log, or a notification), so a dialog would repeat it.
 */
template<typename ErrorCodeType>
static bool IsReportedByAssetLevel(ErrorCodeType InErrorCode)
{
	return InErrorCode == ErrorCodeType::SensitiveDataNotStorable || InErrorCode == ErrorCodeType::SensitiveDataServiceNotRegistered;
}

/**
 * Binds freshly created or imported provenance data to an asset, saying so when it could not be.
 *
 * @return Whether the asset now carries it.
 */
static bool AttachProvenance(
	UObject& InAsset,
	const AssetProvenance::FProvenanceStandardRef& InStandard,
	TUniquePtr<AssetProvenance::IDataProvenance> InProvenance)
{
	// SavePackage because a test menu that left the result only in memory would say nothing about whether it round trips.
	const TValueOrError<TSharedRef<AssetProvenance::IUnrealAssetProvenance>, AssetProvenance::FAttachProvenanceError> Attached =
		AssetProvenance::IAssetProvenanceModule::Get().GetProvenanceAccess().AttachToUObject(
			InAsset, InStandard, MoveTemp(InProvenance), AssetProvenance::EProvenanceSaveFlags::SavePackage);
	if (Attached.HasError())
	{
		FMessageDialog::Open(EAppMsgType::Ok, ErrorTextUtils::GetAttachErrorText(Attached.GetError().ErrorCode, InAsset.GetPathName()));
		return false;
	}

	return true;
}

/**
 * Attaches what an import produced to InAsset, saying so when there is nothing to attach or it could not be attached.
 *
 * @param InSourcePath Names the file the provenance data was read from, in whatever has to be said.
 */
static void AttachImported(
	const FAssetData& InAsset,
	const AssetProvenance::FProvenanceStandardRef& InStandard,
	TUniquePtr<AssetProvenance::IDataProvenance> InImported,
	const FString& InSourcePath
	)
{
	if (!InImported)
	{
		// One message for every way this fails, the standard having already logged which one it was.
		FMessageDialog::Open(EAppMsgType::Ok, FText::Format(
			LOCTEXT("Error.NoProvenance", "No provenance data could be read from '{0}'. See the log for details."),
			FText::FromString(InSourcePath)));
		return;
	}

	UObject* const Asset = InAsset.GetAsset();
	if (!Asset)
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::Format(LOCTEXT("Error.AssetLoadFailed", "'{0}' could not be loaded."), FText::FromName(InAsset.PackageName)));
		return;
	}

	if (!AttachProvenance(*Asset, InStandard, MoveTemp(InImported)))
	{
		return;
	}

	UE_LOGF(LogAssetProvenanceUI, Log, "Imported %ls provenance data from '%ls' for '%ls'.", *InStandard.Identifier.ToString(), *InSourcePath, *Asset->GetPathName());
}

static void ExecuteImport(FAssetData InAsset)
{
	const TOptional<FString> FilePath = PromptForContentFile(
		LOCTEXT("ImportDialogTitle", "Choose a file to read provenance data from"),
		ELastDirectory::GENERIC_IMPORT);
	if (!FilePath)
	{
		return;
	}

	const TOptional<AssetProvenance::FProvenanceStandardRef> Standard = AssetProvenance::IAssetProvenanceModule::Get().GetDefaultStandard();
	if (!Standard)
	{
		FMessageDialog::Open(EAppMsgType::Ok, GetNoStandardText());
		return;
	}

	const TUniquePtr<IFileHandle> FileHandle(FPlatformFileManager::Get().GetPlatformFile().OpenRead(**FilePath));
	if (!FileHandle)
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::Format(LOCTEXT("Error.OpenFailed", "'{0}' could not be opened."), FText::FromString(*FilePath)));
		return;
	}

	// The standard cannot name the file behind a handle, so the extension has to come from here.
	const FString Format = FPaths::GetExtension(*FilePath);
	TUniquePtr<AssetProvenance::IDataProvenance> Imported = Standard->Standard->ImportEmbedded(*FileHandle, Format);
	AttachImported(InAsset, *Standard, MoveTemp(Imported), *FilePath);
}

static void ExecuteImportWithSidecar(FAssetData InAsset)
{
	const TOptional<FString> ContentPath = PromptForContentFile(
		LOCTEXT("ImportSidecarContentDialogTitle", "Choose the content file the sidecar describes"),
		ELastDirectory::GENERIC_IMPORT);
	if (!ContentPath)
	{
		return;
	}

	const TOptional<FString> SidecarPath = PromptForContentFile(
		LOCTEXT("ImportSidecarDialogTitle", "Choose the sidecar file to read provenance data from"),
		ELastDirectory::GENERIC_IMPORT);
	if (!SidecarPath)
	{
		return;
	}

	const TOptional<AssetProvenance::FProvenanceStandardRef> Standard = AssetProvenance::IAssetProvenanceModule::Get().GetDefaultStandard();
	if (!Standard)
	{
		FMessageDialog::Open(EAppMsgType::Ok, GetNoStandardText());
		return;
	}

	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	const TUniquePtr<IFileHandle> ContentHandle(PlatformFile.OpenRead(**ContentPath));
	const TUniquePtr<IFileHandle> SidecarHandle(PlatformFile.OpenRead(**SidecarPath));
	if (!ContentHandle || !SidecarHandle)
	{
		const FString& FailedPath = ContentHandle ? *SidecarPath : *ContentPath;
		FMessageDialog::Open(EAppMsgType::Ok, FText::Format(LOCTEXT("Error.OpenFailed", "'{0}' could not be opened."), FText::FromString(FailedPath)));
		return;
	}

	// The content's format, not the sidecar's: the sidecar is always a manifest store, and the standard needs to know what it binds to.
	const FString Format = FPaths::GetExtension(*ContentPath);
	TUniquePtr<AssetProvenance::IDataProvenance> Imported = Standard->Standard->ImportSidecar(*ContentHandle, *SidecarHandle, Format);
	AttachImported(InAsset, *Standard, MoveTemp(Imported), *SidecarPath);
}

/**
 * @param OutProvenance Receives the asset's provenance data. Left untouched on failure.
 * @return The loaded asset, or null with the reason already shown to the user.
 */
static UObject* LoadAssetAndFindProvenance(const FAssetData& InAsset, TSharedPtr<AssetProvenance::IUnrealAssetProvenance>& OutProvenance)
{
	UObject* const Asset = InAsset.GetAsset();
	if (!Asset)
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::Format(LOCTEXT("Error.AssetLoadFailed", "'{0}' could not be loaded."), FText::FromName(InAsset.PackageName)));
		return nullptr;
	}

	TValueOrError<TSharedRef<AssetProvenance::IUnrealAssetProvenance>, AssetProvenance::FFindProvenanceError> Result =
		AssetProvenance::IAssetProvenanceModule::Get().GetProvenanceAccess().FindProvenance(*Asset);
	if (Result.HasError())
	{
		FMessageDialog::Open(EAppMsgType::Ok, ErrorTextUtils::GetFindErrorText(Result.GetError().ErrorCode, Asset->GetPathName()));
		return nullptr;
	}

	OutProvenance = Result.StealValue();
	return Asset;
}

/**
 * The same as above, opening an edit of what it found.
 *
 * What every entry that records something should use: closing the edit attaches the result to the asset, so nothing here
 * has to remember to. Saves the package too, which is what makes the result visible on disk from a test menu.
 *
 * @param OutEdit Receives the edit, which owns the provenance data it is an edit of. Left untouched on failure.
 * @return The loaded asset, or null with the reason already shown to the user.
 */
static UObject* LoadAssetAndBeginEdit(const FAssetData& InAsset, AssetProvenance::FUnrealAssetEditScopePtr& OutEdit)
{
	TSharedPtr<AssetProvenance::IUnrealAssetProvenance> Provenance;
	UObject* const Asset = LoadAssetAndFindProvenance(InAsset, Provenance);
	if (!Asset)
	{
		return nullptr;
	}

	AssetProvenance::FUnrealAssetEditScopePtr Edit = Provenance->TryBeginEdit(AssetProvenance::EProvenanceEditScopeFlags::SavePackageOnClose);
	if (!Edit)
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::Format(
			LOCTEXT("Error.EditRefused", "The provenance data of '{0}' is already being edited by something else.\n\nOnly one edit of an asset can be open at a time, so that two of them cannot overwrite each other. Finish the other one and try again."),
			FText::FromString(Asset->GetPathName())));
		return nullptr;
	}

	OutEdit = MoveTemp(Edit);
	return Asset;
}

/** @return What to call the creation type in a menu entry. */
static FText GetCreationSourceTypeText(AssetProvenance::ECreationSourceType InSourceType)
{
	static_assert(static_cast<int32>(AssetProvenance::ECreationSourceType::Count) == 4, "ECreationSourceType gained a value; name it below.");
	switch (InSourceType)
	{
	case AssetProvenance::ECreationSourceType::Human: return LOCTEXT("CreationType.Human", "Authored By A Human");
	case AssetProvenance::ECreationSourceType::DigitalCapture: return LOCTEXT("CreationType.DigitalCapture", "Digital Capture");
	case AssetProvenance::ECreationSourceType::ComputationalCapture: return LOCTEXT("CreationType.ComputationalCapture", "Computational Capture");
	case AssetProvenance::ECreationSourceType::PureAlgorithmicMedia: return LOCTEXT("CreationType.PureAlgorithmic", "Purely Algorithmic");
	default: checkNoEntry(); return FText::GetEmpty();
	}
}

/** @return What to call the way an ingredient was placed in a menu entry. */
static FText GetPlacedSourceTypeText(AssetProvenance::EPlacedSourceType InSourceType)
{
	static_assert(static_cast<int32>(AssetProvenance::EPlacedSourceType::Count) == 3, "EPlacedSourceType gained a value; name it below.");
	switch (InSourceType)
	{
	case AssetProvenance::EPlacedSourceType::Human: return LOCTEXT("PlacedType.Human", "A Human");
	case AssetProvenance::EPlacedSourceType::GenerativeInPlace: return LOCTEXT("PlacedType.GenerativeInPlace", "Generative AI, Adapting What It Placed");
	case AssetProvenance::EPlacedSourceType::GenerativeElement: return LOCTEXT("PlacedType.GenerativeElement", "Generative AI, Combining An Element In");
	default: checkNoEntry(); return FText::GetEmpty();
	}
}

/** @return What to call the way a person edited the asset in a menu entry. */
static FText GetHumanEditTypeText(AssetProvenance::EHumanEditType InEditType)
{
	static_assert(static_cast<int32>(AssetProvenance::EHumanEditType::Count) == 2, "EHumanEditType gained a value; name it below.");
	switch (InEditType)
	{
	case AssetProvenance::EHumanEditType::ManualTools: return LOCTEXT("HumanEditType.ManualTools", "A Human Using Non-Generative Tools");
	case AssetProvenance::EHumanEditType::AlgorithmicPass: return LOCTEXT("HumanEditType.AlgorithmicPass", "An Algorithm A Human Set Going");
	default: checkNoEntry(); return FText::GetEmpty();
	}
}

/**
 * Starts provenance data for an asset that carries none, however the caller wants it started.
 *
 * @param InCreate Does the creating, once a standard has been found to create it with. Whether the asset already carries
 * provenance is left to the attach, which refuses one that does.
 */
static void ExecuteCreateNewManifest(
	FAssetData InAsset,
	TFunctionRef<TUniquePtr<AssetProvenance::IDataProvenance>(AssetProvenance::IProvenanceStandard&)> InCreate)
{
	UObject* const Asset = InAsset.GetAsset();
	if (!Asset)
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::Format(LOCTEXT("Error.AssetLoadFailed", "'{0}' could not be loaded."), FText::FromName(InAsset.PackageName)));
		return;
	}

	const TOptional<AssetProvenance::FProvenanceStandardRef> Standard = AssetProvenance::IAssetProvenanceModule::Get().GetDefaultStandard();
	if (!Standard)
	{
		FMessageDialog::Open(EAppMsgType::Ok, GetNoStandardText());
		return;
	}

	TUniquePtr<AssetProvenance::IDataProvenance> Created = InCreate(*Standard->Standard);
	if (!Created)
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::Format(
			LOCTEXT("Error.Create.Failed", "Provenance data for '{0}' could not be created. See the log for details."),
			FText::FromString(Asset->GetPathName())));
		return;
	}

	if (!AttachProvenance(*Asset, *Standard, MoveTemp(Created)))
	{
		return;
	}

	UE_LOGF(LogAssetProvenanceUI, Log, "Created %ls provenance data for '%ls'.", *Standard->Identifier.ToString(), *Asset->GetPathName());
}

static void ExecuteCreateNewManifestOfType(FAssetData InAsset, AssetProvenance::ECreationSourceType InSourceType)
{
	ExecuteCreateNewManifest(InAsset, [InSourceType](AssetProvenance::IProvenanceStandard& InStandard)
	{
		// Stamped with the current time, because creating it by hand from this menu is what is happening right now. Nothing
		// validates either that or the creation type, so they are worth only as much as the signature that ends up over them.
		return InStandard.CreateNew(
			[](AssetProvenance::IActionMetaDataBuilder& InBuilder) { InBuilder.SetTimeToNow(); },
			InSourceType);
	});
}

/** @return InSourcePath with "_provenance" appended to its file name, e.g. "D:/Test/photo.png" becomes "D:/Test/photo_provenance.png". */
static FString MakeExportDestinationPath(const FString& InSourcePath)
{
	// The suffix goes on the extensionless name because SetExtension replaces whatever extension it finds.
	const FString SuffixedPath = FPaths::Combine(FPaths::GetPath(InSourcePath), FPaths::GetBaseFilename(InSourcePath) + TEXT("_provenance"));
	return FPaths::SetExtension(SuffixedPath, FPaths::GetExtension(InSourcePath));
}

/**
 * Writes InSourceFile's content plus a signed manifest to InDestinationPath, overwriting whatever is there.
 *
 * Removes the file again if signing fails, because a half-written export is worse than none: nothing about it says it
 * is incomplete, so it reads as a file that carries provenance.
 */
static TValueOrError<void, AssetProvenance::FSignAndEmbedUnrealAssetError> SignAndEmbedToNewFile(
	AssetProvenance::IUnrealAssetProvenance& InProvenance,
	IFileHandle& InSourceFile,
	FStringView InFormat,
	const FString& InDestinationPath)
{
	// bAllowRead because signing seeks around the destination and reads back what it has already written there.
	TUniquePtr<IFileHandle> DestinationHandle(FPlatformFileManager::Get().GetPlatformFile().OpenWrite(*InDestinationPath, /*bAppend*/ false, /*bAllowRead*/ true));
	if (!DestinationHandle)
	{
		return MakeError(AssetProvenance::FSignAndEmbedUnrealAssetError(AssetProvenance::ESignAndEmbedUnrealAssetErrorCode::IoError));
	}

	TValueOrError<void, AssetProvenance::FSignAndEmbedUnrealAssetError> Result = InProvenance.SignAndEmbedTo(InSourceFile, *DestinationHandle, InFormat);
	if (Result.HasError())
	{
		// The handle has to go before the file can be removed.
		DestinationHandle.Reset();
		IFileManager::Get().Delete(*InDestinationPath);
	}

	return Result;
}

static void ExecuteExport(FAssetData InAsset)
{
	// Asked for before the file dialog, so that an asset with nothing to export says so instead of making the user pick a file first.
	TSharedPtr<AssetProvenance::IUnrealAssetProvenance> Provenance;
	const UObject* const Asset = LoadAssetAndFindProvenance(InAsset, Provenance);
	if (!Asset)
	{
		return;
	}

	const TOptional<FString> SourcePath = PromptForContentFile(
		LOCTEXT("ExportDialogTitle", "Choose the file to embed provenance data into"),
		ELastDirectory::GENERIC_EXPORT);
	if (!SourcePath)
	{
		return;
	}

	const TUniquePtr<IFileHandle> SourceHandle(FPlatformFileManager::Get().GetPlatformFile().OpenRead(**SourcePath));
	if (!SourceHandle)
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::Format(LOCTEXT("Error.OpenFailed", "'{0}' could not be opened."), FText::FromString(*SourcePath)));
		return;
	}

	// The library cannot detect the format of what it writes, so the source file's extension stands in for it.
	const FString DestinationPath = MakeExportDestinationPath(*SourcePath);
	const TValueOrError<void, AssetProvenance::FSignAndEmbedUnrealAssetError> Result =
		SignAndEmbedToNewFile(*Provenance, *SourceHandle, FPaths::GetExtension(*SourcePath), DestinationPath);
	if (Result.HasError())
	{
		if (!IsReportedByAssetLevel(Result.GetError().ErrorCode))
		{
			FMessageDialog::Open(EAppMsgType::Ok, ErrorTextUtils::GetSignAndEmbedErrorText(Result.GetError().ErrorCode, DestinationPath));
		}
		return;
	}

	UE_LOGF(LogAssetProvenanceUI, Log, "Exported %ls provenance data from '%ls' into '%ls'.",
		*Provenance->GetStandardIdentifier().ToString(), *Asset->GetPathName(), *DestinationPath);
}

/**
 * Writes a manifest signed against InContentFile to InSidecarPath, overwriting whatever is there.
 *
 * Removes the file again if signing fails, for the same reason SignAndEmbedToNewFile does.
 */
static TValueOrError<void, AssetProvenance::FSignToSidecarUnrealAssetError> SignToNewSidecarFile(
	AssetProvenance::IUnrealAssetProvenance& InProvenance,
	IFileHandle& InContentFile,
	FStringView InFormat,
	const FString& InSidecarPath
	)
{
	using namespace AssetProvenance;

	TUniquePtr<IFileHandle> SidecarHandle(FPlatformFileManager::Get().GetPlatformFile().OpenWrite(*InSidecarPath));
	if (!SidecarHandle)
	{
		return MakeError(FSignToSidecarUnrealAssetError(ESignToSidecarUnrealAssetErrorCode::IoError));
	}

	// The picked file stands in for an export, which is a conversion out of Unreal's representation.
	const FUnrealAssetSignToSidecarOptions Options{ .Flags = EUnrealAssetSignToSidecarFlags::AddConvertedAction };
	TValueOrError<void, FSignToSidecarUnrealAssetError> Result = InProvenance.SignToSidecar(InContentFile, *SidecarHandle, InFormat, Options);
	if (Result.HasError())
	{
		// The handle has to go before the file can be removed.
		SidecarHandle.Reset();
		IFileManager::Get().Delete(*InSidecarPath);
	}

	return Result;
}

static void ExecuteExportToSidecar(FAssetData InAsset)
{
	TSharedPtr<AssetProvenance::IUnrealAssetProvenance> Provenance;
	const UObject* const Asset = LoadAssetAndFindProvenance(InAsset, Provenance);
	if (!Asset)
	{
		return;
	}

	const AssetProvenance::IAssetProvenanceModule& Module = AssetProvenance::IAssetProvenanceModule::Get();
	const TOptional<AssetProvenance::FProvenanceStandardRef> Standard = Module.GetStandardByName(Provenance->GetStandardIdentifier());
	if (!Standard)
	{
		FMessageDialog::Open(EAppMsgType::Ok, GetNoStandardText());
		return;
	}

	const TOptional<FString> ContentPath = PromptForContentFile(
		LOCTEXT("ExportSidecarDialogTitle", "Choose the file to sign provenance data against"),
		ELastDirectory::GENERIC_EXPORT);
	if (!ContentPath)
	{
		return;
	}

	const TUniquePtr<IFileHandle> ContentHandle(FPlatformFileManager::Get().GetPlatformFile().OpenRead(**ContentPath));
	if (!ContentHandle)
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::Format(LOCTEXT("Error.OpenFailed", "'{0}' could not be opened."), FText::FromString(*ContentPath)));
		return;
	}

	const AssetProvenance::FSidecarFileInfo SidecarInfo = Standard->Standard->GetSidecarInfo();
	const FString SidecarPath = FPaths::SetExtension(*ContentPath, SidecarInfo.FileExtension);
	const FString Format = FPaths::GetExtension(*ContentPath);
	const TValueOrError<void, AssetProvenance::FSignToSidecarUnrealAssetError> Result = SignToNewSidecarFile(*Provenance, *ContentHandle, Format, SidecarPath);
	if (Result.HasError())
	{
		if (!IsReportedByAssetLevel(Result.GetError().ErrorCode))
		{
			FMessageDialog::Open(EAppMsgType::Ok, ErrorTextUtils::GetSignToSidecarErrorText(Result.GetError().ErrorCode, SidecarPath));
		}
		return;
	}

	UE_LOGF(LogAssetProvenanceUI, Log, "Exported %ls provenance data from '%ls' into the sidecar '%ls'.",
		*Provenance->GetStandardIdentifier().ToString(), *Asset->GetPathName(), *SidecarPath
		);
}

static void ExecuteSignUasset(FAssetData InAsset)
{
	// Nothing to prompt for: what is signed is the asset's own package, so there is no file to pick.
	AssetProvenance::FUnrealAssetEditScopePtr Edit;
	UObject* const Asset = LoadAssetAndBeginEdit(InAsset, Edit);
	if (!Asset)
	{
		return;
	}

	const TValueOrError<AssetProvenance::FSignAndEmbedReport, AssetProvenance::FSignUnrealAssetError> Result = Edit->SignAsset();
	if (Result.HasError())
	{
		if (!IsReportedByAssetLevel(Result.GetError().ErrorCode))
		{
			FMessageDialog::Open(
				EAppMsgType::Ok, ErrorTextUtils::GetSignUnrealAssetErrorText(Result.GetError().ErrorCode, InAsset.PackageName.ToString())
				);
		}
		return;
	}

	UE_LOGF(LogAssetProvenanceUI, Log, "Signed the provenance data of '%ls' into its own package.", *Asset->GetPathName());
}

static void ExecuteSetThumbnail(FAssetData InAsset)
{
	AssetProvenance::FUnrealAssetEditScopePtr Edit;
	UObject* const Asset = LoadAssetAndBeginEdit(InAsset, Edit);
	if (!Asset)
	{
		return;
	}

	const TValueOrError<void, AssetProvenance::FRecordThumbnailError> Result = Edit->RecordThumbnail();
	if (Result.HasError())
	{
		FMessageDialog::Open(EAppMsgType::Ok, ErrorTextUtils::GetRecordThumbnailErrorText(Result.GetError().ErrorCode, Asset->GetPathName()));
		return;
	}

	// Nothing to save: closing the edit attaches what was recorded.
	UE_LOGF(LogAssetProvenanceUI, Log, "Recorded the thumbnail of '%ls' into its work-in-progress manifest.", *Asset->GetPathName());
}

/**
 * @param InDialogTitle What the dialog asks for, which differs by what the ingredient is going to be recorded as.
 * @param InTargetAsset The asset the ingredient is being added to. Only used to open the dialog next to it.
 * @return The asset the user picked, or unset if they cancelled.
 */
static TOptional<FAssetData> PromptForIngredientAsset(const FText& InDialogTitle, const FAssetData& InTargetAsset)
{
	FOpenAssetDialogConfig Config;
	Config.DialogTitleOverride = InDialogTitle;
	Config.DefaultPath = FPaths::GetPath(InTargetAsset.PackageName.ToString());
	// No class filter: any asset carrying provenance data can be an ingredient, and nothing about the class says whether it does.
	Config.bAllowMultipleSelection = false;

	IContentBrowserSingleton& ContentBrowser = FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser")).Get();
	const TArray<FAssetData> PickedAssets = ContentBrowser.CreateModalOpenAssetDialog(Config);
	if (PickedAssets.IsEmpty())
	{
		return {};
	}

	return PickedAssets[0];
}

/** What kind of path an ingredient identifier was derived from, which its namespace names so the two cannot collide. */
enum class EIngredientIdSource : uint8
{
	Asset,
	File,
	Count
};

/** @return The namespace identifiers derived from InSource sit under, without the period that separates it from the rest. */
static FStringView GetIngredientIdNamespace(EIngredientIdSource InSource)
{
	static_assert(static_cast<int32>(EIngredientIdSource::Count) == 2, "EIngredientIdSource gained a value; handle it below.");
	switch (InSource)
	{
	case EIngredientIdSource::Asset: return TEXTVIEW("unreal.asset");
	case EIngredientIdSource::File: return TEXTVIEW("unreal.file");
	default: checkNoEntry(); return {};
	}
}

/**
 * @return An identifier for whatever InPath names, unique among the ingredients of whatever it is added to.
 *
 * Derived from the path rather than generated, so that adding the same asset or file twice is reported as the duplicate
 * it is instead of quietly recording two ingredients naming one thing. Characters an identifier may not hold are
 * replaced, which is enough here because a path is unique before that substitution and the things picked in a test are
 * not chosen to collide after it.
 *
 * An identifier reads as names separated by periods, each of which has to start with a letter. That is why the path
 * sits under a namespace and why the characters before its first letter are dropped rather than replaced: an asset path
 * opens on a slash, and the underscore substituted for it would be refused.
 */
static FString MakeIngredientId(EIngredientIdSource InSource, FStringView InPath)
{
	while (!InPath.IsEmpty() && !FChar::IsAlpha(InPath[0]))
	{
		InPath.RemovePrefix(1);
	}

	FString Id(GetIngredientIdNamespace(InSource));
	if (InPath.IsEmpty())
	{
		// Neither the content browser nor a file dialog hands back a path holding no letter, so the namespace standing
		// alone is only ever a guard against writing an identifier that ends on an empty name.
		return Id;
	}

	Id.Reserve(Id.Len() + 1 + InPath.Len());
	Id.AppendChar(TEXT('.'));
	for (const TCHAR Character : InPath)
	{
		const bool bIsAllowed = FChar::IsAlnum(Character) || Character == TEXT('_') || Character == TEXT('-');
		Id.AppendChar(bIsAllowed ? Character : TEXT('_'));
	}

	return Id;
}

/**
 * Picks an ingredient asset, refuses the target itself, and loads the provenance of what was picked.
 *
 * @param OutIngredientProvenance Receives the ingredient's provenance data. Left untouched unless an asset comes back.
 * @return The asset the user picked, or unset if they cancelled or the reason was already shown to them.
 */
static TOptional<FAssetData> PickIngredient(
	const FText& InDialogTitle,
	const FAssetData& InTargetAsset,
	TSharedPtr<AssetProvenance::IUnrealAssetProvenance>& OutIngredientProvenance)
{
	const TOptional<FAssetData> IngredientAsset = PromptForIngredientAsset(InDialogTitle, InTargetAsset);
	if (!IngredientAsset)
	{
		return {};
	}

	// Caught here rather than left to the capture, which would refuse the target's own provenance with EditInProgress -
	// true, but not what went wrong from where the user is standing.
	if (IngredientAsset->GetSoftObjectPath() == InTargetAsset.GetSoftObjectPath())
	{
		FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("Error.AddIngredient.SelfReference", "An asset cannot be used as an ingredient of itself."));
		return {};
	}

	if (!LoadAssetAndFindProvenance(*IngredientAsset, OutIngredientProvenance))
	{
		return {};
	}

	return IngredientAsset;
}

static void ExecutePlaceIngredient(FAssetData InTargetAsset, AssetProvenance::EPlacedSourceType InSourceType)
{
	AssetProvenance::FUnrealAssetEditScopePtr TargetEdit;
	UObject* const TargetAsset = LoadAssetAndBeginEdit(InTargetAsset, TargetEdit);
	if (!TargetAsset)
	{
		return;
	}

	TSharedPtr<AssetProvenance::IUnrealAssetProvenance> IngredientProvenance;
	const TOptional<FAssetData> IngredientAsset = PickIngredient(
		LOCTEXT("AddIngredientDialogTitle", "Choose the asset to add as an ingredient"),
		InTargetAsset, IngredientProvenance);
	if (!IngredientAsset)
	{
		return;
	}

	const FString IngredientPath = IngredientAsset->GetSoftObjectPath().ToString();
	AssetProvenance::FUnrealIngredientData IngredientData(MakeIngredientId(EIngredientIdSource::Asset, IngredientPath));
	IngredientData.Label = IngredientAsset->AssetName.ToString();

	// No edit of the ingredient: capturing it is a read, and the signing it may do to make a referenceable version is its
	// own business rather than something recorded against it.
	const TValueOrError<TSharedRef<AssetProvenance::ICapturedIngredient>, AssetProvenance::FCaptureAsIngredientUnrealAssetError> Captured =
		IngredientProvenance->CaptureAsIngredient();
	if (Captured.HasError())
	{
		if (!IsReportedByAssetLevel(Captured.GetError().ErrorCode))
		{
			FMessageDialog::Open(EAppMsgType::Ok, ErrorTextUtils::GetCaptureAsIngredientErrorText(Captured.GetError().ErrorCode, *IngredientAsset));
		}
		return;
	}

	// Assigned from inside the callback, because that is where the ingredient is offered and where a refusal is explained.
	// The action is not recorded at all when one comes back, so there is no half-described placement left behind.
	const TSharedRef<AssetProvenance::ICapturedIngredient>& CapturedIngredient = Captured.GetValue();
	TValueOrError<void, AssetProvenance::FAddIngredientError> Added = MakeValue();
	const bool bRecorded = TargetEdit->EditWorkingManifest().AddPlacedAction(
		[&CapturedIngredient, &IngredientData, &Added](AssetProvenance::IActionBuilder& InBuilder)
		{
			Added = InBuilder.AddIngredient(CapturedIngredient, IngredientData);
		},
		InSourceType);

	if (Added.HasError() || !bRecorded)
	{
		const AssetProvenance::EAddIngredientErrorCode ErrorCode = Added.HasError()
			? Added.GetError().ErrorCode
			: AssetProvenance::EAddIngredientErrorCode::GenericError;
		FMessageDialog::Open(EAppMsgType::Ok,
			ErrorTextUtils::GetAddIngredientErrorText(ErrorCode, IngredientData.ID, FText::FromName(IngredientAsset->PackageName), InTargetAsset)
			);
		return;
	}

	UE_LOGF(LogAssetProvenanceUI, Log, "Recorded '%ls' as an ingredient of '%ls', placed into it.",
		*IngredientAsset->PackageName.ToString(), *TargetAsset->GetPathName());
}

/**
 * Records a file the user picks as an ingredient placed into the asset.
 *
 * Always as placed by a person, where the asset equivalent offers every EPlacedSourceType. The source type describes who
 * did the placing rather than what was placed, and somebody choosing a file out of a browser is a person doing it - so
 * the other two would be untrue here, and PopulatePlaceIngredientSubMenu already produces all three for testing.
 */
static void ExecuteAddIngredientFromFile(FAssetData InTargetAsset)
{
	AssetProvenance::FUnrealAssetEditScopePtr TargetEdit;
	UObject* const TargetAsset = LoadAssetAndBeginEdit(InTargetAsset, TargetEdit);
	if (!TargetAsset)
	{
		return;
	}

	const TOptional<FString> FilePath = PromptForContentFile(
		LOCTEXT("AddIngredientFromFileDialogTitle", "Choose the file to add as an ingredient"),
		ELastDirectory::GENERIC_IMPORT);
	if (!FilePath)
	{
		return;
	}

	// Opened out here so that it outlives AddPlacedAction below, not merely the callback: the content is read when the
	// action is recorded, which happens once that callback has returned.
	const TUniquePtr<IFileHandle> FileHandle(FPlatformFileManager::Get().GetPlatformFile().OpenRead(**FilePath));
	if (!FileHandle)
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::Format(LOCTEXT("Error.OpenFailed", "'{0}' could not be opened."), FText::FromString(*FilePath)));
		return;
	}

	const FString FileName = FPaths::GetCleanFilename(*FilePath);
	const AssetProvenance::FIngredientFile IngredientFile
	{
		.Handle = *FileHandle,
		// The extension rather than a media type: nothing here maps one onto the other, and the library takes either.
		.Format = FPaths::GetExtension(*FilePath),
		.Name = FileName
	};

	// The path rather than a generated identifier, for the reason MakeIngredientId exists: adding the same file twice
	// should be reported as the duplicate it is.
	const AssetProvenance::FUnrealIngredientData IngredientData(MakeIngredientId(EIngredientIdSource::File, *FilePath));

	// Assigned from inside the callback, because that is where the ingredient is offered and where a refusal is explained.
	TValueOrError<void, AssetProvenance::FAddIngredientError> Added = MakeValue();
	const bool bRecorded = TargetEdit->EditWorkingManifest().AddPlacedAction(
		[&IngredientFile, &IngredientData, &Added](AssetProvenance::IActionBuilder& InBuilder)
		{
			Added = InBuilder.AddIngredientFromFile(IngredientFile, IngredientData);
		},
		AssetProvenance::EPlacedSourceType::Human);

	if (Added.HasError() || !bRecorded)
	{
		const AssetProvenance::EAddIngredientErrorCode ErrorCode = Added.HasError()
			? Added.GetError().ErrorCode
			: AssetProvenance::EAddIngredientErrorCode::GenericError;
		FMessageDialog::Open(EAppMsgType::Ok,
			ErrorTextUtils::GetAddIngredientErrorText(ErrorCode, IngredientData.ID, FText::FromString(FileName), InTargetAsset)
			);
		return;
	}

	UE_LOGF(LogAssetProvenanceUI, Log, "Recorded the file '%ls' as an ingredient of '%ls', placed into it.",
		**FilePath, *TargetAsset->GetPathName());
}

/** @return What the user typed, trimmed, or unset if they cancelled or left it blank. */
static TOptional<FString> PromptForEditDescription()
{
	const TSharedRef<SEditableTextBox> DescriptionBox = SNew(SEditableTextBox)
		.HintText(LOCTEXT("AddEditedAction.Hint", "e.g. Recoloured the roof material"))
		.MinDesiredWidth(400.0f);

	const TSharedRef<SCustomDialog> Dialog = SNew(SCustomDialog)
		.Title(LOCTEXT("AddEditedAction.Title", "Describe the edit"))
		.Content()
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 4.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("AddEditedAction.Prompt", "What was done to this asset?"))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				DescriptionBox
			]
		]
		// Without this the confirm button takes focus, and the user has to click into the box before they can type.
		.GetWidgetToFocusOnActivate(FGetFocusWidget::CreateLambda([DescriptionBox]
		{
			return TSharedPtr<SWidget>(DescriptionBox);
		}))
		.Buttons({
			SCustomDialog::FButton(LOCTEXT("AddEditedAction.Confirm", "OK"))
				.SetPrimary(true)
				.SetButtonRole(SCustomDialog::EButtonRole::Confirm)
				.SetIsEnabled(TAttribute<bool>::CreateLambda([DescriptionBox]
				{
					return !DescriptionBox->GetText().IsEmptyOrWhitespace();
				})),
			SCustomDialog::FButton(LOCTEXT("AddEditedAction.Cancel", "Cancel"))
				.SetButtonRole(SCustomDialog::EButtonRole::Cancel)
		});

	// ShowModal hands back the index of the button that was pressed, and INDEX_NONE when the window was closed or the
	// editor is running unattended. Only the confirm button, which is the first one, goes ahead.
	constexpr int32 ConfirmButtonIndex = 0;
	if (Dialog->ShowModal() != ConfirmButtonIndex)
	{
		return {};
	}

	// Checked again rather than relying on the disabled button: the Enter hotkey fires the confirm button whatever its
	// enabled state, so a blank box can still reach here.
	const FString Description = DescriptionBox->GetText().ToString().TrimStartAndEnd();
	if (Description.IsEmpty())
	{
		return {};
	}

	return Description;
}

/**
 * A dropdown over a fixed list of names, remembering which is chosen.
 *
 * Held by shared reference because the widget's own delegates are what keep it alive, and its options are handed to the
 * combo box as a bare pointer - so the two have to outlive each other, and this is what makes them.
 */
class FNameChoice
{
public:

	TArray<TSharedPtr<FString>> Options;

	TSharedPtr<FString> Chosen;

	explicit FNameChoice(TConstArrayView<const TCHAR*> InNames)
	{
		Options.Reserve(InNames.Num());
		for (const TCHAR* const Name : InNames)
		{
			Options.Add(MakeShared<FString>(Name));
		}

		Chosen = Options.IsEmpty() ? nullptr : Options[0];
	}

	/** @return Which of the names is chosen, as an index into the enum the caller built this from. */
	int32 GetChosenIndex() const
	{
		return Options.IndexOfByKey(Chosen);
	}
};

static TSharedRef<SWidget> MakeChoiceWidget(const TSharedRef<FNameChoice>& InChoice)
{
	return SNew(SComboBox<TSharedPtr<FString>>)
		.OptionsSource(&InChoice->Options)
		.InitiallySelectedItem(InChoice->Chosen)
		.OnGenerateWidget_Lambda([](TSharedPtr<FString> InOption)
		{
			return SNew(STextBlock).Text(FText::FromString(*InOption));
		})
		.OnSelectionChanged_Lambda([InChoice](TSharedPtr<FString> InOption, ESelectInfo::Type)
		{
			// Ignored when the list is closing without a pick, which hands back nothing rather than the current choice.
			if (InOption)
			{
				InChoice->Chosen = InOption;
			}
		})
		[
			SNew(STextBlock).Text_Lambda([InChoice]
			{
				return InChoice->Chosen ? FText::FromString(*InChoice->Chosen) : FText::GetEmpty();
			})
		];
}

/** One labelled row of the generative dialog, so that the rows line up without each one saying how. */
static TSharedRef<SWidget> MakeLabelledRow(const FText& InLabel, const TSharedRef<SWidget>& InContent)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 8.0f, 0.0f)
		[
			SNew(SBox)
			.MinDesiredWidth(90.0f)
			[
				SNew(STextBlock).Text(InLabel)
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		[
			InContent
		];
}

/** Which of the two generative entries the dialog is being shown for, since only one of them chooses a kind of edit. */
enum class EGenerativeWork : uint8
{
	Creation,
	Edit
};

/** What the generative dialog collected. @see PromptForGenerativeInput */
struct FGenerativeInput
{
	FString Description;

	/** Unset where the user turned the prompt off, which is a legal thing to record and otherwise unreachable from here. */
	TOptional<AssetProvenance::FPrompt> Prompt;

	/** Unset on the same terms: a model we cannot identify is still a model. */
	TOptional<AssetProvenance::FAIUsageDisclosure> Disclosure;

	/** Meaningless for a creation, which always states that a model produced the whole thing. */
	AssetProvenance::EGenerativeEditType EditType = AssetProvenance::EGenerativeEditType::AlteredExistingContent;
};

/**
 * @return The names of the oversight levels, in the enum's own order so an index into one indexes the other.
 *
 * Unstated is offered rather than hidden. It is what a disclosure from another tool may say, so it is a case worth being
 * able to produce from here - the manifest then names the model and leaves the level out entirely.
 */
static TArray<const TCHAR*> GetHumanOversightLevelNames()
{
	static_assert(static_cast<int32>(AssetProvenance::EHumanOversightLevel::Count) == 4, "EHumanOversightLevel gained a value; name it below.");
	return { TEXT("Not stated"), TEXT("Fully autonomous"), TEXT("Prompt guided"), TEXT("Human validated") };
}

/** @return The names of the generative edit types, in the enum's own order. */
static TArray<const TCHAR*> GetGenerativeEditTypeNames()
{
	static_assert(static_cast<int32>(AssetProvenance::EGenerativeEditType::Count) == 3, "EGenerativeEditType gained a value; name it below.");
	return { TEXT("Altered existing content"), TEXT("Regenerated the whole output"), TEXT("Generated an element and combined it in") };
}

/**
 * Asks for everything a generative action can record, and hands back what the user settled on.
 *
 * Every field starts filled in, so that testing a path costs one click. What is typed here is published with the asset -
 * the prompt especially - which is worth remembering even for made-up values.
 *
 * @return What to record, or unset if the user cancelled.
 */
static TOptional<FGenerativeInput> PromptForGenerativeInput(EGenerativeWork InWork)
{
	const TSharedRef<SEditableTextBox> DescriptionBox = SNew(SEditableTextBox)
		.Text(LOCTEXT("Generative.DescriptionDefault", "Recoloured the roof material"))
		.MinDesiredWidth(360.0f);
	const TSharedRef<SEditableTextBox> PromptBox = SNew(SEditableTextBox)
		.Text(LOCTEXT("Generative.PromptDefault", "a pirate with a bird on their shoulder"))
		.MinDesiredWidth(360.0f);
	const TSharedRef<SEditableTextBox> ModelNameBox = SNew(SEditableTextBox)
		.Text(LOCTEXT("Generative.ModelNameDefault", "Example Model"))
		.MinDesiredWidth(360.0f);
	const TSharedRef<SEditableTextBox> ModelIdBox = SNew(SEditableTextBox)
		.Text(LOCTEXT("Generative.ModelIdDefault", "pkg:example/model@1"))
		.MinDesiredWidth(360.0f);

	const TSharedRef<SCheckBox> RecordPromptBox = SNew(SCheckBox).IsChecked(ECheckBoxState::Checked);
	const TSharedRef<SCheckBox> DiscloseModelBox = SNew(SCheckBox).IsChecked(ECheckBoxState::Checked);

	// Prompt guided rather than the first value, because that is what driving a model from a prompt typed here amounts to.
	const TSharedRef<FNameChoice> Oversight = MakeShared<FNameChoice>(GetHumanOversightLevelNames());
	Oversight->Chosen = Oversight->Options[static_cast<int32>(AssetProvenance::EHumanOversightLevel::PromptGuided)];
	const TSharedRef<FNameChoice> EditType = MakeShared<FNameChoice>(GetGenerativeEditTypeNames());

	const TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
	const auto AddRow = [&Rows](const TSharedRef<SWidget>& InRow)
	{
		Rows->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)[ InRow ];
	};

	AddRow(MakeLabelledRow(LOCTEXT("Generative.Description", "Description"), DescriptionBox));
	AddRow(MakeLabelledRow(LOCTEXT("Generative.RecordPrompt", "Record prompt"), RecordPromptBox));
	AddRow(MakeLabelledRow(LOCTEXT("Generative.Prompt", "Prompt"), PromptBox));
	AddRow(MakeLabelledRow(LOCTEXT("Generative.DiscloseModel", "Disclose model"), DiscloseModelBox));
	AddRow(MakeLabelledRow(LOCTEXT("Generative.ModelName", "Model name"), ModelNameBox));
	AddRow(MakeLabelledRow(LOCTEXT("Generative.ModelId", "Model identifier"), ModelIdBox));
	AddRow(MakeLabelledRow(LOCTEXT("Generative.Oversight", "Human oversight"), MakeChoiceWidget(Oversight)));

	// A creation states that a model produced the whole asset and has no other option, so there is nothing to choose.
	if (InWork == EGenerativeWork::Edit)
	{
		AddRow(MakeLabelledRow(LOCTEXT("Generative.EditType", "What it produced"), MakeChoiceWidget(EditType)));
	}

	const TSharedRef<SCustomDialog> Dialog = SNew(SCustomDialog)
		.Title(InWork == EGenerativeWork::Edit
			? LOCTEXT("Generative.EditTitle", "Describe the generative edit")
			: LOCTEXT("Generative.CreationTitle", "Describe the generative creation"))
		.Content()
		[
			Rows
		]
		// Without this the confirm button takes focus, and the user has to click into the box before they can type.
		.GetWidgetToFocusOnActivate(FGetFocusWidget::CreateLambda([DescriptionBox]
		{
			return TSharedPtr<SWidget>(DescriptionBox);
		}))
		.Buttons({
			SCustomDialog::FButton(LOCTEXT("Generative.Confirm", "OK"))
				.SetPrimary(true)
				.SetButtonRole(SCustomDialog::EButtonRole::Confirm),
			SCustomDialog::FButton(LOCTEXT("Generative.Cancel", "Cancel"))
				.SetButtonRole(SCustomDialog::EButtonRole::Cancel)
		});

	// ShowModal hands back the index of the button that was pressed, and INDEX_NONE when the window was closed or the
	// editor is running unattended. Only the confirm button, which is the first one, goes ahead.
	constexpr int32 ConfirmButtonIndex = 0;
	if (Dialog->ShowModal() != ConfirmButtonIndex)
	{
		return {};
	}

	FGenerativeInput Input;
	Input.Description = DescriptionBox->GetText().ToString().TrimStartAndEnd();

	// An empty prompt is the same as none: recording one would say a prompt was used and then refuse to say what it was.
	const FString PromptText = PromptBox->GetText().ToString().TrimStartAndEnd();
	if (RecordPromptBox->IsChecked() && !PromptText.IsEmpty())
	{
		Input.Prompt = AssetProvenance::FPrompt(PromptText);
	}

	if (DiscloseModelBox->IsChecked())
	{
		AssetProvenance::FAIModelInfo Model;
		Model.ModelName = ModelNameBox->GetText().ToString().TrimStartAndEnd();
		Model.ModelIdentifier = ModelIdBox->GetText().ToString().TrimStartAndEnd();
		Input.Disclosure = AssetProvenance::FAIUsageDisclosure(
			MoveTemp(Model), static_cast<AssetProvenance::EHumanOversightLevel>(Oversight->GetChosenIndex()));
	}

	Input.EditType = static_cast<AssetProvenance::EGenerativeEditType>(EditType->GetChosenIndex());
	return Input;
}

static void ExecuteCreateNewGenerativeManifest(FAssetData InAsset)
{
	// Asked for up front rather than inside the creation, which only runs once the asset is known to carry no provenance:
	// filling a form in and then being told the asset was the wrong one is the worse order.
	const TOptional<FGenerativeInput> Input = PromptForGenerativeInput(EGenerativeWork::Creation);
	if (!Input)
	{
		return;
	}

	ExecuteCreateNewManifest(InAsset, [&Input](AssetProvenance::IProvenanceStandard& InStandard)
	{
		return InStandard.CreateNewByAI(
			[&Input](AssetProvenance::IActionBuilder& InBuilder)
			{
				InBuilder.SetDescription(Input->Description).SetTimeToNow();
			},
			Input->Disclosure,
			Input->Prompt);
	});
}

/**
 * Asks for a description and records an edit however the caller wants it recorded.
 *
 * @param InRecord Records the edit against the asset's working manifest. Hands back false when it could not.
 */
static void ExecuteAddEdit(
	FAssetData InAsset,
	TFunctionRef<bool(AssetProvenance::IManifestBuilder&, const FString&)> InRecord)
{
	// Asked for before the prompt, so that an asset with no provenance says so instead of making the user type a description first.
	AssetProvenance::FUnrealAssetEditScopePtr Edit;
	UObject* const Asset = LoadAssetAndBeginEdit(InAsset, Edit);
	if (!Asset)
	{
		return;
	}

	const TOptional<FString> Description = PromptForEditDescription();
	if (!Description)
	{
		// Closing without having recorded anything writes nothing back, so cancelling here really does cancel.
		return;
	}

	if (!InRecord(Edit->EditWorkingManifest(), *Description))
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::Format(
			LOCTEXT("Error.AddEditedAction.GenericError", "The edit could not be recorded into '{0}'. See the log for details."),
			FText::FromName(InAsset.PackageName)));
		return;
	}

	UE_LOGF(LogAssetProvenanceUI, Log, "Recorded an edit of '%ls': %ls", *Asset->GetPathName(), **Description);
}

static void ExecuteAddHumanEdit(FAssetData InAsset, AssetProvenance::EHumanEditType InEditType)
{
	ExecuteAddEdit(InAsset, [InEditType](AssetProvenance::IManifestBuilder& InBuilder, const FString& InDescription)
	{
		// Stamped with the current time, because driving this menu by hand is what is happening right now. Nothing
		// validates that or the edit type, so they are worth only as much as the signature that ends up over them.
		return InBuilder.AddEditByHuman(
			[&InDescription](AssetProvenance::IActionMetaDataBuilder& InMetaData)
			{
				InMetaData.SetDescription(InDescription).SetTimeToNow();
			},
			InEditType);
	});
}

static void ExecuteAddGenerativeEdit(FAssetData InAsset)
{
	// Asked for before the dialog, so that an asset with no provenance says so instead of making the user fill a form first.
	AssetProvenance::FUnrealAssetEditScopePtr Edit;
	UObject* const Asset = LoadAssetAndBeginEdit(InAsset, Edit);
	if (!Asset)
	{
		return;
	}

	const TOptional<FGenerativeInput> Input = PromptForGenerativeInput(EGenerativeWork::Edit);
	if (!Input)
	{
		return;
	}

	const bool bRecorded = Edit->EditWorkingManifest().AddEditByAI(
		[&Input](AssetProvenance::IActionMetaDataBuilder& InMetaData)
		{
			InMetaData.SetDescription(Input->Description).SetTimeToNow();
		},
		Input->EditType,
		Input->Disclosure,
		Input->Prompt);
	if (!bRecorded)
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::Format(
			LOCTEXT("Error.AddEditedAction.GenericError", "The edit could not be recorded into '{0}'. See the log for details."),
			FText::FromName(InAsset.PackageName)));
		return;
	}

	UE_LOGF(LogAssetProvenanceUI, Log, "Recorded a generative edit of '%ls': %ls", *Asset->GetPathName(), *Input->Description);
}

static void LogRecordedAssetInfo(const UObject& InAsset, const AssetProvenance::IUnrealManifestReader& InManifestReader)
{
	const TOptional<AssetProvenance::FUnrealAssetInfo> AssetInfo = InManifestReader.GetUnrealAssetInfo();
	if (!AssetInfo)
	{
		// Expected of anything imported before this was recorded, and of an asset whose import captured no working store.
		// Which of those it is, and whether the record was simply unreadable, is in the log above.
		UE_LOGF(LogAssetProvenanceUI, Log, "It does not say which Unreal asset it is about.");
		return;
	}

	UE_LOGF(LogAssetProvenanceUI, Log, "It says it is about '%ls'.", *AssetInfo->AssetPath.ToString());

	// Worth pointing out because nothing else will: the path is a statement we signed, and no part of validation checks
	// it against the package the manifest actually sits in. A mismatch means the manifest predates a rename, or was
	// recorded against a different asset entirely.
	const FSoftObjectPath ActualPath(&InAsset);
	if (AssetInfo->AssetPath != ActualPath)
	{
		UE_LOGF(LogAssetProvenanceUI, Warning, "That is not where it is stored, which is '%ls'.", *ActualPath.ToString());
	}
}

using ELogDetail = ProvenanceDescribeUtils::EActionDetail;
using ProvenanceDescribeUtils::GetManifestDisplayName;

/** Writes one described action, and its detail lines when they were asked for. */
static void LogActionText(const ProvenanceDescribeUtils::FActionText& InText)
{
	UE_LOGF(LogAssetProvenanceUI, Log, "    %ls%ls%ls", *InText.Kind, InText.Summary.IsEmpty() ? TEXT("") : TEXT(" - "), *InText.Summary);

	for (const FString& DetailLine : InText.Detail)
	{
		UE_LOGF(LogAssetProvenanceUI, Log, "      %ls", *DetailLine);
	}
}

/** Writes what the manifest says was done, from what the standard alone defines. */
static void LogGenericActions(const AssetProvenance::IGenericManifestReader& InReader, ELogDetail InDetail)
{
	const int32 NumActions = InReader.NumActions();
	if (NumActions == 0)
	{
		UE_LOGF(LogAssetProvenanceUI, Log, "    (nothing recorded)");
	}

	for (int32 Index = 0; Index < NumActions; ++Index)
	{
		LogActionText(ProvenanceDescribeUtils::DescribeGenericAction(InReader, Index, InDetail));
	}

	for (const FString& DisclosureLine : ProvenanceDescribeUtils::DescribeDisclosures(InReader))
	{
		UE_LOGF(LogAssetProvenanceUI, Log, "    %ls", *DisclosureLine);
	}
}

/** Writes what an Unreal manifest says was done, knowing what Unreal meant by it. */
static void LogUnrealActions(const AssetProvenance::IUnrealManifestReader& InReader, ELogDetail InDetail)
{
	const int32 NumActions = InReader.NumActions();
	if (NumActions == 0)
	{
		UE_LOGF(LogAssetProvenanceUI, Log, "    (nothing recorded)");
		return;
	}

	for (int32 Index = 0; Index < NumActions; ++Index)
	{
		LogActionText(ProvenanceDescribeUtils::DescribeUnrealAction(InReader, Index, InDetail));
	}
}

static void LogManifestActions(const AssetProvenance::IProvenanceReader& InProvenanceReader, ELogDetail InDetail)
{
	const int32 NumManifests = InProvenanceReader.NumManifests();
	if (NumManifests == 0)
	{
		// An asset whose import captured nothing. Ordinary, and the reason nothing can be signed into it either.
		UE_LOGF(LogAssetProvenanceUI, Log, "  It carries no manifests at all.");
		return;
	}

	// Asked once rather than compared per manifest, since answering it costs a read of the asset's provenance data.
	const int32 ActiveManifestIndex = InProvenanceReader.GetActiveManifestIndex();

	for (int32 Index = 0; Index < NumManifests; ++Index)
	{
		const AssetProvenance::IGenericManifestReader* const GenericReader = InProvenanceReader.GetGenericManifestReader(Index);
		if (!GenericReader)
		{
			// Worth reporting rather than skipping: the count and the manifests disagree, which should not happen.
			UE_LOGF(LogAssetProvenanceUI, Warning, "  Manifest %d of %d could not be read.", Index + 1, NumManifests);
			continue;
		}

		// Which version this one continues, so the list reads as a history rather than a set. Numbered the same way as the
		// headings, and left off entirely where there is nothing to point at.
		const int32 ParentIndex = InProvenanceReader.GetParentManifestIndex(Index);
		const FString ContinuesText = ParentIndex == INDEX_NONE
			? FString()
			: FString::Printf(TEXT(", continuing %d"), ParentIndex + 1);

		// Said of every manifest rather than only where it changes the output, because it explains the output: a manifest
		// from elsewhere is read through the standard alone, and what is missing from its lines is missing because of that
		// rather than because it was never recorded.
		const bool bIsUnreal = InProvenanceReader.IsUnrealGeneratedManifest(Index);

		// Marking the active one is what makes the list readable: it is the version being built, and every other entry is
		// history relative to it.
		UE_LOGF(LogAssetProvenanceUI, Log, "  Manifest %d of %d - '%ls'%ls%ls [%ls]:",
			Index + 1, NumManifests, *GetManifestDisplayName(*GenericReader),
			Index == ActiveManifestIndex ? TEXT(" (active)") : TEXT(""), *ContinuesText,
			bIsUnreal ? TEXT("written by Unreal") : TEXT("written elsewhere"));

		// The richer reader only where the detailed view was asked for. The summary stays the same for every manifest on
		// purpose, so that two of them can be compared line for line.
		const AssetProvenance::IUnrealManifestReader* const UnrealReader = bIsUnreal && InDetail == ELogDetail::ActionsAndIngredients
			? InProvenanceReader.GetUnrealManifestReader(Index)
			: nullptr;
		if (UnrealReader)
		{
			LogUnrealActions(*UnrealReader, InDetail);
			continue;
		}

		LogGenericActions(*GenericReader, InDetail);
	}

	if (ActiveManifestIndex == INDEX_NONE)
	{
		// Says something real: the provenance names no version as the one being built, so it is malformed and none of
		// what is above can be placed relative to the others.
		UE_LOGF(LogAssetProvenanceUI, Warning, "  None of them is the version being built, which should not be possible.");
	}
}

static void ExecuteLogManifestActions(FAssetData InAsset, ELogDetail InDetail)
{
	TSharedPtr<AssetProvenance::IUnrealAssetProvenance> Provenance;
	const UObject* const Asset = LoadAssetAndFindProvenance(InAsset, Provenance);
	if (!Asset)
	{
		return;
	}

	UE_LOGF(LogAssetProvenanceUI, Log, "Everything '%ls' records as having been done to it:", *Asset->GetPathName());
	LogManifestActions(Provenance->GetReader(), InDetail);
}

static void ExecuteLogAssetInfo(FAssetData InAsset)
{
	TSharedPtr<AssetProvenance::IUnrealAssetProvenance> Provenance;
	const UObject* const Asset = LoadAssetAndFindProvenance(InAsset, Provenance);
	if (!Asset)
	{
		return;
	}

	const AssetProvenance::IUnrealManifestReader* const ManifestReader = Provenance->ReadWorkingManifest();
	if (!ManifestReader)
	{
		// Expected of an asset whose import captured no working store: it carries provenance data with no manifest in it.
		UE_LOGF(LogAssetProvenanceUI, Log, "'%ls' carries %ls provenance data with no work-in-progress manifest in it.",
			*Asset->GetPathName(), *Provenance->GetStandardIdentifier().ToString());
		return;
	}

	const TOptional<FEngineVersion> EngineVersion = ManifestReader->GetEngineVersion();
	const FString EngineVersionText = EngineVersion ? EngineVersion->ToString() : TEXT("(unrecorded)");
	UE_LOGF(LogAssetProvenanceUI, Log, "'%ls' carries a %ls manifest, started by Unreal Engine %ls.",
		*Asset->GetPathName(), *Provenance->GetStandardIdentifier().ToString(), *EngineVersionText);

	// What was done to it is Log Manifest Actions' business, which covers every manifest rather than only this one.
	LogRecordedAssetInfo(*Asset, *ManifestReader);
}

/** One entry per way an asset can have come to be, since a creation has to state which and there is no sensible default. */
static void PopulateCreateNewManifestSubMenu(UToolMenu* InMenu, FAssetData InAsset)
{
	FToolMenuSection& Section = InMenu->FindOrAddSection(TEXT("CreationTypes"));
	for (int32 Index = 0; Index < static_cast<int32>(AssetProvenance::ECreationSourceType::Count); ++Index)
	{
		const AssetProvenance::ECreationSourceType SourceType = static_cast<AssetProvenance::ECreationSourceType>(Index);
		const FText SourceTypeText = GetCreationSourceTypeText(SourceType);
		Section.AddMenuEntry(
			FName(*FString::Printf(TEXT("CreationType_%d"), Index)),
			SourceTypeText,
			FText::Format(LOCTEXT("CreateNewManifest.EntryTooltip", "Starts provenance data recording that this asset was created here, by {0}."), SourceTypeText),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateStatic(&ExecuteCreateNewManifestOfType, InAsset, SourceType)));
	}
}

/** One entry per way an ingredient can have been placed, so that every value can be produced for testing. */
static void PopulatePlaceIngredientSubMenu(UToolMenu* InMenu, FAssetData InAsset)
{
	FToolMenuSection& Section = InMenu->FindOrAddSection(TEXT("PlacedSourceTypes"));
	for (int32 Index = 0; Index < static_cast<int32>(AssetProvenance::EPlacedSourceType::Count); ++Index)
	{
		const AssetProvenance::EPlacedSourceType SourceType = static_cast<AssetProvenance::EPlacedSourceType>(Index);
		const FText SourceTypeText = GetPlacedSourceTypeText(SourceType);
		Section.AddMenuEntry(
			FName(*FString::Printf(TEXT("PlacedSourceType_%d"), Index)),
			SourceTypeText,
			FText::Format(LOCTEXT("PlaceIngredient.EntryTooltip", "Records another asset as placed into this one's content, by {0}."), SourceTypeText),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateStatic(&ExecutePlaceIngredient, InAsset, SourceType)));
	}
}

/** One entry per way a person can have edited the asset without a model. The generative case has an entry of its own. */
static void PopulateAddEditSubMenu(UToolMenu* InMenu, FAssetData InAsset)
{
	FToolMenuSection& Section = InMenu->FindOrAddSection(TEXT("HumanEditTypes"));
	for (int32 Index = 0; Index < static_cast<int32>(AssetProvenance::EHumanEditType::Count); ++Index)
	{
		const AssetProvenance::EHumanEditType EditType = static_cast<AssetProvenance::EHumanEditType>(Index);
		const FText EditTypeText = GetHumanEditTypeText(EditType);
		Section.AddMenuEntry(
			FName(*FString::Printf(TEXT("HumanEditType_%d"), Index)),
			EditTypeText,
			FText::Format(LOCTEXT("AddEdit.EntryTooltip", "Records that this asset was edited by {0}, with a description of what was done."), EditTypeText),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateStatic(&ExecuteAddHumanEdit, InAsset, EditType)));
	}
}

/**
 * Everything the menu can do to an asset, grouped in the order an asset's life happens in.
 *
 * Grouped rather than listed, because the entries do very different things: one group starts provenance, one adds to it,
 * one shows what is there, and one turns it into something signed. Reading down the menu reads as the lifecycle.
 *
 * Every entry is always shown. Telling whether one applies means loading and deserializing the asset's provenance, which
 * is far too much to do while building a menu, and each entry's own error dialog says so for free.
 */
static void PopulateProvenanceTestSubMenu(UToolMenu* InMenu, FAssetData InAsset)
{
	FToolMenuSection& CreationSection = InMenu->FindOrAddSection(TEXT("Creation"), LOCTEXT("Section.Creation", "Creation"));

	CreationSection.AddSubMenu(
		TEXT("CreateNewManifest"),
		LOCTEXT("CreateNewManifest", "Create New Manifest"),
		LOCTEXT("CreateNewManifest.Tooltip", "Starts provenance data for this asset as one authored in Unreal, recording that it was created here and how. Only works on an asset that carries no provenance data yet."),
		FNewToolMenuDelegate::CreateStatic(&PopulateCreateNewManifestSubMenu, InAsset));

	CreationSection.AddMenuEntry(
		TEXT("CreateNewGenerativeManifest"),
		LOCTEXT("CreateNewGenerativeManifest", "Create By Generative AI..."),
		LOCTEXT("CreateNewGenerativeManifest.Tooltip", "Starts provenance data recording that a generative model created this asset, asking for the prompt and what to disclose about the model. Only works on an asset that carries no provenance data yet."),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateStatic(&ExecuteCreateNewGenerativeManifest, InAsset)));

	CreationSection.AddMenuEntry(
		TEXT("Import"),
		LOCTEXT("Import", "Import"),
		LOCTEXT("Import.Tooltip", "Reads provenance data from a file on disk and attaches it to this asset."),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateStatic(&ExecuteImport, InAsset)));

	CreationSection.AddMenuEntry(
		TEXT("ImportWithSidecar"),
		LOCTEXT("ImportWithSidecar", "Import With Sidecar"),
		LOCTEXT("ImportWithSidecar.Tooltip", "Reads provenance data from a sidecar file describing a content file on disk and attaches it to this asset. Asks for the content file first, then the sidecar."),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateStatic(&ExecuteImportWithSidecar, InAsset)));

	FToolMenuSection& EditingSection = InMenu->FindOrAddSection(TEXT("Editing"), LOCTEXT("Section.Editing", "Editing"));

	EditingSection.AddSubMenu(
		TEXT("PlaceIngredient"),
		LOCTEXT("PlaceIngredient", "Place Ingredient"),
		LOCTEXT("PlaceIngredient.Tooltip", "Records another asset as an ingredient of this one, saying that this asset is composed of it and that it was placed into the content. If that asset has unsigned edits of its own, it is signed and saved first so that there is a fixed version to reference."),
		FNewToolMenuDelegate::CreateStatic(&PopulatePlaceIngredientSubMenu, InAsset));

	EditingSection.AddMenuEntry(
		TEXT("AddIngredientFromFile"),
		LOCTEXT("AddIngredientFromFile", "Add Ingredient From File"),
		LOCTEXT("AddIngredientFromFile.Tooltip", "Asks for a file on disk and records it as an ingredient of this asset, placed into its content by a person. The file's own content is what is recorded, so nothing has to be signed first, and whatever provenance the file carries is carried forward with it."),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateStatic(&ExecuteAddIngredientFromFile, InAsset)));

	EditingSection.AddSubMenu(
		TEXT("AddEdit"),
		LOCTEXT("AddEdit", "Add Edit"),
		LOCTEXT("AddEdit.Tooltip", "Records that this asset was edited without a generative model, with a description of what was done."),
		FNewToolMenuDelegate::CreateStatic(&PopulateAddEditSubMenu, InAsset));

	EditingSection.AddMenuEntry(
		TEXT("AddGenerativeEdit"),
		LOCTEXT("AddGenerativeEdit", "Add Generative Edit..."),
		LOCTEXT("AddGenerativeEdit.Tooltip", "Records that a generative model altered this asset, asking for the prompt, what to disclose about the model, and how much of the result the model produced."),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateStatic(&ExecuteAddGenerativeEdit, InAsset)));

	EditingSection.AddMenuEntry(
		TEXT("SetThumbnail"),
		LOCTEXT("SetThumbnail", "Set Thumbnail"),
		LOCTEXT("SetThumbnail.Tooltip", "Records what this asset looks like into its work-in-progress manifest, so that a viewer shows the asset rather than a blank tile. Uses the thumbnail Unreal already holds and does not render one. Nothing else records one - an asset signed without this shows as a blank tile - and a signature spends it, so each version has to be told again."),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateStatic(&ExecuteSetThumbnail, InAsset)));

	FToolMenuSection& InspectingSection = InMenu->FindOrAddSection(TEXT("Inspecting"), LOCTEXT("Section.Inspecting", "Inspecting"));

	InspectingSection.AddMenuEntry(
		TEXT("LogAssetInfo"),
		LOCTEXT("LogAssetInfo", "Log Asset Info"),
		LOCTEXT("LogAssetInfo.Tooltip", "Writes what this asset's work-in-progress manifest says about the asset itself to the output log: which asset it claims to be about, and which engine build started it."),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateStatic(&ExecuteLogAssetInfo, InAsset)));

	InspectingSection.AddMenuEntry(
		TEXT("LogManifestActions"),
		LOCTEXT("LogManifestActions", "Log Manifest Actions"),
		LOCTEXT("LogManifestActions.Tooltip", "Writes everything recorded as having been done to this asset to the output log: the actions in each signed manifest behind it, and then those in its work-in-progress manifest."),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateStatic(&ExecuteLogManifestActions, InAsset, ELogDetail::Actions)));

	InspectingSection.AddMenuEntry(
		TEXT("LogManifestActionsDetailed"),
		LOCTEXT("LogManifestActionsDetailed", "Log Manifest Actions (Detailed)"),
		LOCTEXT("LogManifestActionsDetailed.Tooltip", "The same, plus the ingredients each action names - what was placed into the asset, and what was fed to a model."),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateStatic(&ExecuteLogManifestActions, InAsset, ELogDetail::ActionsAndIngredients)));

	FToolMenuSection& PublishingSection = InMenu->FindOrAddSection(TEXT("Publishing"), LOCTEXT("Section.Publishing", "Publishing"));

	PublishingSection.AddMenuEntry(
		TEXT("SignUasset"),
		LOCTEXT("SignUasset", "Sign .uasset"),
		LOCTEXT("SignUasset.Tooltip", "Signs this asset's provenance data into its own .uasset, bound to the package's own bytes, and starts a fresh work-in-progress manifest continuing from it."),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateStatic(&ExecuteSignUasset, InAsset)));

	PublishingSection.AddMenuEntry(
		TEXT("Export"),
		LOCTEXT("Export", "Export"),
		LOCTEXT("Export.Tooltip", "Signs this asset's provenance data into a copy of a file on disk, written beside it as the original's name plus '_provenance'. Overwrites that copy if it already exists."),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateStatic(&ExecuteExport, InAsset)));

	PublishingSection.AddMenuEntry(
		TEXT("ExportToSidecar"),
		LOCTEXT("ExportToSidecar", "Export To Sidecar"),
		LOCTEXT("ExportToSidecar.Tooltip", "Signs this asset's provenance data against a file on disk and writes the manifest beside it, named after the file with the standard's sidecar extension. Leaves the file itself untouched and overwrites an existing sidecar."),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateStatic(&ExecuteExportToSidecar, InAsset)));
}

static void PopulateProvenanceSection(UToolMenu* InMenu)
{
	if (!CVarEnableTestContextActions.GetValueOnGameThread())
	{
		return;
	}

	const UContentBrowserAssetContextMenuContext* const Context = InMenu->FindContext<UContentBrowserAssetContextMenuContext>();
	// Every entry writes to the asset it was invoked on, and the provenance API works on one asset at a time, so a
	// multi-selection has nothing to offer here.
	if (!Context || !Context->bCanBeModified || Context->SelectedAssets.Num() != 1)
	{
		return;
	}

	FToolMenuSection& Section = InMenu->FindOrAddSection(TEXT("Provenance"), LOCTEXT("Provenance", "Provenance"));
	Section.AddSubMenu(
		TEXT("ProvenanceTest"),
		LOCTEXT("ProvenanceTest", "Provenance Test"),
		LOCTEXT("ProvenanceTest.Tooltip", "Drives the provenance API by hand, for testing it without an importer in place."),
		FNewToolMenuDelegate::CreateStatic(&PopulateProvenanceTestSubMenu, Context->SelectedAssets[0]));
}
}

namespace UE::AssetProvenanceUI
{
FProvenanceTestContextMenuManager::FProvenanceTestContextMenuManager()
{
	// Fires immediately if UToolMenus is already up, so this works no matter which loading phase we are in.
	UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FProvenanceTestContextMenuManager::RegisterMenus));
}

FProvenanceTestContextMenuManager::~FProvenanceTestContextMenuManager()
{
	UToolMenus::UnRegisterStartupCallback(this);
	UToolMenus::UnregisterOwner(ProvenanceTestMenuDetail::MenuOwnerName);
}

void FProvenanceTestContextMenuManager::RegisterMenus()
{
	UToolMenus* const ToolMenus = UToolMenus::Get();
	UToolMenu* const AssetContextMenu = ToolMenus ? ToolMenus->ExtendMenu(TEXT("ContentBrowser.AssetContextMenu")) : nullptr;
	if (!AssetContextMenu)
	{
		return;
	}

	const FToolMenuOwnerScoped OwnerScoped(ProvenanceTestMenuDetail::MenuOwnerName);
	AssetContextMenu->AddDynamicSection(
		TEXT("ProvenanceTest"),
		FNewToolMenuDelegate::CreateStatic(&ProvenanceTestMenuDetail::PopulateProvenanceSection));
}
}

#undef LOCTEXT_NAMESPACE
