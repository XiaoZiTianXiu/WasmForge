// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Toolkits/AssetEditorToolkit.h"

class ISequencer;

/**
 * Implements an Editor toolkit for level sequences.
 */
class ILevelSequenceEditorToolkit
	: public FAssetEditorToolkit
{
public:

	/**
	 * Access the sequencer that is displayed on this asset editor UI
	 */
	virtual TSharedPtr<ISequencer> GetSequencer() const = 0;
};
