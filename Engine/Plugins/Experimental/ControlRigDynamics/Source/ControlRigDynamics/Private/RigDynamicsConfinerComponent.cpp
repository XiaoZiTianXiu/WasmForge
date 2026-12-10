// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigDynamicsConfinerComponent.h"

#include "RigDynamicsObjectVersion.h"

//======================================================================================================================
void FRigDynamicsConfinerComponent::Save(FArchive& Ar)
{
	Ar.UsingCustomVersion(FRigDynamicsObjectVersion::GUID);

	FRigBaseComponent::Save(Ar);
	Ar << Shapes;
	Ar << Strength;
}

//======================================================================================================================
void FRigDynamicsConfinerComponent::Load(FArchive& Ar)
{
	FRigBaseComponent::Load(Ar);

	Ar << Shapes;
	Ar << Strength;
}
