// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CamerasMarkingMenu.h"

#include "Bookmarks/BookmarkUI.h"
#include "Bookmarks/IBookmarkTypeTools.h"
#include "Camera/CameraActor.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "EditorViewportCommands.h"
#include "EngineUtils.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/Commands/UICommandInfo.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/Text.h"
#include "LevelEditorMenuContext.h"
#include "LevelEditorViewport.h"
#include "LevelViewportActions.h"
#include "LevelViewportType.h"
#include "MarkingMenusLevelEditorContext.h"
#include "MarkingMenusLevelEditorNames.h"
#include "MarkingMenuTypes.h"
#include "Math/UnrealMathUtility.h"
#include "SLevelViewport.h"
#include "Styling/AppStyle.h"
#include "Templates/SharedPointer.h"
#include "Textures/SlateIcon.h"
#include "ToolMenu.h"
#include "ToolMenuContext.h"
#include "ToolMenuDelegates.h"
#include "ToolMenus.h"
#include "ToolMenuSection.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtrTemplates.h"

#define LOCTEXT_NAMESPACE "MarkingMenusCamerasMenu"

namespace UE::MarkingMenus::LevelEditor::Private::CamerasMenu
{
	static void AddPerspectiveEntry(FToolMenuSection& InSection, const TWeakPtr<SLevelViewport>& InWeakViewport)
	{
		const FUIAction Action(
			FExecuteAction::CreateLambda([InWeakViewport]()
			{
				const TSharedPtr<SLevelViewport> Viewport = InWeakViewport.Pin();
				if (!Viewport.IsValid())
				{
					return;
				}

				// SetViewportType keeps an actor lock, so leaving a camera needs an explicit unlock.
				if (Viewport->IsAnyActorLocked())
				{
					Viewport->OnActorLockToggleFromMenu();
				}
				Viewport->GetLevelViewportClient().SetViewportType(LVT_Perspective);
			}),
			FCanExecuteAction(),
			FIsActionChecked::CreateLambda([InWeakViewport]()
			{
				const TSharedPtr<SLevelViewport> Viewport = InWeakViewport.Pin();
				return Viewport.IsValid() && !Viewport->IsAnyActorLocked() && Viewport->GetLevelViewportClient().IsPerspective();
			}));

		InSection.AddMenuEntry(
			"Perspective",
			LOCTEXT("PerspectiveLabel", "Perspective"),
			LOCTEXT("PerspectiveTooltip", "Stop looking through a camera and return the viewport to free perspective."),
			FEditorViewportCommands::Get().Perspective->GetIcon(),
			Action,
			EUserInterfaceActionType::RadioButton);
	}

