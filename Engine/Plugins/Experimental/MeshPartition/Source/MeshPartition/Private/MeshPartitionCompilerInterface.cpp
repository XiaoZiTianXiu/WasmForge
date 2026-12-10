// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
 
#include "MeshPartitionCompilerInterface.h"

namespace UE::MeshPartition
{
IMeshPartitionCompilerInterface* IMeshPartitionCompilerInterface::RegisteredCompiler = nullptr;

IMeshPartitionCompilerInterface* IMeshPartitionCompilerInterface::Get()
{
	return RegisteredCompiler;
}

void IMeshPartitionCompilerInterface::RegisterMegaMeshCompiler(IMeshPartitionCompilerInterface* Compiler)
{
	ensure(RegisteredCompiler == nullptr);
	RegisteredCompiler = Compiler;
}

void IMeshPartitionCompilerInterface::UnregisterMegaMeshCompiler(IMeshPartitionCompilerInterface* Compiler)
{
	if (ensure(RegisteredCompiler == Compiler))
	{
		RegisteredCompiler = nullptr;
	}
}

IMeshPartitionCompilerInterface::~IMeshPartitionCompilerInterface()
{
	// unregister on destruction, if it hasn't already been
	if (RegisteredCompiler == this)
	{
		UnregisterMegaMeshCompiler(this);
	}
}
} // namespace UE::MeshPartition
