// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ActorFactoryGeometryCacheAbcFile.h"
#include "GeometryCacheAbcFileActor.h"

UActorFactoryGeometryCacheAbcFile::UActorFactoryGeometryCacheAbcFile()
{
	DisplayName = FText::FromString( "Geometry Cache Abc File" );
	NewActorClass = AGeometryCacheAbcFileActor::StaticClass();
	bUseSurfaceOrientation = true;
}
