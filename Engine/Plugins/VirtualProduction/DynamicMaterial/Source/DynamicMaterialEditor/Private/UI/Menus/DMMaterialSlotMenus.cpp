// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UI/Menus/DMMaterialSlotMenus.h"

#include "Templates/SharedPointer.h"
#include "ToolMenus.h"
#include "UI/Menus/DMMaterialSlotLayerMenus.h"
#include "UI/Menus/DMMenuContext.h"
#include "UI/Widgets/Editor/SDMMaterialSlotEditor.h"
#include "Widgets/SWidget.h"

#define LOCTEXT_NAMESPACE "FDMMaterialSlotMenus"

namespace UE::DynamicMaterialEditor::Private
{
	static const FName SlotAddLayerMenuName = TEXT("MaterialDesigner.MaterialSlot.AddLayer");
}

TSharedRef<SWidget> FDMMaterialSlotMenus::MakeAddLayerButtonMenu(const TSharedPtr<SDMMaterialSlotEditor>& InSlotWidget)
{
	using namespace UE::DynamicMaterialEditor::Private;

	if (!UToolMenus::Get()->IsMenuRegistered(SlotAddLayerMenuName))
	{
		UToolMenu* NewToolMenu = UDMMenuContext::GenerateContextMenuDefault(SlotAddLayerMenuName);

		if (!NewToolMenu)
		{
			return SNullWidget::NullWidget;
		}

		FToolMenuSection& AddLayerSection = NewToolMenu->FindOrAddSection(TEXT("AddLayer"), LOCTEXT("AddLayer", "Add Layer"));

		AddLayerSection.AddDynamicEntry(TEXT("AddLayer"), FNewToolMenuSectionDelegate::CreateStatic(&FDMMaterialSlotLayerMenus::AddAddLayerSection));
	}

	FToolMenuContext MenuContext(UDMMenuContext::CreateEditor(InSlotWidget->GetEditorWidget()));

	return UToolMenus::Get()->GenerateWidget(SlotAddLayerMenuName, MenuContext);
}

#undef LOCTEXT_NAMESPACE
