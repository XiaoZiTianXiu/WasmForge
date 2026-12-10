// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class UDMMenuContext;
struct FToolMenuSection;

class FDMMediaStreamStageSourceMenuExtender
{
public:
	static FDMMediaStreamStageSourceMenuExtender& Get();

	void Integrate();

private:
	bool bIntegrated = false;

	void ExtendMenu_ChangeSource(FToolMenuSection& InSection);

	void ExtendMenu_AddLayer(FToolMenuSection& InSection);

	void ChangeSourceToMediaStreamFromContext(UDMMenuContext* InMenuContext);

	void AddMediaStreamLayerFromContext(UDMMenuContext* InMenuContext);
};
