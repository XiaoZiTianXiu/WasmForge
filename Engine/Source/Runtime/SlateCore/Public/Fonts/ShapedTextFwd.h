// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FShapedGlyphSequence;

/** Immutable pointer/reference to a shaped text sequence. This is what gets returned by the font cache, and is used throughout the rest of the rendering pipeline to avoid copying data */
class FShapedGlyphSequence;
typedef TSharedPtr<const FShapedGlyphSequence> FShapedGlyphSequencePtr;
typedef TSharedRef<const FShapedGlyphSequence> FShapedGlyphSequenceRef;
