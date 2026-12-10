// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelViewportMarkingMenuProvider.h"

#include "Containers/Array.h"
#include "Editor.h"
#include "EditorModeManager.h"
#include "ILevelEditor.h"
#include "Layout/ArrangedChildren.h"
#include "Layout/ArrangedWidget.h"
#include "Layout/WidgetPath.h"
#include "LevelEditor.h"
#include "LevelEditorMenuContext.h"
#include "MarkingMenusLevelEditorContext.h"
#include "MarkingMenusLevelEditorSettings.h"
#include "MarkingMenuTypes.h"
#include "Modules/ModuleManager.h"
#include "SLevelViewport.h"
#include "ToolMenuContext.h"
#include "UObject/Class.h"
#include "UObject/UObjectGlobals.h"
#include "ViewportToolbar/UnrealEdViewportToolbar.h"
#include "ViewportToolbar/UnrealEdViewportToolbarContext.h"
#include "Widgets/SWidget.h"

namespace UE::MarkingMenus::LevelEditor::Private::ViewportProvider
{
	/** Null when the LevelEditor module is not loaded. */
	static FLevelEditorModule* FindLevelEditorModule()
	{
		return FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");
	}

	static TSharedPtr<ILevelEditor> FindFirstLevelEditor()
	{
		const FLevelEditorModule* LevelEditorModule = FindLevelEditorModule();
		if (LevelEditorModule == nullptr)
		{
			return nullptr;
		}
		return LevelEditorModule->GetFirstLevelEditor();
	}

	static void ViewportProvider_PopulateViewportContext(const TSharedRef<SLevelViewport>& InViewport, FToolMenuContext& OutContext)
	{
		// The open menu keeps this context alive, so context objects may only reference the viewport weakly.
		OutContext.AddObject(UE::UnrealEd::CreateViewportToolbarDefaultContext(InViewport));

		ULevelViewportContext* LevelViewportContext = NewObject<ULevelViewportContext>();
		LevelViewportContext->LevelViewport = InViewport;
		OutContext.AddObject(LevelViewportContext);

		OutContext.AppendCommandList(InViewport->GetCommandList());
		if (const FLevelEditorModule* LevelEditorModule = FindLevelEditorModule())
		{
			OutContext.AppendCommandList(LevelEditorModule->GetGlobalLevelEditorActions());
		}

		if (const FEditorModeTools* ModeTools = InViewport->GetLevelViewportClient().GetModeTools())
		{
			UE::MarkingMenus::LevelEditor::AppendModeCommandLists(*ModeTools, OutContext);
		}

		// Last, so the lists above keep resolving the commands they map.
		UE::MarkingMenus::LevelEditor::OnPopulateLevelViewportMenuContext().Broadcast(OutContext);
	}
}

int32 FLevelViewportMarkingMenuProvider::Match(const FMarkingMenuInvocation& InInvocation) const
{
	using namespace UE::MarkingMenus::LevelEditor::Private::ViewportProvider;

	// The global mode manager is created with the level editor and ensures when asked for before that.
	if (!FindFirstLevelEditor().IsValid() || !GetDefault<UMarkingMenusLevelEditorSettings>()->AreTriggersEnabled(GLevelEditorModeTools()))
	{
		return INDEX_NONE;
	}

	int32 ViewportIndex = INDEX_NONE;
	FindLevelViewportInPath(InInvocation.WidgetPath, ViewportIndex);
	return ViewportIndex;
}

void FLevelViewportMarkingMenuProvider::PopulateContext(const FMarkingMenuInvocation& InInvocation, FToolMenuContext& OutContext) const
{
	using namespace UE::MarkingMenus::LevelEditor::Private::ViewportProvider;

	int32 ViewportIndex = INDEX_NONE;
	const TSharedPtr<SLevelViewport> Viewport = FindLevelViewportInPath(InInvocation.WidgetPath, ViewportIndex);
	if (!Viewport.IsValid())
	{
		return;
	}

	ViewportProvider_PopulateViewportContext(Viewport.ToSharedRef(), OutContext);
}

bool FLevelViewportMarkingMenuProvider::PopulatePreviewContext(FToolMenuContext& OutContext) const
{
	using namespace UE::MarkingMenus::LevelEditor::Private::ViewportProvider;

	FLevelEditorModule* LevelEditorModule = FindLevelEditorModule();
	if (LevelEditorModule == nullptr)
	{
		return false;
	}

	const TSharedPtr<SLevelViewport> Viewport = LevelEditorModule->GetFirstActiveLevelViewport();
	if (!Viewport.IsValid())
	{
		return false;
	}

	ViewportProvider_PopulateViewportContext(Viewport.ToSharedRef(), OutContext);
	return true;
}

FText FLevelViewportMarkingMenuProvider::GetDescription() const
{
	return GetDefault<UMarkingMenusLevelEditorSettings>()->GetAvailabilityDescription();
}

TSharedPtr<SLevelViewport> FLevelViewportMarkingMenuProvider::FindLevelViewportInPath(const FWidgetPath& InPath, int32& OutIndex)
{
	using namespace UE::MarkingMenus::LevelEditor::Private::ViewportProvider;

	OutIndex = INDEX_NONE;

	const TSharedPtr<ILevelEditor> FirstLevelEditor = FindFirstLevelEditor();
	if (!FirstLevelEditor.IsValid())
	{
		return nullptr;
	}

	const TArray<TSharedPtr<SLevelViewport>> Viewports = FirstLevelEditor->GetViewports();
	for (int32 Index = InPath.Widgets.Num() - 1; Index >= 0; --Index)
	{
		const SWidget* PathWidget = &InPath.Widgets[Index].Widget.Get();
		for (const TSharedPtr<SLevelViewport>& Viewport : Viewports)
		{
			if (Viewport.IsValid() && PathWidget == Viewport.Get())
			{
				OutIndex = Index;
				return Viewport;
			}
		}
	}
	return nullptr;
}
