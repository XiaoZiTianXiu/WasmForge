// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AdvancedPreviewScene.h"

namespace UE::PoseSearch
{
	class FDatabaseEditor;

	class FDatabasePreviewScene : public FAdvancedPreviewScene
	{
	public:

		FDatabasePreviewScene(
			ConstructionValues CVs,
			const TSharedRef<FDatabaseEditor>& Editor);
		~FDatabasePreviewScene() = default;

		virtual void Tick(float InDeltaTime) override;

		TSharedRef<FDatabaseEditor> GetEditor() const
		{
			return EditorPtr.Pin().ToSharedRef();
		}

	private:

		/** The asset editor we are embedded in */
		TWeakPtr<FDatabaseEditor> EditorPtr;
	};
}

