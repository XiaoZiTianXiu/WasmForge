// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Viewer/ProvenanceViewerWindow.h"

#include "AssetRegistry/AssetData.h"
#include "ContextMenu/ErrorTextUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "IAssetProvenanceModule.h"
#include "Internationalization/Internationalization.h"
#include "Misc/MessageDialog.h"
#include "Provenance/Errors/FindProvenanceDataError.h"
#include "Provenance/Interface/Asset/IUnrealAssetProvenance.h"
#include "Provenance/Interface/Asset/IUnrealAssetProvenanceManager.h"
#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"
#include "UObject/Object.h"
#include "Viewer/ProvenanceViewModel.h"
#include "Viewer/SProvenanceViewer.h"
#include "Widgets/SWindow.h"

#define LOCTEXT_NAMESPACE "ProvenanceViewer"

namespace UE::AssetProvenanceUI::ProvenanceViewerWindow
{
void Open(const FAssetData& InAsset)
{
	UObject* const Asset = InAsset.GetAsset();
	if (!Asset)
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::Format(LOCTEXT("Error.AssetLoadFailed", "'{0}' could not be loaded."), FText::FromName(InAsset.PackageName)));
		return;
	}

	TValueOrError<TSharedRef<AssetProvenance::IUnrealAssetProvenance>, AssetProvenance::FFindProvenanceError> Result =
		AssetProvenance::IAssetProvenanceModule::Get().GetProvenanceAccess().FindProvenance(*Asset);
	if (Result.HasError())
	{
		const AssetProvenance::EFindProvenanceErrorCode ErrorCode = Result.GetError().ErrorCode;
		if (ErrorCode == AssetProvenance::EFindProvenanceErrorCode::NoProvenance)
		{
			FMessageDialog::Open(EAppMsgType::Ok,
				FText::Format(LOCTEXT("NoProvenance", "'{0}' carries no provenance data."), FText::FromString(Asset->GetPathName())),
				LOCTEXT("NoProvenanceTitle", "No provenance data"));
			return;
		}

		FMessageDialog::Open(EAppMsgType::Ok, ErrorTextUtils::GetFindErrorText(ErrorCode, Asset->GetPathName()));
		return;
	}

	const TSharedRef<AssetProvenance::IUnrealAssetProvenance> Provenance = Result.StealValue();
	FProvenanceView View = ProvenanceViewModelUtils::BuildProvenanceView(
		Asset->GetName(), Asset->GetPathName(), Provenance->GetStandardIdentifier(), Provenance->GetReader());

	const TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(FText::Format(LOCTEXT("WindowTitle", "Provenance: {0}"), FText::FromString(Asset->GetName())))
		.ClientSize(FVector2D(640.0, 720.0))
		.SupportsMaximize(true)
		.SupportsMinimize(true)
		[
			SNew(SProvenanceViewer, MoveTemp(View))
		];

	FSlateApplication::Get().AddWindow(Window);
}
}

#undef LOCTEXT_NAMESPACE