	static void AddCameraEntry(FToolMenuSection& InSection, const TWeakPtr<SLevelViewport>& InWeakViewport, ACameraActor& InCamera)
	{
		// The open menu can outlive both the viewport and the camera, so the actions hold them weakly.
		const TWeakObjectPtr<AActor> WeakCamera(&InCamera);
		const FText CameraLabel = FText::FromString(InCamera.GetActorLabel());

		const FUIAction Action(
			FExecuteAction::CreateLambda([InWeakViewport, WeakCamera]()
			{
				const TSharedPtr<SLevelViewport> Viewport = InWeakViewport.Pin();
				AActor* Camera = WeakCamera.Get();
				if (Viewport.IsValid() && Camera != nullptr)
				{
					Viewport->OnActorLockToggleFromMenu(Camera);
				}
			}),
			FCanExecuteAction::CreateLambda([InWeakViewport, WeakCamera]()
			{
				return InWeakViewport.IsValid() && WeakCamera.IsValid();
			}),
			FIsActionChecked::CreateLambda([InWeakViewport, WeakCamera]()
			{
				const TSharedPtr<SLevelViewport> Viewport = InWeakViewport.Pin();
				return Viewport.IsValid() && Viewport->IsActorLocked(WeakCamera);
			}));

		// Unnamed: AddEntry replaces an entry of the same name, and cameras in different sublevels can share an object name.
		InSection.AddMenuEntry(
			NAME_None,
			CameraLabel,
			FText::Format(LOCTEXT("CameraTooltip", "Look through and pilot {0}"), CameraLabel),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "ClassIcon.CameraComponent"),
			Action,
			EUserInterfaceActionType::RadioButton);
	}

	/** Matches the viewport toolbar's Jump to Bookmark list: only mapped bookmarks have a jump command. */
	static int32 GetNumMappedBookmarks(const FLevelEditorViewportClient& InViewportClient)
	{
		return FMath::Min<int32>(AWorldSettings::NumMappedBookmarks, static_cast<int32>(IBookmarkTypeTools::Get().GetMaxNumberOfBookmarks(&InViewportClient)));
	}

	static bool IsAnyBookmarkSet(const FLevelEditorViewportClient& InViewportClient)
	{
		const IBookmarkTypeTools& BookmarkTools = IBookmarkTypeTools::Get();
		const int32 NumberOfMappedBookmarks = GetNumMappedBookmarks(InViewportClient);
		for (int32 BookmarkIndex = 0; BookmarkIndex < NumberOfMappedBookmarks; ++BookmarkIndex)
		{
			if (BookmarkTools.CheckBookmark(static_cast<uint32>(BookmarkIndex), &InViewportClient))
			{
				return true;
			}
		}
		return false;
	}

	static bool CanOpenBookmarks(const FToolMenuContext& InContext)
	{
		const TSharedPtr<SLevelViewport> Viewport = ULevelViewportContext::GetLevelViewport(InContext);
		return Viewport.IsValid() && IsAnyBookmarkSet(Viewport->GetLevelViewportClient());
	}

	static void AddBookmarksSubMenu(FToolMenuSection& InSection)
	{
		// Only CanExecute is bound: the marking menu greys a submenu entry through it and never opens a disabled one.
		FToolUIAction Action;
		Action.CanExecuteAction = FToolMenuCanExecuteAction::CreateStatic(&CanOpenBookmarks);

		InSection.AddSubMenu(
			"Bookmarks",
			LOCTEXT("BookmarksLabel", "Bookmarks"),
			LOCTEXT("BookmarksTooltip", "Jump to a bookmark set in this level."),
			FNewToolMenuChoice(FNewToolMenuDelegate::CreateLambda([](UToolMenu* InSubMenu)
			{
				if (InSubMenu == nullptr)
				{
					return;
				}

				const TSharedPtr<SLevelViewport> Viewport = ULevelViewportContext::GetLevelViewport(InSubMenu);
				if (!Viewport.IsValid())
				{
					return;
				}

				const FLevelEditorViewportClient& ViewportClient = Viewport->GetLevelViewportClient();
				const IBookmarkTypeTools& BookmarkTools = IBookmarkTypeTools::Get();
				const TArray<TSharedPtr<FUICommandInfo>>& JumpToBookmarkCommands = FLevelViewportCommands::Get().JumpToBookmarkCommands;
				const int32 NumberOfMappedBookmarks = FMath::Min(GetNumMappedBookmarks(ViewportClient), JumpToBookmarkCommands.Num());

				// Unset bookmarks are left out rather than shown disabled, and with no direction sections the set ones
				// fill the slots in order. With none set the whole submenu is greyed instead of opened empty.
				FToolMenuSection& Section = InSubMenu->AddSection("Bookmarks");
				for (int32 BookmarkIndex = 0; BookmarkIndex < NumberOfMappedBookmarks; ++BookmarkIndex)
				{
					if (BookmarkTools.CheckBookmark(static_cast<uint32>(BookmarkIndex), &ViewportClient))
					{
						Section.AddMenuEntry(JumpToBookmarkCommands[BookmarkIndex], FBookmarkUI::GetPlainLabel(BookmarkIndex));
					}
				}
			})),
			FToolUIActionChoice(Action),
			EUserInterfaceActionType::Button);
	}

	/** The SW slot: a sequence entry when a module offers one through the hook, otherwise the Bookmarks submenu. */
	static void AddBookmarksOrCameraCutsToSection(FToolMenuSection& InSection)
	{
		FOnAddCamerasSequenceEntry& AddSequenceEntry = OnAddCamerasSequenceEntry();
		if (AddSequenceEntry.IsBound() && AddSequenceEntry.Execute(InSection))
		{
			return;
		}

		AddBookmarksSubMenu(InSection);
	}

	static void AddPerspectiveToSection(FToolMenuSection& InSection)
	{
		const TSharedPtr<SLevelViewport> Viewport = ULevelViewportContext::GetLevelViewport(InSection);
		if (Viewport.IsValid())
		{
			AddPerspectiveEntry(InSection, Viewport);
		}
	}

	static void AddCamerasToSection(FToolMenuSection& InSection)
	{
		const TSharedPtr<SLevelViewport> Viewport = ULevelViewportContext::GetLevelViewport(InSection);
		if (!Viewport.IsValid())
		{
			return;
		}

		UWorld* World = Viewport->GetWorld();
		if (World == nullptr)
		{
			return;
		}

		TArray<ACameraActor*> Cameras;
		for (TActorIterator<ACameraActor> It(World); It; ++It)
		{
			Cameras.Add(*It);
		}
		Cameras.StableSort([](const ACameraActor& Left, const ACameraActor& Right)
		{
			return Left.GetActorLabel() < Right.GetActorLabel();
		});

		const TWeakPtr<SLevelViewport> WeakViewport = Viewport;
		for (ACameraActor* Camera : Cameras)
		{
			AddCameraEntry(InSection, WeakViewport, *Camera);
		}
	}
}

