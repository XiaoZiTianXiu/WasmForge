# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import os
import p4utils
import flow.cmd
from pathlib import Path

#-------------------------------------------------------------------------------
class Change(flow.cmd.Cmd):
    def main(self):
        # Call the main project command (inheritance happens in describe.flow.py)
        primary_dir = super().main()
        if not primary_dir:
            return False

        primary_dir = self.get_p4_dir(primary_dir)

        # early out if p4 isn't detected
        if primary_dir is None:
            return True

        # Help the user by ensure there is a P4CONFIG file
        self.print_info("Perforce environment")
        try:
            import time
            ts = time.perf_counter()
            p4config = p4utils.ensure_p4config(primary_dir)
            if p4config:
                path, created = p4config
                print("Status:", "created" if created else "exists")
                print("Path:", path)
            else:
                self.print_warning("Unabled to find a client from", primary_dir)
                if time.perf_counter() - ts > 5.0:
                    self.print_warning()
                    self.print_warning("Perforce environment checks by '.project' are now disabled")
                    self.print_warning("Delete '<branch_root>/.p4.off.ushell' to reinstate")
                    with (primary_dir / ".p4.off.ushell").open("wt") as out:
                        out.write(".project failed detecting Perforce env")
        except EnvironmentError as e:
            self.print_warning(e)

        return True
