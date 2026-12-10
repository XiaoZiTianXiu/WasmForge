// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace UE::MetaHuman::Private
{
	// Set by FMetaHumanCharacterSkinMaterials::GetHeadPreviewMaterialInstance.
	inline bool bFacePreviewMaterialsFailed = false;

	// Set by FMetaHumanCharacterSkinMaterials::GetBodyPreviewMaterialInstance.
	inline bool bBodyPreviewMaterialsFailed = false;
}
