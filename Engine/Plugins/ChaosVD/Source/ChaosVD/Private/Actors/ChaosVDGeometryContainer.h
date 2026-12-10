// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameFramework/Actor.h"
#include "UObject/ObjectPtr.h"
#include "ChaosVDScene.h"
#include "Templates/SharedPointer.h"

#include "ChaosVDGeometryContainer.generated.h"

/** Actor that contains Static Mesh Components used to visualize the geometry we generated from the recorded data */
UCLASS()
class AChaosVDGeometryContainer : public AActor
{
	GENERATED_BODY()

public:
	AChaosVDGeometryContainer();

	virtual void SetScene(TWeakPtr<FChaosVDScene> InScene)
	{
		SceneWeakPtr = InScene;
	}

	TSharedPtr<FChaosVDScene> GetScene() const 
	{
		return SceneWeakPtr.Pin();
	}

	void CleanUp();

protected:
	TWeakPtr<FChaosVDScene> SceneWeakPtr;
};