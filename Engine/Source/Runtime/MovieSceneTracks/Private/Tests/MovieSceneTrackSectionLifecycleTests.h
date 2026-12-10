// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Decorations/IMovieSceneLifetimeDecoration.h"
#include "Tracks/MovieScene3DAttachTrack.h"
#include "Tracks/MovieScene3DPathTrack.h"
#include "Tracks/MovieSceneCustomPrimitiveDataTrack.h"
#include "Tracks/MovieSceneMaterialTrack.h"
#include "Tracks/MovieSceneParticleParameterTrack.h"
#include "Tracks/MovieSceneParticleTrack.h"
#include "Tracks/MovieSceneSubTrack.h"
#include "UObject/Interface.h"
#include "UObject/Object.h"

#include "MovieSceneTrackSectionLifecycleTests.generated.h"

/** Counts the lifetime callbacks a decoration receives so tests can assert they fire exactly once. */
UCLASS(MinimalAPI)
class UTestTrackLifetimeDecoration
	: public UObject
	, public IMovieSceneLifetimeDecoration
{
public:

	GENERATED_BODY()

	void ResetCounters()
	{
		NumReconstruct = 0;
		NumDestroy = 0;
	}

	int32 NumReconstruct = 0;
	int32 NumDestroy = 0;

private:

	virtual void OnReconstruct(UMovieScene* MovieScene) override { ++NumReconstruct; }
	virtual void OnDestroy(UMovieScene* MovieScene) override { ++NumDestroy; }
};

// The subclasses below exist only to observe the track side of the section lifecycle. They add no
// behaviour of their own, so the helper being exercised in each test is the real engine
// implementation inherited from the base track.

UCLASS(MinimalAPI)
class UTestLifecycleSubTrack : public UMovieSceneSubTrack
{
public:

	GENERATED_BODY()

	void ResetCounters() { NumSectionAdded = 0; NumSectionRemoved = 0; }

	int32 NumSectionAdded = 0;
	int32 NumSectionRemoved = 0;

private:

	virtual void OnSectionAddedImpl(UMovieSceneSection* Section) override { ++NumSectionAdded; }
	virtual void OnSectionRemovedImpl(UMovieSceneSection* Section) override { ++NumSectionRemoved; }
};

UCLASS(MinimalAPI)
class UTestLifecycleAttachTrack : public UMovieScene3DAttachTrack
{
public:

	GENERATED_BODY()

	void ResetCounters() { NumSectionAdded = 0; NumSectionRemoved = 0; }

	int32 NumSectionAdded = 0;
	int32 NumSectionRemoved = 0;

private:

	virtual void OnSectionAddedImpl(UMovieSceneSection* Section) override { ++NumSectionAdded; }
	virtual void OnSectionRemovedImpl(UMovieSceneSection* Section) override { ++NumSectionRemoved; }
};

UCLASS(MinimalAPI)
class UTestLifecyclePathTrack : public UMovieScene3DPathTrack
{
public:

	GENERATED_BODY()

	void ResetCounters() { NumSectionAdded = 0; NumSectionRemoved = 0; }

	int32 NumSectionAdded = 0;
	int32 NumSectionRemoved = 0;

private:

	virtual void OnSectionAddedImpl(UMovieSceneSection* Section) override { ++NumSectionAdded; }
	virtual void OnSectionRemovedImpl(UMovieSceneSection* Section) override { ++NumSectionRemoved; }
};

UCLASS(MinimalAPI)
class UTestLifecycleParticleTrack : public UMovieSceneParticleTrack
{
public:

	GENERATED_BODY()

	void ResetCounters() { NumSectionAdded = 0; NumSectionRemoved = 0; }

	int32 NumSectionAdded = 0;
	int32 NumSectionRemoved = 0;

private:

	virtual void OnSectionAddedImpl(UMovieSceneSection* Section) override { ++NumSectionAdded; }
	virtual void OnSectionRemovedImpl(UMovieSceneSection* Section) override { ++NumSectionRemoved; }
};

UCLASS(MinimalAPI)
class UTestLifecycleCustomPrimitiveDataTrack : public UMovieSceneCustomPrimitiveDataTrack
{
public:

	GENERATED_BODY()

	void ResetCounters() { NumSectionAdded = 0; NumSectionRemoved = 0; }

	int32 NumSectionAdded = 0;
	int32 NumSectionRemoved = 0;

private:

	virtual void OnSectionAddedImpl(UMovieSceneSection* Section) override { ++NumSectionAdded; }
	virtual void OnSectionRemovedImpl(UMovieSceneSection* Section) override { ++NumSectionRemoved; }
};

UCLASS(MinimalAPI)
class UTestLifecycleComponentMaterialTrack : public UMovieSceneComponentMaterialTrack
{
public:

	GENERATED_BODY()

	void ResetCounters() { NumSectionAdded = 0; NumSectionRemoved = 0; }

	int32 NumSectionAdded = 0;
	int32 NumSectionRemoved = 0;

private:

	virtual void OnSectionAddedImpl(UMovieSceneSection* Section) override { ++NumSectionAdded; }
	virtual void OnSectionRemovedImpl(UMovieSceneSection* Section) override { ++NumSectionRemoved; }
};

UCLASS(MinimalAPI)
class UTestLifecycleParticleParameterTrack : public UMovieSceneParticleParameterTrack
{
public:

	GENERATED_BODY()

	void ResetCounters() { NumSectionAdded = 0; NumSectionRemoved = 0; }

	int32 NumSectionAdded = 0;
	int32 NumSectionRemoved = 0;

private:

	virtual void OnSectionAddedImpl(UMovieSceneSection* Section) override { ++NumSectionAdded; }
	virtual void OnSectionRemovedImpl(UMovieSceneSection* Section) override { ++NumSectionRemoved; }
};
