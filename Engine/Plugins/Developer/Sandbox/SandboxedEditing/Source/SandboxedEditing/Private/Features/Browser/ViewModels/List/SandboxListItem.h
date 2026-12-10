// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Models/SandboxInfo.h"

namespace UE::SandboxedEditing
{
/** A single item displayed in the SSandboxListView. */
class FSandboxListItem
{
public:
	
	/** Basic info about the sandbox */
	FSandboxInfo SandboxInfo;

	explicit FSandboxListItem(FSandboxInfo SandboxInfo)
		: SandboxInfo(MoveTemp(SandboxInfo))
	{}
};
}

