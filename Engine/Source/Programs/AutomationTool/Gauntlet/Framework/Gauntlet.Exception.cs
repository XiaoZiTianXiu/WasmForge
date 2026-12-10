// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace Gauntlet
{
	public class TestException : System.Exception
	{
		public TestException(string Msg)
				: base(Msg)
		{
		}

		public TestException(string Message, System.Exception InnerException)
			: base(Message, InnerException)
		{
		}

		public TestException(string Format, params object[] Args)
				: base(string.Format(Format, Args))
		{
		}
	}

	public class NonCriticalTestException : TestException
	{
		public NonCriticalTestException(string Msg) : base(Msg)
		{
		}

		public NonCriticalTestException(string Message, System.Exception InnerException)
			: base(Message, InnerException)
		{
		}

		public NonCriticalTestException(string Format, params object[] Args)
			: base(string.Format(Format, Args))
		{
		}
	}

	public class DeviceException : TestException
	{
		public DeviceException(string Msg)
				: base(Msg)
		{
		}

		public DeviceException(string Message, System.Exception InnerException)
			: base(Message, InnerException)
		{
		}

		public DeviceException(string Format, params object[] Args)
				: base(Format, Args)
		{
		}
	}

    /// <summary>
	/// Exception class to be used for errors that stop the test case, but are not specifically a
	/// failure of the behavior being tested.  For instance, setup issues or system/environment problems.
	/// </summary>
	public class InterruptTestException : TestException
    {
        public InterruptTestException(string Msg) : base(Msg)
        {
        }

        public InterruptTestException(string Message, System.Exception InnerException)
            : base(Message, InnerException)
        {
        }
    }
}
