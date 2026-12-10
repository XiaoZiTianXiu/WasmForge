// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


class UEdGraphPin;

/** Returns true if the pin is orphan. */
bool IsPinOrphan(const UEdGraphPin &Pin);


/** Allows to perform work when orphaning a pin. */
void OrphanPin(UEdGraphPin& Pin);
