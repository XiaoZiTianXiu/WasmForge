// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Json/GLTFJsonMatrix.h"

const FGLTFJsonMatrix2 FGLTFJsonMatrix2::Identity
({
	1, 0,
	0, 1
});

const FGLTFJsonMatrix3 FGLTFJsonMatrix3::Identity
({
	1, 0, 0,
	0, 1, 0,
	0, 0, 1
});

const FGLTFJsonMatrix4 FGLTFJsonMatrix4::Identity
({
	1, 0, 0, 0,
	0, 1, 0, 0,
	0, 0, 1, 0,
	0, 0, 0, 1
});
