// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PlainPropsRead.h"
#include "PlainPropsTypes.h"

struct FOverriddenPropertySet;
struct FOverriddenPropertyNode;
enum class EOverriddenPropertyOperation : uint8;
class UStruct;

namespace PlainProps
{
	class FSchemaBindings;
	class FCustomBindings;
}

namespace PlainProps::UE
{
	struct FMetadataBindings;


struct FRestoreContext
{
	const FSchemaBindings& Schemas;
	FCustomBindings& Customs;
	const FMetadataBindings& Metadatas;
	TConstArrayView<FStructId> RuntimeIds;
};

void RestoreStructOverrides(const UStruct* Struct, FStructView StructView, FOverriddenPropertySet& Overrides, const FRestoreContext& Ctx);

void ResetOverriddenPropertyNode(FOverriddenPropertyNode& Node, EOverriddenPropertyOperation Op, TArray<FOverriddenPropertyNode> SubPropertyNodes = TArray<FOverriddenPropertyNode>());

class FScopeRestoreOverrides
{
public:
	FScopeRestoreOverrides(FOverriddenPropertySet* OverriddenProperties);
	~FScopeRestoreOverrides();

private:
	FOverriddenPropertySet* PrevOverrides;
};

FOverriddenPropertySet* GetRestoreOverrides();

} // namespace PlainProps::UE
