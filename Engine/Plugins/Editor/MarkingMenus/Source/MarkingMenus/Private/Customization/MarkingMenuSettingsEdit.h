// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Delegates/Delegate.h"
#include "Internationalization/Text.h"
#include "Templates/FunctionFwd.h"

class UMarkingMenuUserSettings;

/** The one path that changes the user's marking menu preferences, shared by the customization panel and scripting. */
namespace UE::MarkingMenus::Private
{
	/**
	 * Runs InEdit on a scratch copy of the settings CDO and, when it changed a config property, applies the result to the
	 * CDO as one undo step named InTransactionName, saves the global user config and re-syncs the custom menus. An edit
	 * that changes nothing records no undo step. InEdit runs exactly once, so values it captures (a new id, an entry
	 * name) match what was stored. This does not broadcast OnUserSettingsChanged.
	 * @return True when the settings changed.
	 */
	bool EditUserSettings(const FText& InTransactionName, TFunctionRef<void(UMarkingMenuUserSettings&)> InEdit);

	/** Saves the settings to the global user config and re-syncs the custom menus and their triggers with them. */
	void SaveAndSyncUserSettings(UMarkingMenuUserSettings& InOutSettings);

	/** Broadcast when the settings change by anything other than the panel's own edits (script edits, undo and redo, the settings editor, a config restore), so the panel can redraw. */
	FSimpleMulticastDelegate& OnUserSettingsChanged();
}
