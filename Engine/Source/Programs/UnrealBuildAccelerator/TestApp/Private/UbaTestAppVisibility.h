// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// Three actions must execute in the same OS process. Starting a later action in a fresh
// process fails the stage check, so this tests the scheduler's reuse path rather than restarts.
template<typename Char>
int RunVisibilityReuse(const Char* initial, bool (*requestNext)(unsigned int, Char*, unsigned int), int (*runVerb)(const Char*))
{
	if (!requestNext)
		return 90;
	Char arguments[1024];
	unsigned int count = 0;
	do
	{
		if (count == 1024)
			return 91;
		arguments[count] = initial[count];
	} while (initial[count++]);
	for (unsigned int stage = 0; stage != 3; ++stage)
	{
		// "-visibilityReuse=N;verb;verb"
		if (arguments[17] != Char('0' + stage) || arguments[18] != ';')
			return 92;
		Char* verb = arguments + 19;
		while (*verb)
		{
			Char* end = verb;
			while (*end && *end != ';')
				++end;
			bool last = !*end;
			*end = 0;
			if (int result = runVerb(verb))
				return result;
			if (last)
				break;
			verb = end + 1;
		}
		if (!requestNext(0, arguments, 1024))
			return stage == 2 ? 0 : 93;
	}
	return 94;
}

// Runs the ';' separated verbs in place. Returns the first failing verb's result.
template<typename Char>
int RunVerbList(Char* verb, int (*runVerb)(const Char*))
{
	while (*verb)
	{
		Char* end = verb;
		while (*end && *end != ';')
			++end;
		bool last = !*end;
		*end = 0;
		if (int result = runVerb(verb))
			return result;
		if (last)
			break;
		verb = end + 1;
	}
	return 0;
}

template<typename Char>
int CopyArguments(Char (&arguments)[1024], const Char* arg)
{
	unsigned int count = 0;
	do
	{
		if (count == 1024)
			return 91;
		arguments[count] = arg[count];
	} while (arg[count++]);
	return 0;
}

// One action that asks for a next action once and expects none: "-requestNextOnce=verb;verb". Used where the scheduler
// refuses the request (process reuse disabled, or a keyless process), so the action completes when the process exits.
template<typename Char>
int RunRequestNextOnce(const Char* arg, bool (*requestNext)(unsigned int, Char*, unsigned int), int (*runVerb)(const Char*))
{
	if (!requestNext)
		return 90;
	Char arguments[1024];
	if (int result = CopyArguments(arguments, arg))
		return result;
	if (int result = RunVerbList(arguments + 17, runVerb)) // Past "-requestNextOnce="
		return result;
	return requestNext(0, arguments, 1024) ? 95 : 0;
}

// Runs actions for as long as the scheduler hands them to this process, in whatever order: "-reuseAny=verb;verb".
// Every action uses the same form, so it works whether an action lands on a fresh or a reused process.
template<typename Char>
int RunReuseAny(const Char* arg, bool (*requestNext)(unsigned int, Char*, unsigned int), int (*runVerb)(const Char*))
{
	if (!requestNext)
		return 90;
	Char arguments[1024];
	if (int result = CopyArguments(arguments, arg))
		return result;
	while (true)
	{
		if (int result = RunVerbList(arguments + 10, runVerb)) // Past "-reuseAny="
			return result;
		if (!requestNext(0, arguments, 1024))
			return 0;
	}
}
