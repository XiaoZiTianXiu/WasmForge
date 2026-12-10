// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointerFwd.h"

class ISequencer;
struct FGuid;

namespace UE::Doodle
{

class UMovieSceneDoodleBinding;

/** Returns true if doodle bindings are allowed to be added to sequences */
bool IsDoodleBindingAllowed();

/** Adds a doodle binding, along with the opacity track that fades it in and out, to the sequencer's focused sequence. Returns true if it was created. */
bool CreateDoodleBinding(TSharedPtr<ISequencer> InSequencer, UMovieSceneDoodleBinding** OutBinding = nullptr, FGuid* OutBindingId = nullptr);

} // UE::Doodle
