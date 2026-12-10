// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class AActor;
class UCompositeLayerBase;
class UCompositePassBase;

namespace Composite::Analytics
{
	/** Records Editor.Usage.Composite.ActorAdded with the actor's class name. */
	void RecordActorAdded(const AActor& Actor);

	/** Records Editor.Usage.Composite.LayerAdded with the layer's class name. */
	void RecordLayerAdded(const UCompositeLayerBase& Layer);

	/** Records Editor.Usage.Composite.PassAdded with the pass's class name. */
	void RecordPassAdded(const UCompositePassBase& Pass);
}
