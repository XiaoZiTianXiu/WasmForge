// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace CrossCU
{

int SomeFunction(int X);

struct FLargeStruct
{
	int Ints[32];

	static int Sum(FLargeStruct Struct);
};

} // CrossCU
