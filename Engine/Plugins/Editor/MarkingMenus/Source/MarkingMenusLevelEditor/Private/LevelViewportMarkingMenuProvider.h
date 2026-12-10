// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "IMarkingMenuContextProvider.h"
#include "Internationalization/Text.h"
#include "Templates/SharedPointer.h"

class FWidgetPath;
class SLevelViewport;
struct FMarkingMenuInvocation;
struct FToolMenuContext;

/**
 * Matches the level viewport under the cursor while UMarkingMenusLevelEditorSettings enables the Level Editor marking
 * menus for the current editor mode, and gives menus the viewport's toolbar context, a ULevelViewportContext and the
 * command lists. The ULevelViewportContext holds the matched viewport weakly; the Cameras and Transform menus
 * find their viewport through it.
 */
class FLevelViewportMarkingMenuProvider : public IMarkingMenuContextProvider
{
public:
	//~ Begin IMarkingMenuContextProvider
	virtual int32 Match(const FMarkingMenuInvocation& InInvocation) const override;
	virtual void PopulateContext(const FMarkingMenuInvocation& InInvocation, FToolMenuContext& OutContext) const override;
	virtual bool PopulatePreviewContext(FToolMenuContext& OutContext) const override;
	virtual FText GetDescription() const override;
	//~ End IMarkingMenuContextProvider

	/**
	 * The deepest widget in InPath that is a viewport of the first level editor, with its index in OutIndex.
	 * Returns null and sets OutIndex to INDEX_NONE when there is no level editor or no such widget.
	 */
	static TSharedPtr<SLevelViewport> FindLevelViewportInPath(const FWidgetPath& InPath, int32& OutIndex);
};
