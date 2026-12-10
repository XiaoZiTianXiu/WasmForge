// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaDelegates.h"
#include "MediaUtilsPrivate.h"

#if UE_MEDIAUTILS_DEVELOPMENT_DELEGATE

FMediaDelegates::FOnSampleDiscardedDelegate FMediaDelegates::OnSampleDiscarded_RenderThread;
FMediaDelegates::FOnPreSampleRenderDelegate FMediaDelegates::OnPreSampleRender_RenderThread;

#endif //UE_MEDIAUTILS_DEVELOPMENT_DELEGATE

FMediaDelegates::FOnSampleRenderedDelegate FMediaDelegates::OnSampleRendered_RenderThread;
FMediaDelegates::FOnMediaTextureResourceReleasedDelegate FMediaDelegates::OnMediaTextureResourceReleased_RenderThread;