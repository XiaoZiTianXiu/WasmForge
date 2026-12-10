// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "RigidPhysics/RigidTyped.h"

#if UE_RIGIDPHYSICS_API_ENABLED

namespace UE::Physics
{
	const FRigidTypeId& IRigidTyped::GetStaticTypeId()
	{
		static const TCHAR* StaticTypeName = TEXT("IRigidTyped");
		static FRigidTypeId StaticTypeId = FRigidTypeId(StaticTypeName, nullptr);
		return StaticTypeId;
	}

	const FRigidTypeId& IRigidTyped::GetTypeId() const
	{
		return IRigidTyped::GetStaticTypeId();
	}
} // namespace UE::Physics

#endif // UE_RIGIDPHYSICS_API_ENABLED
