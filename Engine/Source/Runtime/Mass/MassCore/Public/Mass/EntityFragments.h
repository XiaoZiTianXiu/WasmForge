// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Mass/EntityElementTypes.h"

#include "EntityFragments.generated.h"

USTRUCT()
struct FTransformFragment : public FMassFragment
{
	GENERATED_BODY()

	FTransformFragment() = default;
	FTransformFragment(const FTransform& InTransform)
		: Transform(InTransform)
	{
	}

	const FTransform& GetTransform() const
	{
		return Transform;
	}

	void SetTransform(const FTransform& InTransform)
	{
		Transform = InTransform;
	}

	FTransform& GetMutableTransform()
	{
		return Transform;
	}

protected:
	UPROPERTY()
	FTransform Transform;
};

