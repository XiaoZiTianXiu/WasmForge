// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"

#include "CompositeMediaProfileConsumer.generated.h"

class UTexture;

UINTERFACE(MinimalAPI)
class UCompositeMediaProfileConsumer : public UInterface
{
	GENERATED_BODY()
};

/**
 * Implemented by any Composite object that owns a texture property capable of holding a Media
 * Profile source (a UMediaTexture). Implementing this interface is what wires the object into
 * automatic source activation via UE::Composite::MediaProfileSource::RefreshOpenSources — an automation
 * test (Composite.UnitTests.MediaProfileConsumerCoverage) fails the build if a class exposes a
 * MediaTexture-capable picker but does not implement this interface.
 */
class ICompositeMediaProfileConsumer
{
	GENERATED_BODY()

public:
	/**
	 * Append the textures that should currently be open for Media Profile playback, respecting
	 * any mode gate (e.g. only the clean plate when KeyerSource == CleanPlate). This is the single
	 * source of truth for "what should be playing right now": RefreshOpenSources opens these and
	 * closes any other sources this same object had previously opened. Sources opened by other
	 * objects are never touched, and a source shared with another consumer stays open.
	 */
	virtual void GetActiveMediaProfileTextures(TArray<UTexture*>& OutTextures) const = 0;
};
