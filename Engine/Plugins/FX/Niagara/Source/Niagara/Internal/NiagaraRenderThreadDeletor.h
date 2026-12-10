// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "NiagaraCommon.h"
#include "RHICommandList.h"
#include "RenderingThread.h"

// Use with unique / shared pointers to ensure the class is deleted on the rendering thread once no references exist
// Example usage: MakeShareable(new FMyClass(), FNiagaraRenderThreadDeletor<FMyClass>())
template<typename TType>
struct FNiagaraRenderThreadDeletor
{
	void operator()(TType* ObjectToDelete) const
	{
		if (IsInRenderingThread())
		{
			delete ObjectToDelete;
		}
		else
		{
			ENQUEUE_RENDER_COMMAND(NiagaraRenderThreadDeletor)
			(
				[ObjectToDelete](FRHICommandListImmediate&)
				{
					delete ObjectToDelete;
				}
			);
		}
	}
};
