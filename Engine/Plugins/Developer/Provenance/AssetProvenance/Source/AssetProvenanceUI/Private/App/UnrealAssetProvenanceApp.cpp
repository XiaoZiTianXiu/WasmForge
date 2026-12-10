// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "App/UnrealAssetProvenanceApp.h"

namespace UE::AssetProvenanceUI
{
FUnrealAssetProvenanceApp::FUnrealAssetProvenanceApp(AssetProvenance::IUnrealAssetProvenanceManager& InManager)
	: UnstorableSensitiveDataNotifier(InManager)
{
}
}
