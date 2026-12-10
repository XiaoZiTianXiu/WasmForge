// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigDynamicsColliderComponent.h"

#include "RigDynamicsObjectVersion.h"

//======================================================================================================================
void FRigDynamicsColliderComponent::Save(FArchive& Ar)
{
	Ar.UsingCustomVersion(FRigDynamicsObjectVersion::GUID);

	FRigBaseComponent::Save(Ar);
	Ar << Shapes;
}

//======================================================================================================================
void FRigDynamicsColliderComponent::Load(FArchive& Ar)
{
	FRigBaseComponent::Load(Ar);

	if (Ar.CustomVer(FRigDynamicsObjectVersion::GUID) >= FRigDynamicsObjectVersion::HelperStructs)
	{
		Ar << Shapes;
	}
	else
	{
		Ar << Shapes.Boxes;
		Ar << Shapes.Capsules;
		Ar << Shapes.Planes;
	}
}
