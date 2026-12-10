// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"

/**
 * Menu builder for the repository pickers of the Branch Explorer and the Branch History.
 */
class FLoreModuleMenuBuilder
	: public FMenuBuilder
{
public:
	/**
	 * Constructs the Module Menu Builder.
	 *
	 * @param bInShouldCloseWindowAfterMenuSelection - Whether the window holding this menu is destroyed once the user picks an entry.
	 * @param InCommandList - Maps command infos to the delegates to call for them. Entries added through AddModuleEntry() do not use it.
	 */
	FLoreModuleMenuBuilder(const bool bInShouldCloseWindowAfterMenuSelection = true, TSharedPtr<const FUICommandList> InCommandList = nullptr)
		: FMenuBuilder(bInShouldCloseWindowAfterMenuSelection, InCommandList)
	{
	}

	/**
	 * Adds an entry for a single repository, labelled with the name of the repository and using its root as tool tip.
	 *
	 * @param InRepositoryRoot - Root of the repository the entry represents.
	 * @param InIcon - Icon shown in front of the repository name.
	 * @param InAction - Action to run when the entry is picked.
	 * @param bInIsModified - Whether to show the dot marking changes that have not been checked in.
	 * @param bInIsRewound - Whether to draw the repository name inside a rewound pill.
	 */
	void AddModuleEntry(
		const FString& InRepositoryRoot,
		const FSlateIcon& InIcon,
		const FUIAction& InAction,
		const TAttribute<bool>& bInIsModified = false,
		const TAttribute<bool>& bInIsRewound = false);
};
