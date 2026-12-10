// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

namespace UE::KnowledgeBase::Discovery
{
	/**
	 * Registers a markdown base for every marker file under the known roots, plus every config-declared
	 * root. Only marker files are read; the directory walk happens on first query.
	 */
	void RegisterDiscoveredBases();
}
