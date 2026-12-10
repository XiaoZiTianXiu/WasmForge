// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DoodleSceneProvider.h"
#include "Bindings/MovieSceneCustomBinding.h"
#include "MovieSceneDoodleBinding.generated.h"

#define UE_API DOODLEMOVIESCENE_API

namespace UE::Doodle
{

class UDoodleSceneObject;
struct FDoodleScene;

UCLASS(MinimalAPI)
class UMovieSceneDoodleBinding : public UMovieSceneCustomBinding, public IDoodleSceneObjectProvider
{
	GENERATED_BODY()

public:
	/** Overwrites the stored scene with the given one */
	UE_INTERNAL UE_API void SetDoodleScene(FDoodleScene&& InScene);

	//~ Begin UMovieSceneCustomBinding
	UE_API virtual FMovieSceneBindingResolveResult ResolveBinding(const FMovieSceneBindingResolveParams& InResolveParams, int32 InBindingIndex, TSharedRef<const UE::MovieScene::FSharedPlaybackState> InSharedPlaybackState) const override;
	UE_API virtual bool SupportsBindingCreationFromObject(const UObject* InSourceObject) const override;
	UE_API virtual UMovieSceneCustomBinding* CreateNewCustomBinding(UObject* InSourceObject, UMovieScene& InOwnerMovieScene) override;
	UE_API virtual FString GetDesiredBindingName() const override;
	UE_API virtual UClass* GetBoundObjectClass() const override;
#if WITH_EDITOR
	UE_API virtual FSlateIcon GetBindingTrackCustomIconOverlay() const override;
	UE_API virtual FText GetBindingTrackIconTooltip() const override;
	UE_API virtual FText GetBindingTypePrettyName() const override;
	UE_API virtual bool CanConvertToPossessable(const FGuid& InGuid, FMovieSceneSequenceIDRef InTemplateID, TSharedRef<const UE::MovieScene::FSharedPlaybackState> InSharedPlaybackState) const override;
#endif
	//~ End UMovieSceneCustomBinding

	//~ Begin IDoodleSceneObjectProvider
#if WITH_EDITOR
	UE_API virtual FText GetSceneDisplayName() const override;
#endif
	UE_API virtual UDoodleSceneObject* GetSceneObject() const override;
	//~ End IDoodleSceneObjectProvider

	//~ Begin UObject
	UE_API virtual bool IsEditorOnly() const override;
	UE_API virtual void PostLoad() override;
	//~ End UObject

private:
	/** Registers this binding to the provider registry */
	void RegisterSceneProvider(const TSharedRef<const UE::MovieScene::FSharedPlaybackState>& InSharedPlaybackState) const;

	/** Finds the binding reference of this binding */
	const FMovieSceneBindingReference* FindBindingReference() const;

	UPROPERTY(Instanced)
	TObjectPtr<UDoodleSceneObject> SceneObject;
};

} // UE::Doodle

#undef UE_API
