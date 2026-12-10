// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/Math/VQVTransform.h"

namespace UE::UAF
{
	template<> const FVQVTransformf FVQVTransformf::AdditiveIdentity(FQuat4f(0.0f, 0.0f, 0.0f, 1.0f), FVector3f(0.0f), FVector3f(0.0f));
	template<> const FVQVTransformd FVQVTransformd::AdditiveIdentity(FQuat4d(0.0, 0.0, 0.0, 1.0), FVector3d(0.0), FVector3d(0.0));
}
