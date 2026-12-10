// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EntitySystem/MovieSceneEntitySystemLinker.h"

namespace UE
{
namespace MovieScene
{

/*  */
template<typename ExtensionType>
struct TSharedEntitySystemLinkerExtension : public TSharedFromThis<ExtensionType>
{
protected:

	explicit TSharedEntitySystemLinkerExtension(UMovieSceneEntitySystemLinker* Linker)
		: WeakLinker(Linker)
	{
		Linker->AddExtension(ExtensionType::GetExtensionID(), static_cast<ExtensionType*>(this));
	}

	virtual ~TSharedEntitySystemLinkerExtension()
	{
		if (UMovieSceneEntitySystemLinker* Linker = WeakLinker.Get())
		{
			Linker->RemoveExtension(ExtensionType::GetExtensionID());
		}
	}

	TWeakObjectPtr<UMovieSceneEntitySystemLinker> WeakLinker;
};


} // namespace MovieScene
} // namespace UE
