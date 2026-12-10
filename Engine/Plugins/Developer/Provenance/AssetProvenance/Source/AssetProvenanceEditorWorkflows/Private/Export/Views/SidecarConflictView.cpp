// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Export/Views/SidecarConflictView.h"

#include "Dialog/SCustomDialog.h"
#include "Export/ViewModels/ExportProvenanceViewModel.h"
#include "Export/ViewModels/SidecarConflictWorkflow.h"
#include "Misc/Paths.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SidecarConflictView"

namespace UE::AssetProvenanceEditorWorkflows::SidecarConflictViewDetail
{
constexpr float DialogWidth = 400.f;
constexpr int32 OverwriteButtonIndex = 0;
constexpr int32 SkipButtonIndex = 1;

static TSharedRef<SWidget> MakeContent(FSidecarConflictWorkflow& InWorkflow)
{
	const FText Message = FText::Format(
		LOCTEXT("Message", "The provenance sidecar '{0}' already exists.\n\nDo you want to overwrite it?"),
		FText::FromString(FPaths::GetCleanFilename(InWorkflow.GetSidecarPath()))
		);
	const FText DontAskAgainToolTip = LOCTEXT(
		"DontAskAgainToolTip",
		"Saves your choice as a preference and uses it for future exports instead of asking.\n"
		"Change it under Editor Preferences > Provenance Editor Workflows."
		);

	return SNew(SBox)
		.WidthOverride(DialogWidth)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.f, 0.f, 0.f, 8.f)
			[
				SNew(STextBlock)
				.Text(Message)
				.AutoWrapText(true)
				// A long file name has no spaces to break at.
				.WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping)
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SCheckBox)
				.ToolTipText(DontAskAgainToolTip)
				.OnCheckStateChanged_Lambda([&InWorkflow](ECheckBoxState InState)
				{
					InWorkflow.SetDontAskAgain(InState == ECheckBoxState::Checked);
				})
				[
					SNew(STextBlock).Text(LOCTEXT("DontAskAgain", "Don't ask again"))
				]
			]
		];
}

static TArray<SCustomDialog::FButton> MakeButtons()
{
	return {
		SCustomDialog::FButton(LOCTEXT("Overwrite", "Overwrite"))
			.SetToolTipText(LOCTEXT("OverwriteToolTip", "Replaces this sidecar with the provenance of the exported file."))
			.SetPrimary(true),
		SCustomDialog::FButton(LOCTEXT("Skip", "Skip"))
			.SetToolTipText(LOCTEXT("SkipToolTip", "Keeps this sidecar as it is. The exported file gets no sidecar."))
	};
}
}

namespace UE::AssetProvenanceEditorWorkflows
{
FSidecarConflictView::FSidecarConflictView(const TSharedRef<FExportProvenanceViewModel>& InViewModel)
	: ViewModel(InViewModel)
{
	ViewModel->OnSidecarConflict().AddRaw(this, &FSidecarConflictView::ShowDialog);
}

FSidecarConflictView::~FSidecarConflictView()
{
	ViewModel->OnSidecarConflict().RemoveAll(this);
}

void FSidecarConflictView::ShowDialog(FSidecarConflictWorkflow& InWorkflow)
{
	using namespace SidecarConflictViewDetail;

	const TSharedRef<SCustomDialog> Dialog = SNew(SCustomDialog)
		.Title(LOCTEXT("Title", "Provenance Sidecar Already Exists"))
		.Content()
		[
			MakeContent(InWorkflow)
		]
		.Buttons(MakeButtons());

	const int32 PressedButtonIndex = Dialog->ShowModal();
	if (PressedButtonIndex == OverwriteButtonIndex)
	{
		InWorkflow.Overwrite();
		return;
	}

	// Closing the window, or running unattended, skips this file without saving a preference.
	if (PressedButtonIndex != SkipButtonIndex)
	{
		InWorkflow.SetDontAskAgain(false);
	}

	InWorkflow.Skip();
}
}

#undef LOCTEXT_NAMESPACE
