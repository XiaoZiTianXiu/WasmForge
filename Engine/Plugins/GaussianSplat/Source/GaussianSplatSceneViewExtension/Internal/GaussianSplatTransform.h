// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Matrix.h"

class UGaussianSplatComponent;

namespace GaussianSplat
{
	/** Game-thread local-to-world matrix shared by proxy creation and per-frame updates. */
	GAUSSIANSPLATSCENEVIEWEXTENSION_API FMatrix44f GetComponentLocalToWorld(const UGaussianSplatComponent& Component);
}
