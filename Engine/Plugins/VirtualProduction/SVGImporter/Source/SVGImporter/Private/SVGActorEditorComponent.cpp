// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_EDITOR
#include "SVGActorEditorComponent.h"
#include "SVGActor.h"

ASVGActor* USVGActorEditorComponent::GetSVGActor() const
{
	if (ASVGActor* SVGActor = GetTypedOuter<ASVGActor>())
	{
		return SVGActor;
	}

	return nullptr;
}
#endif
