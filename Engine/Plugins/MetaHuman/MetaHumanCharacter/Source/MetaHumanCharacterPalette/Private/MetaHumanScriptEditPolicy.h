// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

class UObject;

namespace UE::MetaHuman::Private
{
#if WITH_EDITOR
	/**
	 * Returns true if a script or Blueprint may directly edit Target, which is a Collection, an
	 * Instance or an object owned by one.
	 *
	 * In the editor, Collection assets, Instance assets and editing session staged copies must be
	 * edited through a session handle. An Instance owned by a Collection follows its Collection.
	 * Other objects, such as Collections owned by a MetaHuman Character and transient Instances,
	 * may be edited directly.
	 *
	 * If the edit isn't allowed, raises a script error that names Operation and ends
	 * with Alternative, a sentence telling the caller what to do instead, and returns false.
	 */
	bool CanScriptDirectlyEdit(const UObject* Target, const TCHAR* Operation, const TCHAR* Alternative);
#endif // WITH_EDITOR
}