namespace UE::MarkingMenus::LevelEditor
{
	void RegisterCamerasMarkingMenu()
	{
		using namespace UE::MarkingMenus::LevelEditor::Private::CamerasMenu;

		UToolMenus* ToolMenus = UToolMenus::Get();

		// UnregisterOwner strips this module's sections but leaves the menu registered, so a restarted module refills it.
		UToolMenu* Menu = ToolMenus->RegisterMenu(CamerasMenuName, NAME_None, EMultiBoxType::Menu, false);
		if (Menu == nullptr)
		{
			return;
		}

		const FEditorViewportCommands& ViewportCommands = FEditorViewportCommands::Get();

		struct FCameraSlotCommand
		{
			EMarkingMenuSlot Slot;
			TSharedPtr<FUICommandInfo> Command;
		};
		// A section named after a slot places its entry in that direction.
		const FCameraSlotCommand SlotCommands[] =
		{
			{ EMarkingMenuSlot::N, ViewportCommands.Front },
			{ EMarkingMenuSlot::NE, ViewportCommands.Top },
			{ EMarkingMenuSlot::E, ViewportCommands.Right },
			{ EMarkingMenuSlot::SE, ViewportCommands.Bottom },
			{ EMarkingMenuSlot::S, ViewportCommands.Back },
			{ EMarkingMenuSlot::W, ViewportCommands.Left },
		};
		for (const FCameraSlotCommand& SlotCommand : SlotCommands)
		{
			Menu->AddSection(::LexToString(SlotCommand.Slot)).AddMenuEntry(SlotCommand.Command);
		}

		// The SW block asks the sequence-entry hook each time the menu is built, because the offer depends on a live
		// sequencer. Replacing a static entry by name would not do: ToolMenus expands a dynamic block first.
		Menu->AddSection(::LexToString(EMarkingMenuSlot::SW)).AddDynamicEntry("BookmarksOrCameraCuts", FNewToolMenuSectionDelegate::CreateStatic(&AddBookmarksOrCameraCutsToSection));

		// Perspective needs the viewport in the menu context, and cameras come and go with the level, so both are built
		// each time the menu opens.
		Menu->AddSection(::LexToString(EMarkingMenuSlot::NW)).AddDynamicEntry("Perspective", FNewToolMenuSectionDelegate::CreateStatic(&AddPerspectiveToSection));
		Menu->AddSection(::LexToString(EMarkingMenuSlot::Overflow)).AddDynamicEntry("CameraActors", FNewToolMenuSectionDelegate::CreateStatic(&AddCamerasToSection));
	}
}

#undef LOCTEXT_NAMESPACE
