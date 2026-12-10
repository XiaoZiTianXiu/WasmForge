// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/ActorComponent.h"

#include "MediaComponent.generated.h"

class UMediaPlayer;
class UMediaTexture;

UCLASS(Category="Media", hideCategories=(Media, Activation), MinimalAPI)
class UMediaComponent : public UActorComponent
{
public:
	GENERATED_BODY()

	MEDIAASSETS_API UMediaComponent(const FObjectInitializer& ObjectInitializer);

	/** Get the media player that this component owns */
	UFUNCTION(BlueprintPure, Category="Media")
	MEDIAASSETS_API UMediaPlayer* GetMediaPlayer() const;

	/** Get the media texture that this component owns, bound to its media player. */
	UFUNCTION(BlueprintPure, Category="Media")
	MEDIAASSETS_API UMediaTexture* GetMediaTexture() const;

private:

	MEDIAASSETS_API virtual void OnRegister() override;

private:

	/** This component's media texture */
	UPROPERTY(Category="Media", Instanced, Transient, BlueprintGetter=GetMediaTexture)
	TObjectPtr<UMediaTexture> MediaTexture;

	/** This component's media player */
	UPROPERTY(Category="Media", Instanced, Transient, BlueprintGetter=GetMediaPlayer, Interp)
	TObjectPtr<UMediaPlayer> MediaPlayer;
};
