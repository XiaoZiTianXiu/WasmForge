// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BakeViewUtils.h"

#include "DetailsViewArgs.h"
#include "Editor/Constraints/Customizations/ConstraintBakeSettingsCustomization.h"
#include "Editor/Constraints/ViewModels/BakeConstraintsViewModel.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "IDetailsView.h"
#include "IStructureDetailsView.h"
#include "ISequencer.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "Widgets/Layout/SBox.h"

#define LOCTEXT_NAMESPACE "BakeViewUtils"

namespace UE::ControlRigEditor
{
TSharedRef<SWidget> CreateBakeSettingsMenu(const TSharedRef<FBakeConstraintsViewModel>& InViewModel)
{
	constexpr bool bCloseAfterSelection = true;
	FMenuBuilder MenuBuilder(bCloseAfterSelection, nullptr);

	MenuBuilder.BeginSection("BakeSettings", LOCTEXT("BakeSettingsHeader", "Bake Settings"));
	{
		constexpr bool bNoIndent = true;
		MenuBuilder.AddWidget(CreateBakeSettingsView(InViewModel), FText::GetEmpty(), bNoIndent);
	}
	MenuBuilder.EndSection();

	return MenuBuilder.MakeWidget();
}

TSharedRef<SWidget> CreateBakeSettingsView(const TSharedRef<FBakeConstraintsViewModel>& InViewModel)
{
	FStructureDetailsViewArgs StructureViewArgs;
	StructureViewArgs.bShowObjects = true;
	StructureViewArgs.bShowAssets = true;
	StructureViewArgs.bShowClasses = true;
	StructureViewArgs.bShowInterfaces = true;

	FDetailsViewArgs ViewArgs;
	ViewArgs.bAllowSearch = false;
	ViewArgs.bHideSelectionTip = false;
	ViewArgs.bShowObjectLabel = false;

	FPropertyEditorModule& PropertyEditor = FModuleManager::Get().LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	const TSharedRef<IStructureDetailsView> DetailsView =
		PropertyEditor.CreateStructureDetailView(ViewArgs, StructureViewArgs, TSharedPtr<FStructOnScope>());

	// The bake settings store frames as FrameNumber; show them using the sequencer's frame/timecode display.
	if (const TSharedPtr<ISequencer> Sequencer = InViewModel->GetSequencer().Pin())
	{
		DetailsView->GetDetailsView()->RegisterInstancedCustomPropertyTypeLayout("FrameNumber",
			FOnGetPropertyTypeCustomizationInstance::CreateSP(Sequencer.ToSharedRef(), &ISequencer::MakeFrameNumberDetailsCustomization));
	}

	// Orders the settings and hides the frame range unless the user asked for a custom one. This is the generic layout
	// delegate rather than a layout registered for the struct, since only UClasses are queried for those.
	DetailsView->GetDetailsView()->SetGenericLayoutDetailsDelegate(
		FOnGetDetailCustomizationInstance::CreateStatic(&FConstraintBakeSettingsCustomization::MakeInstance, InViewModel));

	DetailsView->SetStructureData(InViewModel->GetBakeSettings());

	// The menu has no confirm step and the user may close it without ever baking, so edits are persisted as they are made.
	FBakeConstraintsViewModel* const ViewModel = &InViewModel.Get();
	DetailsView->GetOnFinishedChangingPropertiesDelegate().Add(
		FOnFinishedChangingProperties::FDelegate::CreateSPLambda(InViewModel, [ViewModel](const FPropertyChangedEvent&)
		{
			ViewModel->SaveSettingsToConfig();
		}));

	// Give the menu a consistent width; a details view left to its own devices reports a narrow width on the first frame.
	return SNew(SBox).WidthOverride(480.f)[ DetailsView->GetWidget().ToSharedRef() ];
}
}

#undef LOCTEXT_NAMESPACE
