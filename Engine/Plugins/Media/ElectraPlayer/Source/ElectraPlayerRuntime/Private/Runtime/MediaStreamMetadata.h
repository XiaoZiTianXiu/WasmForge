// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MP4Metadata.h"

namespace Electra
{

// We use the mp4 metadata parser as-is for now.
using FMetadataParser = MP4Utilities::FMP4MetadataParser;

} // namespace Electra
