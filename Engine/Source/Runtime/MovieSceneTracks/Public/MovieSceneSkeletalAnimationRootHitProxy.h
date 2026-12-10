// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HitProxies.h"
#include "UObject/WeakObjectPtr.h"

class UMovieSceneSkeletalAnimationSection;
class  USkeletalMeshComponent;

struct HMovieSceneSkeletalAnimationRootHitProxy : public HHitProxy
{
	DECLARE_HIT_PROXY( MOVIESCENETRACKS_API );

	TWeakObjectPtr<UMovieSceneSkeletalAnimationSection> AnimSection;
	TWeakObjectPtr<USkeletalMeshComponent> SkelMeshComp;

	MOVIESCENETRACKS_API HMovieSceneSkeletalAnimationRootHitProxy(UMovieSceneSkeletalAnimationSection* InSection, USkeletalMeshComponent* InSkelMeshComp);

	virtual EMouseCursor::Type GetMouseCursor() override;
};

