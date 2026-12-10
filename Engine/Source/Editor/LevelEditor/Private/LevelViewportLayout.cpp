// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelViewportLayout.h"

#include "Editor/UnrealEdEngine.h"
#include "EditorViewportTabContent.h"
#include "LevelEditor.h"
#include "LevelViewportLayoutEntity.h"
#include "Modules/ModuleManager.h"
#include "SAssetEditorViewport.h"
#include "SLevelViewport.h"
#include "UnrealEdGlobals.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/Docking/SDockTab.h"

static const FName LevelEditorModName("LevelEditor");

// FLevelViewportLayout /////////////////////////////

FLevelViewportLayout::FLevelViewportLayout()
	: FAssetEditorViewportLayout()
{
}

FLevelViewportLayout::~FLevelViewportLayout()
{
	FLevelEditorModule& LevelEditor = FModuleManager::GetModuleChecked<FLevelEditorModule>(LevelEditorModName);
	LevelEditor.OnTakeHighResScreenShots().RemoveAll(this);

	GetOnMaximizeTransitionEvent().Unbind();
}


TSharedRef<SWidget> FLevelViewportLayout::BuildViewportLayout(TSharedPtr<SDockTab> InParentDockTab, TSharedPtr<FEditorViewportTabContent> InParentTab, const FString& LayoutString)
{
	TSharedRef<SWidget> ViewportLayoutWidget = FAssetEditorViewportLayout::BuildViewportLayout(InParentDockTab, InParentTab, LayoutString);

	// Important: We use raw bindings here because we are releasing our binding in our destructor (where a weak pointer would be invalid)
	// It's imperative that our delegate is removed in the destructor for the level editor module to play nicely with reloading.
	FLevelEditorModule& LevelEditor = FModuleManager::GetModuleChecked<FLevelEditorModule>(LevelEditorModName);
	LevelEditor.OnTakeHighResScreenShots().AddRaw(this, &FLevelViewportLayout::TakeHighResScreenShot);

	GetOnMaximizeTransitionEvent().BindRaw(this, &FLevelViewportLayout::OnMaximizeTransition);

	return ViewportLayoutWidget;
}

TSharedRef<SWidget> FLevelViewportLayout::FactoryViewport(FName InTypeName, const FAssetEditorViewportConstructionArgs& ConstructionArgs)
{
	TSharedPtr<IEditorViewportLayoutEntity> ViewportLayoutEntity;
	TSharedPtr<FEditorViewportTabContent> PinnedTabContent = ParentTabContent.Pin();

	// Try exact type name lookup
	if (PinnedTabContent.IsValid())
	{
		// Manually use the factory function here based on type, because legacy viewport types don't register with our factory functions
		// The level editor module will return an appropriate default if the legacy lookup fails too.
		if (const AssetEditorViewportFactoryFunction* FactoryFunc = PinnedTabContent->FindViewportCreationFactory(InTypeName))
		{
			TSharedPtr<SAssetEditorViewport> EditorViewport = (*FactoryFunc)(ConstructionArgs);
			ViewportLayoutEntity = MakeShareable(new FLevelViewportLayoutEntity(EditorViewport));
		}
	}
	
	// Fallback mode
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	if (!ViewportLayoutEntity.IsValid())
	{
		FLevelEditorModule& LevelEditor = FModuleManager::GetModuleChecked<FLevelEditorModule>(LevelEditorModName);
		ViewportLayoutEntity = LevelEditor.FactoryViewport(InTypeName, ConstructionArgs);
	}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

	// Both the legacy level editor factory viewport, and the viewport creation functions should fall back to a valid default
	check(ViewportLayoutEntity.IsValid());
	
	Viewports.Add(ConstructionArgs.ConfigKey, ViewportLayoutEntity);
	return ViewportLayoutEntity->AsWidget();
}

/** Method for taking high res screen shots of viewports */
void FLevelViewportLayout::TakeHighResScreenShot()
{
	TArray<TSharedPtr<IEditorViewportLayoutEntity>> ViewportEntities = GetActiveViewportEntities();
	for (TSharedPtr<IEditorViewportLayoutEntity>& ViewportEntity: ViewportEntities)
	{
		ViewportEntity->TakeHighResScreenShot();
	}
}

void FLevelViewportLayout::OnMaximizeTransition(TSharedPtr<IEditorViewportLayoutEntity> EditorViewportLayoutEntity)
{
	if (TSharedPtr<ILevelViewportLayoutEntity> LevelViewportLayoutEntity = StaticCastSharedPtr<ILevelViewportLayoutEntity>(EditorViewportLayoutEntity))
	{
		LevelViewportLayoutEntity->RegisterGameViewportIfPIE();
	}
}

/**
 * @return true if this layout is visible.  It is not visible if its parent tab is not active
 */
bool FLevelViewportLayout::IsVisible()  const
{
	return !ParentTab.IsValid() || ParentTab.Pin()->IsForeground();
}

/**
 * Checks to see the specified level viewport is visible in this layout
 * A viewport is visible in a layout if the layout is visible and the viewport is the maximized viewport or there is no maximized viewport
 *
 * @param InViewport	The viewport within this layout that should be checked
 * @return true if the viewport is visible.  
 */
bool FLevelViewportLayout::IsLevelViewportVisible( FName InViewport ) const
{
	return IsViewportVisible(InViewport);
}


void FLevelViewportLayout::LoadConfig(const FString& LayoutString)
{
	FAssetEditorViewportLayout::LoadConfig(LayoutString);

	if (!LayoutConfiguration.IsValid())
	{
		return;
	}

	LayoutConfiguration->LoadConfig(LayoutString, [this](const FString& SpecificLayoutString, const FName PerspectiveViewportName)
	{
		this->InitCommonLayoutFromString(SpecificLayoutString, PerspectiveViewportName);
	});
}

void FLevelViewportLayout::SaveConfig(const FString& LayoutString) const
{
	FAssetEditorViewportLayout::SaveConfig(LayoutString);

	if (IsTransitioning() || !LayoutConfiguration.IsValid())
	{
		return;
	}

	LayoutConfiguration->SaveConfig(LayoutString, [this](const FString& SpecificLayoutString)
	{
		this->SaveCommonLayoutString(SpecificLayoutString);
	});
}

void FLevelViewportLayout::InvalidateViewports()
{
	GUnrealEd->RedrawLevelEditingViewports();
}
