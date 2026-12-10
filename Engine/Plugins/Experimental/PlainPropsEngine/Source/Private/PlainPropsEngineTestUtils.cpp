// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PlainPropsEngineTestUtils.h"
#include "PlainPropsEngineBindings.h"
#include "PlainPropsRoundtripTest.h"
#include "PlainPropsTestBindings.h"

namespace PlainProps::UE
{

void BindAllTypes(EBindMode Mode, EBatchType BatchType)
{
	SchemaBindAllTypes(Mode, BatchType);
	CustomBindEngineTypes(Mode);
	CustomBindAnimationTypes(Mode);
	CustomBindNiagaraTypes(Mode);
	CustomBindTestTypes(Mode);
}

} // namespace PlainProps::UE