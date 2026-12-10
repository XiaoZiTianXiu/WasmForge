// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UfbxConvert.h"
#include "UfbxParser.h"

#include "InterchangeSceneNode.h"


namespace UE::Interchange::Private
{

Convert::FMeshNameAndUid::FMeshNameAndUid(FUfbxParser& Parser, const ufbx_element& Mesh)
	: Label(Parser.GetMeshLabel(Mesh))
	, UniqueID(Parser.GetMeshUid(Mesh))
{
}

}
