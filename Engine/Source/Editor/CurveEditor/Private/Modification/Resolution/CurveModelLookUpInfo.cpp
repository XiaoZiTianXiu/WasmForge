// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modification/Resolution/CurveModelLookUpInfo.h"

#include "CurveEditor.h"
#include "CurveModelIdCache.h"

namespace UE::CurveEditor
{
const FCurveMetaDataIdentifiers* FCurveModelLookUpArgs::GetCurveMetaData() const
{
	FCurveModelIdCache* Cache = CurveEditor.GetCurveMetaDataCache();
	checkSlow(Cache); // Did not call FCurveEditor::InitCurveEditor?
	return Cache ? FindMetaData(*Cache, CurveID) : nullptr;
}
}
