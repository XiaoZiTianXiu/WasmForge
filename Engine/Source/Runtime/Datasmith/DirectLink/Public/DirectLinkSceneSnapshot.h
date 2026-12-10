// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/Set.h"
#include "DirectLinkCommon.h"
#include "Templates/SharedPointer.h"


namespace DirectLink
{
class FElementSnapshot;
class ISceneGraphNode;


class FSceneSnapshot
{
public:
	TMap<FSceneGraphId, TSharedRef<FElementSnapshot>> Elements;
	FSceneIdentifier SceneId;
};


TSet<ISceneGraphNode*> DIRECTLINK_API BuildIndexForScene(ISceneGraphNode* RootElement);
TSharedPtr<FSceneSnapshot> DIRECTLINK_API SnapshotScene(ISceneGraphNode* RootElement);


} // namespace DirectLink
