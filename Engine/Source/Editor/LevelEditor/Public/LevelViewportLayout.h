// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AssetEditorViewportLayout.h"

#include "CoreMinimal.h"
#include "Widgets/SWidget.h"

#define UE_API LEVELEDITOR_API

class FLevelEditorViewportClient;
class ILevelEditor;
class SLevelViewport;

/** Level viewport custom entity implementation */
class ILevelViewportLayoutEntity : public IEditorViewportLayoutEntity
{
public:
	/** Virtual destruction */
	virtual ~ILevelViewportLayoutEntity() = default;

	/** Whether this entity has an active Play-In-Editor session */
	virtual bool IsPlayInEditorViewportActive() const = 0;

	/** Optionally return this entity as an SLevelViewport. Legacy function for interop with code that used to deal directly with SLevelViewports */
	virtual TSharedPtr<SLevelViewport> AsLevelViewport() const { return nullptr; }

	/** Get this viewport's level editor viewport client */
	virtual FLevelEditorViewportClient& GetLevelViewportClient() const = 0;

	virtual void RegisterGameViewportIfPIE() = 0;
};

/**
 * Specific layout configurations implementation for level editor viewports
 */
class FLevelViewportLayout : public FAssetEditorViewportLayout
{
public:
	/**
	 * Constructor
	 */
	UE_API FLevelViewportLayout();

	/**
	 * Destructor
	 */
	UE_API virtual ~FLevelViewportLayout();

	/**
	 * Builds a viewport layout and returns the widget containing the layout
	 * 
	 * @param InParentDockTab		The parent dock tab widget of this viewport configuration
	 * @param InParentTab			The parent tab object
	 * @param LayoutString			The layout string loaded from file to custom build the layout with
	 * @param InParentLevelEditor	Optional level editor parent to use for new viewports
	 */
	UE_API virtual TSharedRef<SWidget> BuildViewportLayout(TSharedPtr<SDockTab> InParentDockTab, TSharedPtr<FEditorViewportTabContent> InParentTab, const FString& LayoutString) override;

	UE_API virtual TSharedRef<SWidget> FactoryViewport(FName InTypeName, const FAssetEditorViewportConstructionArgs& ConstructionArgs) override;

	/**
	 * @return true if this layout is visible.  It is not visible if its parent tab is not active
	 */
	UE_API virtual bool IsVisible() const override;

	/**
	 * Checks to see the specified level viewport is visible in this layout
	 * A viewport is visible in a layout if the layout is visible and the viewport is the maximized viewport or there is no maximized viewport
	 *
	 * @param InViewport	The viewport within this layout that should be checked
	 * @return true if the viewport is visible.  
	 */
	UE_API bool IsLevelViewportVisible( FName InViewport ) const;

	UE_API virtual void LoadConfig(const FString& LayoutString) override;
	UE_API virtual void SaveConfig(const FString& LayoutString) const override;

	UE_API virtual void InvalidateViewports() override;

protected:
	/** The optional parent level editor for this layout */
	TWeakPtr< ILevelEditor > ParentLevelEditor;

	/** Method for taking high res screen shots of viewports */
	UE_API void TakeHighResScreenShot();

private:
	void OnMaximizeTransition(TSharedPtr<IEditorViewportLayoutEntity> EditorViewportLayoutEntity);
};

#undef UE_API
