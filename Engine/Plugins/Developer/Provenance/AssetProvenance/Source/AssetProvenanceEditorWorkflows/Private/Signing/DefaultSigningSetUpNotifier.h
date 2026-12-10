// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/UnrealTemplate.h"

namespace UE::AssetProvenance { struct FDefaultSigningSetUpEvent; }

namespace UE::AssetProvenanceEditorWorkflows
{
/** Tells the user when AssetProvenance set up signing with generated credentials, or failed to. */
class FDefaultSigningSetUpNotifier : public FNoncopyable
{
public:

	FDefaultSigningSetUpNotifier();
	~FDefaultSigningSetUpNotifier();

private:

	void HandleDefaultSigningSetUp(const AssetProvenance::FDefaultSigningSetUpEvent& InEvent);
};
}
