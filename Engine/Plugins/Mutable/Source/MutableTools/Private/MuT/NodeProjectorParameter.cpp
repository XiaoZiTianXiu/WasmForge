// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "Misc/AssertionMacros.h"
#include "MuR/MutableMath.h"
#include "MuR/Parameters.h"
#include "MuR/Ptr.h"
#include "MuR/RefCounted.h"
#include "MuT/Node.h"
#include "MuT/NodeProjector.h"


namespace UE::Mutable::Private
{
	void NodeProjectorParameter::SetName( const FString& InName )
	{
		Name = InName;
	}


	const FString& NodeProjectorParameter::GetUid() const
	{
		return UID;
	}


	void NodeProjectorParameter::SetUid( const FString& InUid)
	{
		UID = InUid;
	}


    void NodeProjectorParameter::SetDefaultValue( EProjectorType type,
		FVector3f pos,
		FVector3f dir,
		FVector3f up,
		FVector3f scale,
		float projectionAngle )
	{
        Type = type;
        Position = pos;
		Direction = dir;
		Up = up;
        Scale = scale;
        ProjectionAngle = projectionAngle;
    }





}


