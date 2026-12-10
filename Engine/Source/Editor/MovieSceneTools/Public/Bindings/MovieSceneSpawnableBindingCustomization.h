// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "Templates/SharedPointer.h"
#include "UObject/ObjectPtr.h"

class IDetailLayoutBuilder;
class IPropertyHandle;
class UMovieScene;

class FMovieSceneSpawnableBindingCustomization : public IDetailCustomization
{
public:

	FMovieSceneSpawnableBindingCustomization(UMovieScene* InMovieScene, FGuid InBindingGuid)
		: MovieScene(InMovieScene)
		, BindingGuid(InBindingGuid)
	{}

	static MOVIESCENETOOLS_API TSharedRef<IDetailCustomization> MakeInstance(UMovieScene* InMovieScene, FGuid InBindingGuid);
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;


private:

	void OnSpawnOwnershipChanged();
	TObjectPtr<UMovieScene> MovieScene = nullptr;
	FGuid BindingGuid;

	TSharedPtr<IPropertyHandle> SpawnOwnershipProperty;
};
