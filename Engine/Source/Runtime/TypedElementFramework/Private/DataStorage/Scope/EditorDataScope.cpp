// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataStorage/Scope/EditorDataScope.h"

namespace UE::Editor::DataStorage::Scope
{

// ============================================================================
// Thread-Local Current Context
// ============================================================================

static thread_local RowHandle GCurrentScope = InvalidRowHandle;

RowHandle GetCurrentScope()
{
	return GCurrentScope;
}

RowHandle SetCurrentScope(RowHandle NewContext)
{
	RowHandle Previous = GCurrentScope;
	GCurrentScope = NewContext;
	return Previous;
}

} // namespace UE::Editor::DataStorage::Scope
