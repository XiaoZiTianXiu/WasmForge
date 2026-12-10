# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import os
import flow.cmd
from pathlib import Path

#-------------------------------------------------------------------------------
class Prompt(flow.cmd.Cmd):
    """ Used to collect key/value pairs for tags in the prompt. """
    format = flow.cmd.Opt("none", "Output format. Options; none,sh")

    class Context(object):
        def read_tags(self):
            for k in dir(self):
                v = getattr(self, k)
                if not k.startswith("_") and isinstance(v, str):
                    yield k, v

    def main(self):
        context = Prompt.Context()
        self.prompt(context)

        # Should we format the output in a particular way?
        if self.args.format == "sh":
            print(*(f"{k}='{v}'" for k, v in context.read_tags()), end="")
            return

        # Just print the tags in a friendly manner
        for key, value in context.read_tags():
            print(key, "=", value)

    def prompt(self, context):
        try:
            home = str(Path.home() if os.name != "nt" else "*")
        except RuntimeError:
            home = ""

        cwd = Path(".").absolute()
        cwd = str(cwd)
        if cwd.startswith(home):
            cwd = cwd.replace(home, "~");

        context.FLOW_CWD = cwd
        context.CWD = cwd
