// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FName;

namespace UE::Mutable::Private
{
	class FMesh;
}


namespace UE::Mutable::Private
{
	/** Morph Parameter Meshes. Mesh contains the deltas in morph buffer. Deltas are compressed using the engine format. */
	void MeshMorph(FMesh* Mesh, const FName& MorphName, float Factor);
}
