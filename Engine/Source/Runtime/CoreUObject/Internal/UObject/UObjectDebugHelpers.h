// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#if !UE_BUILD_SHIPPING

#include "Containers/Utf8String.h"

class UObject;

/**
 * Debug helper functions for UObject inspection in Visual Studio.
 * Callable from the VS Watch/Immediate window at a breakpoint.
 * All symbols are exported from CoreUObject so VS resolves them regardless of
 * which module the breakpoint is in.
 *
 * NOT for use in production code — guarded by !UE_BUILD_SHIPPING.
 */
class UE_INTERNAL FUObjectDebugHelpers
{
public:

	// -------------------------------------------------------------------------
	// JSON Stringify
	// -------------------------------------------------------------------------

	/**
	 * Serializes the given UObject to JSON and returns a reference to the result.
	 * The returned string is a value; each call produces a fresh copy.
	 *
	 * VS Watch/Immediate window:
	 *   FUObjectDebugHelpers::StringifyUObject(myObj)
	 *
	 * For long strings click the magnifier → "Text Visualizer" in the Watch window.
	 *
	 * NOTE: JSON serialization is expensive. This function is intentionally NOT
	 * surfaced in natvis auto-display. Always call it manually from Watch/Immediate.
	 *
	 * Requires the JsonObjectGraph module to have been loaded. If it hasn't been
	 * loaded yet, the function returns an empty string.
	 */
	static COREUOBJECT_API FORCENOINLINE FUtf8String StringifyUObject(const UObject* Obj);

	/** Called by the JsonObjectGraph module on startup to register its stringify implementation. */
	using FStringifyFn = FUtf8String(*)(const UObject*);
	static COREUOBJECT_API void RegisterStringify(FStringifyFn Fn);

	// -------------------------------------------------------------------------
	// Registration — called by system modules to expose singletons to natvis
	// -------------------------------------------------------------------------

	/** Called by FPropertyBagRepository::Get() to register the repo singleton. */
	static COREUOBJECT_API void RegisterPropertyBagRepo(void* Repo);

	/** Called by FOverridableManager::Create() to register the manager singleton. */
	static COREUOBJECT_API void RegisterOverridableManager(void* Mgr);

	// -------------------------------------------------------------------------
	// IDO Lookup
	// -------------------------------------------------------------------------

#if WITH_EDITORONLY_DATA
	/**
	 * Returns the Instance Data Object (IDO) associated with the given UObject, or nullptr.
	 *
	 * VS Watch/Immediate window:
	 *   FUObjectDebugHelpers::FindIDO(myObj)
	 *   (UMyIDOClass*)FUObjectDebugHelpers::FindIDO(myObj)
	 *
	 * IDOs are also surfaced automatically as an [IDO] entry when expanding any
	 * UObject in the Locals/Watch panel (see Unreal.natvis).
	 */
	static COREUOBJECT_API FORCENOINLINE UObject* FindIDO(const UObject* Obj);
#endif // WITH_EDITORONLY_DATA
};

#endif // !UE_BUILD_SHIPPING
