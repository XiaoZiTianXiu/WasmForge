// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Decorations/IMovieSceneDecorationMenuProvider.h"

FName IMovieSceneDecorationMenuProvider::GetModularFeatureName()
{
	static FName FeatureName = FName(TEXT("MovieSceneDecorationProvider"));
	return FeatureName;
}

IMovieSceneDecorationMenuProvider::~IMovieSceneDecorationMenuProvider()
{
}
