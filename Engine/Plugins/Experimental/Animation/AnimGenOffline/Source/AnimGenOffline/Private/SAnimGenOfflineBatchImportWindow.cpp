// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAnimGenOfflineBatchImportWindow.h"
#include "AnimGenOfflineBatchImportSettings.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "PropertyEditorModule.h"
#include "IDetailsView.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineBatchImportWindow"

namespace UE::AnimGenOffline
{
	void SAnimGenOfflineBatchImportWindow::Construct(const FArguments& InArgs, UAnimGenOfflineBatchImportSettings& BatchImportSettings)
	{
		SetOnWindowClosed(InArgs._OnWindowClosed);

		// Create Asset Details widget.
		FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		FDetailsViewArgs Args;
		Args.bHideSelectionTip = true;
		Args.bAllowSearch = false;
		Args.bShowPropertyMatrixButton = false;
		Args.bShowKeyablePropertiesOption = false;
		Args.bShowScrollBar = true;
		const TSharedRef<IDetailsView> AssetDetailsView = PropertyModule.CreateDetailView(Args);
		AssetDetailsView->SetObject(&BatchImportSettings);

		SWindow::Construct(
			SWindow::FArguments()
			.Title(LOCTEXT("WindowTitle", "Batch Import"))
			.ClientSize(FVector2D(500, 600))
			.SizingRule(ESizingRule::UserSized)
			.SupportsMaximize(false)
			.SupportsMinimize(false)
			.IsTopmostWindow(true)
			.CreateTitleBar(true)
			.HasCloseButton(true)
			.FocusWhenFirstShown(true)
			[
				SNew(SScrollBox)
				+ SScrollBox::Slot()
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						AssetDetailsView
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SBox)
						.Padding(4.0f, 2.0f)
						[
							SNew(SButton)
							.Text(LOCTEXT("ImportButtonText", "Import"))
							.HAlign(HAlign_Center)
							.ButtonStyle(&FAppStyle::Get().GetWidgetStyle<FButtonStyle>("PrimaryButton"))
							.OnClicked(InArgs._OnImportButtonClicked)
							// Weak capture because the settings object is owned by the helpers widget,
							// which can be destroyed while this modeless window is still open.
							.IsEnabled_Lambda([WeakSettings = TWeakObjectPtr<UAnimGenOfflineBatchImportSettings>(&BatchImportSettings)]()
								{
									const UAnimGenOfflineBatchImportSettings* Settings = WeakSettings.Get();
									return Settings && Settings->IsReadyToImport();
								})
						]
					]
				]
			]
		);
	}
} // namespace UE::AnimGenOffline

#undef LOCTEXT_NAMESPACE
