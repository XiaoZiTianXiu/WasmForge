// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/NameTypes.h"

namespace UE::RigVMEditor
{
	/** An item in the unused members list */
	struct FRigVMEditorRemoveUnusedMembersListItem
	{
		FRigVMEditorRemoveUnusedMembersListItem() = default;
		FRigVMEditorRemoveUnusedMembersListItem(const FName& InMemberName, const bool bInInitiallySelected);

		/** Returns the member name this item stands for */
		const FName& GetMemberName() const { return MemberName; }

		/** Returns true if the item is selected */
		bool IsSelected() const { return bSelected; }

		/** Sets the itetm selected */
		void SetSelected(const bool bInSelected) { bSelected = bInSelected; }

	private:
		/** The member name this item stands for */
		FName MemberName;

		/** If true the item is selected */
		bool bSelected = false;
	};
}
