// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Features/Browser/ViewModels/Columns/ISearchableColumnBehavior.h"
#include "Templates/SharedPointer.h"

namespace UE::SandboxedEditing
{
class FSandboxListItem;

/** Operations for columns that display sandboxes in the sandbox list view. */
class ISandboxColumnBehavior : public ISearchableColumnBehavior<TSharedPtr<FSandboxListItem>>
{};
}
