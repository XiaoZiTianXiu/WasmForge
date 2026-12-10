// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace IncludeTool.Support
{
	/// <summary>
	/// Implementation of LineBasedTextWriter which forwards data to a TextWriter instance.
	/// </summary>
	class LineBasedTextWriterWrapper : LineBasedTextWriter
	{
		TextWriter Inner;

		public LineBasedTextWriterWrapper(TextWriter Inner)
		{
			this.Inner = Inner;
		}

		public override void WriteLine(string Line)
		{
			Inner.WriteLine(Line);
		}
	}
}
