// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "CoreTypes.h"

/**
 * A module's direct link dependencies, compiled into a monolithic program whose target sets
 * TargetRules.bSupportDelayedCompiledInTypes. UnrealBuildTool generates one table listing every module linked into the
 * program, compiled into its Projects module, so the program can tell which modules a module's code can reach without
 * reading a file. Modular builds have none: loading a module's library already brings in what it links against.
 *
 * The table registers itself during static initialization; it is complete once main starts and is only read after that.
 */
struct FCompiledInModuleDependencies
{
	/** The module the dependencies belong to */
	const TCHAR* ModuleName;

	/** The modules it links against directly (public and private dependencies, not include-path or dynamically loaded ones) */
	TConstArrayView<const TCHAR*> Dependencies;

	/** Registers the program's table. UnrealBuildTool generates the only instance; the table must outlive the program. */
	struct FRegistrar
	{
		CORE_API explicit FRegistrar(TConstArrayView<FCompiledInModuleDependencies> InTable);
	};

	/** Every module linked into the program, in no particular order, or nothing when the program has no table */
	static CORE_API TConstArrayView<FCompiledInModuleDependencies> GetAll();
};
