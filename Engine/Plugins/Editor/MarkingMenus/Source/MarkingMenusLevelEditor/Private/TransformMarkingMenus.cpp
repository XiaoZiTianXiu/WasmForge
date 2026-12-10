// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TransformMarkingMenus.h"

#include "EditorInteractiveGizmoManager.h"
#include "EditorModeManager.h"
#include "EditorViewportClient.h"
#include "EditorViewportCommands.h"
#include "Framework/Commands/UICommandInfo.h"
#include "LevelEditorMenuContext.h"
#include "LevelEditorViewport.h"
#include "MarkingMenusLevelEditorNames.h"
#include "MarkingMenuTypes.h"
#include "SLevelViewport.h"
#include "Templates/SharedPointer.h"
#include "ToolMenu.h"
#include "ToolMenuDelegates.h"
#include "ToolMenus.h"
#include "ToolMenuSection.h"
#include "UObject/NameTypes.h"

namespace UE::MarkingMenus::LevelEditor::Private::TransformMenus
{
	/** The mode tools of the viewport in the section's context, or null when the context has no viewport. */
	static const FEditorModeTools* FindModeTools(const FToolMenuSection& InSection)
	{
		const TSharedPtr<SLevelViewport> Viewport = ULevelViewportContext::GetLevelViewport(InSection);
		if (!Viewport.IsValid())
		{
			return nullptr;
		}
		return Viewport->GetLevelViewportClient().GetModeTools();
	}

	// The gizmo manager decides whether Parent and Explicit exist, as in the viewport toolbar's coordinate space menu,
	// and that can change between openings, so these two entries are built each time the menu opens.
	static void AddParentSpaceEntry(FToolMenuSection& InSection)
	{
		const FEditorModeTools* ModeTools = FindModeTools(InSection);
		if (ModeTools != nullptr && UEditorInteractiveGizmoManager::AreEditorGizmosAllowed(ModeTools))
		{
			InSection.AddMenuEntry(FEditorViewportCommands::Get().RelativeCoordinateSystem_Parent);
		}
	}

	static void AddExplicitSpaceEntry(FToolMenuSection& InSection)
	{
		const FEditorModeTools* ModeTools = FindModeTools(InSection);
		if (ModeTools != nullptr && UEditorInteractiveGizmoManager::AreEditorGizmosAllowed(ModeTools) && UEditorInteractiveGizmoManager::IsExplicitModeEnabled())
		{
			InSection.AddMenuEntry(FEditorViewportCommands::Get().RelativeCoordinateSystem_Explicit);
		}
	}

	static void RegisterMenu(FName InMenuName, const TSharedPtr<FUICommandInfo>& InSnapCommand, bool bInWithCoordinateSpaces)
	{
		// UnregisterOwner strips this module's sections but leaves the menu registered, so a restarted module refills it.
		UToolMenus* ToolMenus = UToolMenus::Get();
		UToolMenu* Menu = ToolMenus->RegisterMenu(InMenuName, NAME_None, EMultiBoxType::Menu, false);
		if (Menu == nullptr)
		{
			return;
		}

		const FEditorViewportCommands& ViewportCommands = FEditorViewportCommands::Get();

		// A section named after a slot places its entry in that direction.
		if (bInWithCoordinateSpaces)
		{
			Menu->AddSection(::LexToString(EMarkingMenuSlot::N)).AddMenuEntry(ViewportCommands.RelativeCoordinateSystem_Local);
			Menu->AddSection(::LexToString(EMarkingMenuSlot::W)).AddMenuEntry(ViewportCommands.RelativeCoordinateSystem_World);
			Menu->AddSection(::LexToString(EMarkingMenuSlot::NE)).AddDynamicEntry("ParentSpace", FNewToolMenuSectionDelegate::CreateStatic(&AddParentSpaceEntry));
			Menu->AddSection(::LexToString(EMarkingMenuSlot::E)).AddDynamicEntry("ExplicitSpace", FNewToolMenuSectionDelegate::CreateStatic(&AddExplicitSpaceEntry));
		}

		Menu->AddSection(::LexToString(EMarkingMenuSlot::Overflow)).AddMenuEntry(InSnapCommand);
	}
}

namespace UE::MarkingMenus::LevelEditor
{
	void RegisterTransformMarkingMenus()
	{
		using namespace UE::MarkingMenus::LevelEditor::Private::TransformMenus;

		const FEditorViewportCommands& ViewportCommands = FEditorViewportCommands::Get();

		RegisterMenu(TranslateMenuName.Resolve(), ViewportCommands.LocationGridSnap, true);
		RegisterMenu(RotateMenuName.Resolve(), ViewportCommands.RotationGridSnap, true);
		// FEditorModeTools::GetCoordSystem() returns COORD_Local whenever the widget mode is Scale, so a space picker would lie.
		RegisterMenu(ScaleMenuName.Resolve(), ViewportCommands.ScaleGridSnap, false);
	}
}
