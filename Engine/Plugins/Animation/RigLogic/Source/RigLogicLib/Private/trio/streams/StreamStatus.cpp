// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "trio/streams/StreamStatus.h"

#include "trio/Stream.h"

namespace trio {

#ifdef __clang__
    #pragma clang diagnostic push
    #pragma clang diagnostic ignored "-Wglobal-constructors"
#endif
sc::StatusProvider StreamStatus::status{BoundedIOStream::OpenError,
                                        BoundedIOStream::ReadError,
                                        BoundedIOStream::WriteError,
                                        BoundedIOStream::AlreadyOpenError,
                                        BoundedIOStream::SeekError};
#ifdef __clang__
    #pragma clang diagnostic pop
#endif

}  // namespace trio
