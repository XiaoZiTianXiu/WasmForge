// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Pch.h"
#include "Asio.h"

#if defined(_MSC_VER)
#	include <malloc.h>
#else
#	include <alloca.h>
#endif

TS_ASIO_INCLUDE_BEGIN
#include "asio/impl/src.hpp"
TS_ASIO_INCLUDE_END

/* vim: set noexpandtab : */
