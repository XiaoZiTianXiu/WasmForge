// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class IBookmarkTypeActions;
class FEditorViewportClient;
class UBookMark;

/**
 * Provides a way to temporarily bookmark and restore all viewports
 * This allows camera locations and rotations to be preserved across a map reload
 */
class FBookmarkScoped
{
public:

	/** Constructor; bookmark all viewports */
	UNREALED_API FBookmarkScoped();

	/** Destructor; restore all viewports */
	UNREALED_API ~FBookmarkScoped();

private:

	/** Action which allows a single viewport to jump to a single bookmark */
	TSharedPtr<IBookmarkTypeActions> Actions;

	/** Bookmarks for each viewport */
	TMap<FEditorViewportClient*, UBookMark*> BookMarks;
};
