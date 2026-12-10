// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieRenderPipelineCoreObjectVersion.h"

#include "Serialization/CustomVersion.h"

const FGuid FMovieRenderPipelineCoreObjectVersion::GUID = FGuid(0x81A1B2B3, 0xAF127711, 0xE211B0B2, 0x1D235409);
FCustomVersionRegistration GRegisterMovieRenderPipelineCoreObjectVersion(FMovieRenderPipelineCoreObjectVersion::GUID, FMovieRenderPipelineCoreObjectVersion::LatestVersion, TEXT("MovieRenderPipelineCoreObjectVersion"));