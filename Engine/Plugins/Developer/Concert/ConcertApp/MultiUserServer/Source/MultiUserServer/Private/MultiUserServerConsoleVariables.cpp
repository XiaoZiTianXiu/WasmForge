// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MultiUserServerConsoleVariables.h"


TAutoConsoleVariable<bool> UE::MultiUserServer::ConsoleVariables::CVarLogActivityDependencyGraphOnDelete(TEXT("MultiUserServer.LogActivityDependencyGraphOnDelete"), false, TEXT("When a user requests to delete any activity, log the dependency graph (in GraphViz format)"));
