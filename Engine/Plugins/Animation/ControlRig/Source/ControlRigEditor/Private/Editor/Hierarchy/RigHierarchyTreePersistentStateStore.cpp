// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigHierarchyTreePersistentStateStore.h"

#include "Editor/Hierarchy/Models/ModularRigHierarchyTreeElement.h"
#include "Editor/Hierarchy/Models/RigHierarchyTreeElement.h"


namespace UE::ControlRigEditor
{
	TAutoConsoleVariable<bool> CVarControlRigHierarchyTreeUsePersistentStateStore(
		TEXT("ControlRig.Editor.EnableRigHierarchyTreePersistentState"),
		true,
		TEXT("When set to true the hierarchy stores and recalls its state during the lifetime of a control rig asset editor whenever it's reconstructed."));

	TSharedPtr<FRigHierarchyTreePersistentStateStore> FRigHierarchyTreePersistentStateStore::Instance;

	FRigHierarchyTreePersistentStateStore& FRigHierarchyTreePersistentStateStore::Get()
	{
		if (!Instance.IsValid())
		{
			Instance = MakeShared<FRigHierarchyTreePersistentStateStore>();
		}

		return *Instance;
	}

	bool FRigHierarchyTreePersistentStateStore::IsFeatureEnabled()
	{
		return CVarControlRigHierarchyTreeUsePersistentStateStore.GetValueOnGameThread();
	}
}
