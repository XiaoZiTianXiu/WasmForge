// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RigVMAssetViewMenuContext.generated.h"

namespace UE::UAF::Editor
{
	class SRigVMAssetView;
}

UCLASS()
class URigVMAssetViewMenuContext : public UObject
{
	GENERATED_BODY()

	friend class UE::UAF::Editor::SRigVMAssetView;
	
	// The RigVM asset view that we are editing
	TWeakPtr<UE::UAF::Editor::SRigVMAssetView> RigVMAssetView;
};