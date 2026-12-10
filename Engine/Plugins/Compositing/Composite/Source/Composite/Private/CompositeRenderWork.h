// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CompositeActor.h"

namespace UE::Composite::Private
{
	/** Build frame-owned render work from the actor's authored stack. Shared by actor submission and module-local tests. */
	UE::CompositeCore::FRenderWork GatherFrameRenderWork(
		const ACompositeActor& InCompositeActor,
		const TMap<TWeakObjectPtr<const UCompositePassBase>, FSceneCaptureComponentArray>& InSceneCapturesPerPass);
}
