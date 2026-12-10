// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IMovieSceneEditingContextLayerResolver.h"
#include "Misc/Optional.h"
#include "Modules/ModuleInterface.h"
#include "ToolsetCore/ToolsetRegistration.h"

class FMixedControlRigBakeProvider;

namespace UE::MovieScene
{

class FMixedControlRigLayerResolver : public IMovieSceneEditingContextLayerResolver
{
public:
	virtual UObject* ResolveEditingContextToMixerLayer(
		const UMovieSceneEntitySystemLinker* Linker,
		const UObject* EditingContext) const override;
};

class FMovieSceneMixedControlRigEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	FMixedControlRigLayerResolver LayerResolver;
	TUniquePtr<FMixedControlRigBakeProvider> BakeProvider;
	TOptional<UE::Toolset::FToolsetRegistration> LibraryToolsetRegistration;
};

} // namespace UE::MovieScene
