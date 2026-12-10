// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ContextMenu/ErrorTextUtils.h"

#include "AssetRegistry/AssetData.h"
#include "Internationalization/Internationalization.h"
#include "Misc/AssertionMacros.h"
#include "Provenance/Errors/AddIngredientError.h"
#include "Provenance/Errors/AttachProvenanceError.h"
#include "Provenance/Errors/CaptureAsIngredientUnrealAssetError.h"
#include "Provenance/Errors/FindProvenanceDataError.h"
#include "Provenance/Errors/RecordThumbnailError.h"
#include "Provenance/Errors/SignAndEmbedUnrealAssetError.h"
#include "Provenance/Errors/SignToSidecarUnrealAssetError.h"
#include "Provenance/Errors/SignUnrealAssetError.h"

// Matches ProvenanceTestContextMenuManager.cpp, where these texts were first localized, so they keep their localization keys.
#define LOCTEXT_NAMESPACE "ProvenanceTestContextMenu"

namespace UE::AssetProvenanceUI::ErrorTextUtils
{
FText GetAttachErrorText(AssetProvenance::EAttachProvenanceErrorCode InErrorCode, const FString& InAssetPath)
{
	static_assert(
		static_cast<int32>(AssetProvenance::EAttachProvenanceErrorCode::Count) == 4, "EAttachProvenanceErrorCode gained a value; handle it below."
		);
	switch (InErrorCode)
	{
	case AssetProvenance::EAttachProvenanceErrorCode::AlreadyHasProvenance:
		return FText::Format(LOCTEXT("Error.Attach.AlreadyHasProvenance", "'{0}' already carries provenance data.\n\nA second lot would say the asset was created twice, so nothing was done. Pick an asset that carries none."), FText::FromString(InAssetPath));
	case AssetProvenance::EAttachProvenanceErrorCode::OwnedByAnotherObject:
		return FText::Format(LOCTEXT("Error.Attach.OwnedByAnotherObject", "Another object in the same package as '{0}' already carries that package's provenance data.\n\nA package records the history of one thing, so run this on that object instead."), FText::FromString(InAssetPath));
	case AssetProvenance::EAttachProvenanceErrorCode::NotUserDataOwner:
		return FText::Format(LOCTEXT("Error.Attach.NotUserDataOwner", "'{0}' is of a type that cannot carry asset user data, which is where provenance data is stored."), FText::FromString(InAssetPath));
	case AssetProvenance::EAttachProvenanceErrorCode::GenericError:
		return FText::Format(LOCTEXT("Error.Attach.GenericError", "Provenance data could not be attached to '{0}'. See the log for details."), FText::FromString(InAssetPath));
	default: checkNoEntry(); return FText::GetEmpty();
	}
}

FText GetFindErrorText(AssetProvenance::EFindProvenanceErrorCode InErrorCode, const FString& InAssetPath)
{
	static_assert(
		static_cast<int32>(AssetProvenance::EFindProvenanceErrorCode::Count) == 3, "EFindProvenanceErrorCode gained a value; handle it below."
		);
	switch (InErrorCode)
	{
	case AssetProvenance::EFindProvenanceErrorCode::NoProvenance:
		return FText::Format(LOCTEXT("Error.Find.NoProvenance", "'{0}' does not carry any provenance data yet.\n\nRun Provenance Test > Import on it first."), FText::FromString(InAssetPath));
	case AssetProvenance::EFindProvenanceErrorCode::OwnedByAnotherObject:
		return FText::Format(LOCTEXT("Error.Find.OwnedByAnotherObject", "Another object in the same package as '{0}' carries that package's provenance data.\n\nA package records the history of one thing, so run this on that object instead."), FText::FromString(InAssetPath));
	case AssetProvenance::EFindProvenanceErrorCode::GenericError:
		return FText::Format(LOCTEXT("Error.Find.GenericError", "The provenance data attached to '{0}' could not be read. See the log for details."), FText::FromString(InAssetPath));
	default: checkNoEntry(); return FText::GetEmpty();
	}
}

FText GetSignAndEmbedErrorText(AssetProvenance::ESignAndEmbedUnrealAssetErrorCode InErrorCode, const FString& InDestinationPath)
{
	static_assert(
		static_cast<int32>(AssetProvenance::ESignAndEmbedUnrealAssetErrorCode::Count) == 11,
		"ESignAndEmbedUnrealAssetErrorCode gained a value; handle it below."
		);
	switch (InErrorCode)
	{
	case AssetProvenance::ESignAndEmbedUnrealAssetErrorCode::NoProvenance:
		return LOCTEXT("Error.SignAndEmbed.NoProvenance", "This asset carries provenance data but no work-in-progress manifest to sign.\n\nIt was imported before those were captured, or the capture failed. Import it again.");
	case AssetProvenance::ESignAndEmbedUnrealAssetErrorCode::NothingToSign:
		return LOCTEXT("Error.SignAndEmbed.NothingToSign", "Nothing has been recorded into this asset since it was last signed, so a new manifest would say nothing.\n\nRun Provenance Test > Add Edit or Add Ingredient on it first.");
	case AssetProvenance::ESignAndEmbedUnrealAssetErrorCode::SigningNotConfigured:
		return LOCTEXT("Error.SignAndEmbed.SigningNotConfigured", "The signing credentials are missing or could not be read.\n\nSet them under Editor Preferences > Plugins > Provenance C2PA.");
	case AssetProvenance::ESignAndEmbedUnrealAssetErrorCode::IoError:
		return FText::Format(LOCTEXT("Error.SignAndEmbed.IoError", "'{0}' could not be written."), FText::FromString(InDestinationPath));
	case AssetProvenance::ESignAndEmbedUnrealAssetErrorCode::SourceControlRefused:
		return FText::Format(LOCTEXT("Error.SignAndEmbed.SourceControlRefused", "Revision control would not check out '{0}', so nothing was signed into it and the asset is untouched.\n\nSomebody else may hold it, or it may be out of date. See the log for what the provider said."), FText::FromString(InDestinationPath));
	case AssetProvenance::ESignAndEmbedUnrealAssetErrorCode::SensitiveDataNotStorable:
		return LOCTEXT("Error.SignAndEmbed.SensitiveDataNotStorable", "This asset's provenance holds sensitive data, such as AI prompts, and no storage service is set up for it.\n\nChoose a storage service in the Provenance settings, or set them to drop sensitive data.");
	case AssetProvenance::ESignAndEmbedUnrealAssetErrorCode::SensitiveDataServiceNotRegistered:
		return LOCTEXT("Error.SignAndEmbed.SensitiveDataServiceNotRegistered", "This asset's provenance holds sensitive data, such as AI prompts, and the storage service chosen for it in the Provenance settings is not loaded.\n\nEnable the plugin that provides it, or choose another storage service.");
	case AssetProvenance::ESignAndEmbedUnrealAssetErrorCode::SensitiveDataStoreFailed:
		return FText::Format(LOCTEXT("Error.SignAndEmbed.SensitiveDataStoreFailed", "The storage service could not store this asset's sensitive provenance data, so '{0}' was not written. See the log for what the service said."), FText::FromString(InDestinationPath));
	case AssetProvenance::ESignAndEmbedUnrealAssetErrorCode::SensitiveDataStale:
	case AssetProvenance::ESignAndEmbedUnrealAssetErrorCode::SensitiveDataRecordMissing:
		return FText::Format(LOCTEXT("Error.SignAndEmbed.SensitiveDataInconsistent", "The asset's sensitive provenance data changed while it was being signed, so '{0}' was not written. Try again."), FText::FromString(InDestinationPath));
	case AssetProvenance::ESignAndEmbedUnrealAssetErrorCode::GenericError:
		return FText::Format(LOCTEXT("Error.SignAndEmbed.GenericError", "Signing provenance data into '{0}' failed. See the log for details."), FText::FromString(InDestinationPath));
	default: checkNoEntry(); return FText::GetEmpty();
	}
}

FText GetSignToSidecarErrorText(AssetProvenance::ESignToSidecarUnrealAssetErrorCode InErrorCode, const FString& InSidecarPath)
{
	static_assert(
		static_cast<int32>(AssetProvenance::ESignToSidecarUnrealAssetErrorCode::Count) == 10,
		"ESignToSidecarUnrealAssetErrorCode gained a value; handle it below."
		);
	switch (InErrorCode)
	{
	case AssetProvenance::ESignToSidecarUnrealAssetErrorCode::NoProvenance:
		return LOCTEXT("Error.SignToSidecar.NoProvenance", "This asset has recorded nothing and continues nothing, so there is no provenance to sign.");
	case AssetProvenance::ESignToSidecarUnrealAssetErrorCode::SigningNotConfigured:
		return LOCTEXT("Error.SignToSidecar.SigningNotConfigured", "The signing credentials are missing or could not be read.\n\nSet them under Editor Preferences > Plugins > Provenance C2PA.");
	case AssetProvenance::ESignToSidecarUnrealAssetErrorCode::IoError:
		return FText::Format(LOCTEXT("Error.SignToSidecar.IoError", "'{0}' could not be written."), FText::FromString(InSidecarPath));
	case AssetProvenance::ESignToSidecarUnrealAssetErrorCode::EditInProgress:
		return LOCTEXT("Error.SignToSidecar.EditInProgress", "This asset is being edited, so what it records is not settled yet and nothing was signed.\n\nFinish the edit and try again.");
	case AssetProvenance::ESignToSidecarUnrealAssetErrorCode::SensitiveDataNotStorable:
		return LOCTEXT("Error.SignToSidecar.SensitiveDataNotStorable", "This asset's provenance holds sensitive data, such as AI prompts, and no storage service is set up for it.\n\nChoose a storage service in the Provenance settings, or set them to drop sensitive data.");
	case AssetProvenance::ESignToSidecarUnrealAssetErrorCode::SensitiveDataServiceNotRegistered:
		return LOCTEXT("Error.SignToSidecar.SensitiveDataServiceNotRegistered", "This asset's provenance holds sensitive data, such as AI prompts, and the storage service chosen for it in the Provenance settings is not loaded.\n\nEnable the plugin that provides it, or choose another storage service.");
	case AssetProvenance::ESignToSidecarUnrealAssetErrorCode::SensitiveDataStoreFailed:
		return FText::Format(LOCTEXT("Error.SignToSidecar.SensitiveDataStoreFailed", "The storage service could not store this asset's sensitive provenance data, so '{0}' was not written. See the log for what the service said."), FText::FromString(InSidecarPath));
	case AssetProvenance::ESignToSidecarUnrealAssetErrorCode::SensitiveDataStale:
	case AssetProvenance::ESignToSidecarUnrealAssetErrorCode::SensitiveDataRecordMissing:
		return FText::Format(LOCTEXT("Error.SignToSidecar.SensitiveDataInconsistent", "The asset's sensitive provenance data changed while it was being signed, so '{0}' was not written. Try again."), FText::FromString(InSidecarPath));
	case AssetProvenance::ESignToSidecarUnrealAssetErrorCode::GenericError:
		return FText::Format(LOCTEXT("Error.SignToSidecar.GenericError", "Signing provenance data into '{0}' failed. See the log for details."), FText::FromString(InSidecarPath));
	default: checkNoEntry(); return FText::GetEmpty();
	}
}

FText GetSignUnrealAssetErrorText(AssetProvenance::ESignUnrealAssetErrorCode InErrorCode, const FString& InPackagePath)
{
	static_assert(
		static_cast<int32>(AssetProvenance::ESignUnrealAssetErrorCode::Count) == 12, "ESignUnrealAssetErrorCode gained a value; handle it below."
		);
	switch (InErrorCode)
	{
	case AssetProvenance::ESignUnrealAssetErrorCode::NoProvenance:
		return LOCTEXT("Error.SignUnrealAsset.NoProvenance", "This asset carries provenance data but no work-in-progress manifest to sign.\n\nIt was imported before those were captured, or the capture failed. Import it again.");
	case AssetProvenance::ESignUnrealAssetErrorCode::NothingToSign:
		return LOCTEXT("Error.SignUnrealAsset.NothingToSign", "Nothing has been recorded into this asset since it was last signed, so a new manifest would say nothing.\n\nRun Provenance Test > Add Edit or Add Ingredient on it first.");
	case AssetProvenance::ESignUnrealAssetErrorCode::SigningNotConfigured:
		return LOCTEXT("Error.SignUnrealAsset.SigningNotConfigured", "The signing credentials are missing or could not be read.\n\nSet them under Editor Preferences > Plugins > Provenance C2PA.");
	case AssetProvenance::ESignUnrealAssetErrorCode::IoError:
		return FText::Format(LOCTEXT("Error.SignUnrealAsset.IoError", "'{0}' could not be written."), FText::FromString(InPackagePath));
	case AssetProvenance::ESignUnrealAssetErrorCode::SourceControlRefused:
		return FText::Format(LOCTEXT("Error.SignUnrealAsset.SourceControlRefused", "Revision control would not check out '{0}', so nothing was signed into it and the asset is untouched.\n\nSomebody else may hold it, or it may be out of date. See the log for what the provider said."), FText::FromString(InPackagePath));
	case AssetProvenance::ESignUnrealAssetErrorCode::Stale:
		return FText::Format(LOCTEXT("Error.SignUnrealAsset.Stale", "'{0}' was deleted or reloaded while it was being signed, so there is no package left to sign into."), FText::FromString(InPackagePath));
	case AssetProvenance::ESignUnrealAssetErrorCode::SensitiveDataNotStorable:
		return LOCTEXT("Error.SignUnrealAsset.SensitiveDataNotStorable", "This asset's provenance holds sensitive data, such as AI prompts, and no storage service is set up for it.\n\nChoose a storage service in the Provenance settings, or set them to drop sensitive data.");
	case AssetProvenance::ESignUnrealAssetErrorCode::SensitiveDataServiceNotRegistered:
		return LOCTEXT("Error.SignUnrealAsset.SensitiveDataServiceNotRegistered", "This asset's provenance holds sensitive data, such as AI prompts, and the storage service chosen for it in the Provenance settings is not loaded.\n\nEnable the plugin that provides it, or choose another storage service.");
	case AssetProvenance::ESignUnrealAssetErrorCode::SensitiveDataStoreFailed:
		return FText::Format(LOCTEXT("Error.SignUnrealAsset.SensitiveDataStoreFailed", "The storage service could not store the sensitive provenance data of '{0}', so nothing was signed and the asset is untouched. See the log for what the service said."), FText::FromString(InPackagePath));
	case AssetProvenance::ESignUnrealAssetErrorCode::SensitiveDataStale:
	case AssetProvenance::ESignUnrealAssetErrorCode::SensitiveDataRecordMissing:
		return FText::Format(LOCTEXT("Error.SignUnrealAsset.SensitiveDataInconsistent", "The sensitive provenance data of '{0}' changed while it was being signed, so nothing was signed. Try again."), FText::FromString(InPackagePath));
	case AssetProvenance::ESignUnrealAssetErrorCode::GenericError:
		return FText::Format(LOCTEXT("Error.SignUnrealAsset.GenericError", "Signing provenance data into '{0}' failed. See the log for details."), FText::FromString(InPackagePath));
	default: checkNoEntry(); return FText::GetEmpty();
	}
}

FText GetRecordThumbnailErrorText(AssetProvenance::ERecordThumbnailErrorCode InErrorCode, const FString& InAssetPath)
{
	static_assert(
		static_cast<int32>(AssetProvenance::ERecordThumbnailErrorCode::Count) == 4, "ERecordThumbnailErrorCode gained a value; handle it below."
		);
	switch (InErrorCode)
	{
	case AssetProvenance::ERecordThumbnailErrorCode::NoThumbnail:
		return FText::Format(LOCTEXT("Error.RecordThumbnail.NoThumbnail", "Unreal holds no thumbnail for '{0}', and none is rendered to fill the gap.\n\nBrowse to the asset in the content browser and save it, then try again."), FText::FromString(InAssetPath));
	case AssetProvenance::ERecordThumbnailErrorCode::Disabled:
		return LOCTEXT("Error.RecordThumbnail.Disabled", "Thumbnails are turned off for this project, so nothing was recorded.\n\nTurn them back on in Project Settings under Provenance, in the Thumbnails section.");
	case AssetProvenance::ERecordThumbnailErrorCode::TooLarge:
		return FText::Format(LOCTEXT("Error.RecordThumbnail.TooLarge", "The thumbnail of '{0}' is larger than this project allows a thumbnail to be, so nothing was recorded. See the log for its size.\n\nRaise the limit in Project Settings under Provenance, in the Thumbnails section."), FText::FromString(InAssetPath));
	case AssetProvenance::ERecordThumbnailErrorCode::GenericError:
		return FText::Format(LOCTEXT("Error.RecordThumbnail.GenericError", "The thumbnail of '{0}' could not be recorded. See the log for details."), FText::FromString(InAssetPath));
	default: checkNoEntry(); return FText::GetEmpty();
	}
}

FText GetAddIngredientErrorText(
	AssetProvenance::EAddIngredientErrorCode InErrorCode,
	const FString& InIngredientId,
	const FText& InIngredientName,
	const FAssetData& InTargetAsset
	)
{
	static_assert(
		static_cast<int32>(AssetProvenance::EAddIngredientErrorCode::Count) == 10, "EAddIngredientErrorCode gained a value; handle it below."
		);
	switch (InErrorCode)
	{
	case AssetProvenance::EAddIngredientErrorCode::InvalidId:
		return FText::Format(LOCTEXT("Error.AddIngredient.InvalidId", "'{0}' is not an identifier an ingredient can be recorded under."), FText::FromString(InIngredientId));
	case AssetProvenance::EAddIngredientErrorCode::DuplicateId:
		return FText::Format(LOCTEXT("Error.AddIngredient.DuplicateId", "'{0}' is already recorded as an ingredient of '{1}' under the identifier '{2}'.\n\nAn identifier names one ingredient, so nothing was recorded."),
			InIngredientName, FText::FromName(InTargetAsset.PackageName), FText::FromString(InIngredientId));
	case AssetProvenance::EAddIngredientErrorCode::UnknownId:
		return FText::Format(LOCTEXT("Error.AddIngredient.UnknownId", "'{0}' holds no ingredient recorded under the identifier '{1}', so nothing could be named."),
			FText::FromName(InTargetAsset.PackageName), FText::FromString(InIngredientId));
	case AssetProvenance::EAddIngredientErrorCode::NeedsManifest:
		return FText::Format(LOCTEXT("Error.AddIngredient.NeedsManifest", "'{0}' holds changes that have to be signed before it can be referenced, and signing it was not allowed or did not work. See the log for details."),
			InIngredientName);
	case AssetProvenance::EAddIngredientErrorCode::NoManifest:
		return FText::Format(LOCTEXT("Error.AddIngredient.NoManifest", "Either '{0}' or '{1}' carries no work-in-progress manifest, so the two cannot be related.\n\nRun Provenance Test > Import or Create New Manifest on it first."),
			FText::FromName(InTargetAsset.PackageName), InIngredientName);
	case AssetProvenance::EAddIngredientErrorCode::WrongStandard:
		return LOCTEXT("Error.AddIngredient.WrongStandard", "The two assets carry provenance data from different standards, and one standard cannot make sense of another's.");
	case AssetProvenance::EAddIngredientErrorCode::InvalidContent:
		return FText::Format(LOCTEXT("Error.AddIngredient.InvalidContent", "Nothing said what format '{0}' holds, and the library needs telling before it can read it as an ingredient."),
			InIngredientName);
	case AssetProvenance::EAddIngredientErrorCode::InvalidCapturedData:
		return FText::Format(LOCTEXT("Error.AddIngredient.InvalidCapturedData", "The provenance data captured from '{0}' cannot be read back, so there is nothing to record from it. Capture it again, and see the log for details."),
			InIngredientName);
	case AssetProvenance::EAddIngredientErrorCode::InvalidCustomData:
		return FText::Format(LOCTEXT("Error.AddIngredient.InvalidCustomData", "Data attached to '{0}' is keyed by something that cannot identify it in a manifest. See the log for which key."),
			InIngredientName);
	case AssetProvenance::EAddIngredientErrorCode::GenericError:
		return FText::Format(LOCTEXT("Error.AddIngredient.GenericError", "'{0}' could not be recorded as an ingredient of '{1}'. See the log for details."),
			InIngredientName, FText::FromName(InTargetAsset.PackageName));
	default: checkNoEntry(); return FText::GetEmpty();
	}
}

FText GetCaptureAsIngredientErrorText(AssetProvenance::ECaptureAsIngredientUnrealAssetErrorCode InErrorCode, const FAssetData& InIngredientAsset)
{
	static_assert(
		static_cast<int32>(AssetProvenance::ECaptureAsIngredientUnrealAssetErrorCode::Count) == 8,
		"ECaptureAsIngredientUnrealAssetErrorCode gained a value; handle it below."
		);
	switch (InErrorCode)
	{
	case AssetProvenance::ECaptureAsIngredientUnrealAssetErrorCode::NeedsManifest:
		return FText::Format(LOCTEXT("Error.Capture.NeedsManifest", "'{0}' holds changes that have to be signed before it can be referenced, and signing it was not allowed or did not work. See the log for details."),
			FText::FromName(InIngredientAsset.PackageName));
	case AssetProvenance::ECaptureAsIngredientUnrealAssetErrorCode::EditInProgress:
		return FText::Format(LOCTEXT("Error.Capture.EditInProgress", "'{0}' is being edited, so there is no settled version of it to reference.\n\nA reference names one version, and the next thing recorded into it would make that one out of date. Finish the edit and try again."),
			FText::FromName(InIngredientAsset.PackageName));
	case AssetProvenance::ECaptureAsIngredientUnrealAssetErrorCode::SensitiveDataNotStorable:
		return FText::Format(LOCTEXT("Error.Capture.SensitiveDataNotStorable", "'{0}' had to be signed before it could be referenced, and its provenance holds sensitive data no storage service is set up for.\n\nChoose a storage service in the Provenance settings, or set them to drop sensitive data."),
			FText::FromName(InIngredientAsset.PackageName));
	case AssetProvenance::ECaptureAsIngredientUnrealAssetErrorCode::SensitiveDataServiceNotRegistered:
		return FText::Format(LOCTEXT("Error.Capture.SensitiveDataServiceNotRegistered", "'{0}' had to be signed before it could be referenced, and the storage service chosen for its sensitive provenance data in the Provenance settings is not loaded.\n\nEnable the plugin that provides it, or choose another storage service."),
			FText::FromName(InIngredientAsset.PackageName));
	case AssetProvenance::ECaptureAsIngredientUnrealAssetErrorCode::SensitiveDataStoreFailed:
		return FText::Format(LOCTEXT("Error.Capture.SensitiveDataStoreFailed", "'{0}' had to be signed before it could be referenced, and the storage service could not store its sensitive provenance data. See the log for what the service said."),
			FText::FromName(InIngredientAsset.PackageName));
	case AssetProvenance::ECaptureAsIngredientUnrealAssetErrorCode::SensitiveDataStale:
	case AssetProvenance::ECaptureAsIngredientUnrealAssetErrorCode::SensitiveDataRecordMissing:
		return FText::Format(LOCTEXT("Error.Capture.SensitiveDataInconsistent", "'{0}' had to be signed before it could be referenced, and its sensitive provenance data changed while it was being signed. Try again."),
			FText::FromName(InIngredientAsset.PackageName));
	case AssetProvenance::ECaptureAsIngredientUnrealAssetErrorCode::GenericError:
		return FText::Format(LOCTEXT("Error.Capture.GenericError", "'{0}' could not be captured as an ingredient. See the log for details."),
			FText::FromName(InIngredientAsset.PackageName));
	default: checkNoEntry(); return FText::GetEmpty();
	}
}
}

#undef LOCTEXT_NAMESPACE
