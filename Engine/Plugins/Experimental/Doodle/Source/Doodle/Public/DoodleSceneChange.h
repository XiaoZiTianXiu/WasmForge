// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "DoodleScene.h"
#include "Misc/Change.h"
#include "Templates/UniquePtr.h"

#define UE_API DOODLE_API

class UObject;

namespace UE::Doodle
{

/** Fast undo/redo of the scene of a doodle scene object. Used with GUndo->StoreUndo. */
class FSceneChange : public FSwapChange
{
public:
	/** Takes the scene the object should have once this change executes, e.g. a copy of the object's scene from before modifying it */
	UE_API explicit FSceneChange(FDoodleScene&& InScene);

	//~ Begin FChange
	UE_API virtual TUniquePtr<FChange> Execute(UObject* InObject) override;
	UE_API virtual FString ToString() const override;
	UE_API virtual SIZE_T GetSize() const override;
	//~ End FChange

private:
	FDoodleScene Scene;

	/** Approximate number of bytes this change holds, so that the transaction buffer can account for big scenes */
	SIZE_T Size = 0;
};

} // UE::Doodle

#undef UE_API
