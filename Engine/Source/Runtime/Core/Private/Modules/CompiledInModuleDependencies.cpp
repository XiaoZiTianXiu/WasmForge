// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/CompiledInModuleDependencies.h"
#include "Misc/AssertionMacros.h"

namespace UE::Core::Private
{
	// Constant-initialized, so the registrar finds it ready whenever it runs during static initialization
	static constinit TConstArrayView<FCompiledInModuleDependencies> GCompiledInModuleDependencies;
}

FCompiledInModuleDependencies::FRegistrar::FRegistrar(TConstArrayView<FCompiledInModuleDependencies> InTable)
{
	checkf(UE::Core::Private::GCompiledInModuleDependencies.IsEmpty(), TEXT("A program has only one table of compiled-in module dependencies"));
	UE::Core::Private::GCompiledInModuleDependencies = InTable;
}

TConstArrayView<FCompiledInModuleDependencies> FCompiledInModuleDependencies::GetAll()
{
	return UE::Core::Private::GCompiledInModuleDependencies;
}
