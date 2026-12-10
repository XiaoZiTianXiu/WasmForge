// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class SWidget;

/**
 * Reads a built Slate tree back out -- what is tagged, what is drawn, what is live.
 *
 * The one way a headless test can assert that a viewer WORKS rather than that it was constructed.
 * Unreal Canvas's widgets bind their content to their source through attributes, so the text on screen is
 * the single observable covering the whole chain -- store, hydration, factory choice, the widget the
 * registry picked -- while "a widget of the right class exists" is true whether or not anything ever
 * arrived.
 *
 * Reads TAGS rather than widget classes, deliberately. UE builds without RTTI, so a caller holding a
 * `TSharedRef<SWidget>` cannot ask what it is; and tags survive a tile's internals being replaced,
 * which they routinely are as viewers land. The same tags are what the out-of-process driver
 * (SlateDocumentStore) queries, so a headless test and a driven one aim at the same thing by name --
 * which is the property that stops the two from drifting into testing different widgets.
 *
 * Lives here, in the viewers module, rather than beside any one caller: UnrealCanvasBoard's face probe and
 * this module's own viewer tests ask the identical questions of different trees, and a second copy of
 * a tree walk is a second copy that can disagree about what counts as present.
 */
namespace UE::UnrealCanvas::WidgetProbe
{
	/** Every FTagMetaData tag in a widget tree, in traversal order. A widget may carry several. */
	UNREALCANVASVIEWERS_API TArray<FString> Tags(const TSharedRef<SWidget>& Widget);

	/** Every piece of text a widget tree is currently displaying, empty strings included -- "it drew
	 *  nothing" is an answer a caller may need to tell apart from "there was no text widget". */
	UNREALCANVASVIEWERS_API TArray<FString> Texts(const TSharedRef<SWidget>& Widget);

	UNREALCANVASVIEWERS_API int32 CountTag(const TArray<FString>& InTags, const TCHAR* Tag);

	/**
	 * The first widget in the tree carrying Tag, or null.
	 *
	 * For the assertions a tag list cannot make: whether a button is ENABLED, and what happens when it
	 * is pressed. Both are the difference between a panel that is drawn and one that works, and
	 * neither is visible in a traversal of what is on screen.
	 */
	UNREALCANVASVIEWERS_API TSharedPtr<SWidget> Find(const TSharedRef<SWidget>& Widget, const FString& Tag);

	/**
	 * How many widgets carrying Tag are currently enabled.
	 *
	 * A question about widget STATE, so it cannot come off the tag list: a dead Generate button and a
	 * live one are tagged identically, and a face whose trigger is disabled looks operable and is not.
	 */
	UNREALCANVASVIEWERS_API int32 CountEnabledTagged(const TSharedRef<SWidget>& Widget, const TCHAR* Tag);
}
