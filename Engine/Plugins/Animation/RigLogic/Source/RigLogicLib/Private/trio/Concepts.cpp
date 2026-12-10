// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "trio/Concepts.h"

namespace trio {

Readable::~Readable() = default;
Writable::~Writable() = default;
Seekable::~Seekable() = default;
Openable::~Openable() = default;
Closeable::~Closeable() = default;
Controllable::~Controllable() = default;
Bounded::~Bounded() = default;
Buffered::~Buffered() = default;
Resizable::~Resizable() = default;

}  // namespace trio
