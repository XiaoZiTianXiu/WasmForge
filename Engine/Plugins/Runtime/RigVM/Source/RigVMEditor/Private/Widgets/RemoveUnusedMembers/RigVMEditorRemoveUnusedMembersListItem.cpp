// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMEditorRemoveUnusedMembersListItem.h"

namespace UE::RigVMEditor
{
	FRigVMEditorRemoveUnusedMembersListItem::FRigVMEditorRemoveUnusedMembersListItem(
		const FName& InMemberName, 
		const bool bInInitiallySelected)
		: MemberName(InMemberName)
		, bSelected(bInInitiallySelected)
	{}
}
