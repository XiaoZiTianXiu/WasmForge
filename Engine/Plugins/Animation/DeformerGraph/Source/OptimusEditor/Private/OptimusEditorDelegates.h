// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"


class UOptimusNodeGraph;

// A collection of delegates used by the Optimus editor.

/// A simple delegate that fires when the Optimus when a specific graph should be opened.
DECLARE_DELEGATE_OneParam(FOptimusOpenGraphEvent, UOptimusNodeGraph*);
