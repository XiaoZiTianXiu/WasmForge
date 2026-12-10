// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

template<typename T>
class TMediaNoncopyable
{
protected:
	TMediaNoncopyable() = default;
	~TMediaNoncopyable() = default;
private:
	TMediaNoncopyable(const TMediaNoncopyable&) = delete;
	TMediaNoncopyable& operator = (const TMediaNoncopyable&) = delete;
};
