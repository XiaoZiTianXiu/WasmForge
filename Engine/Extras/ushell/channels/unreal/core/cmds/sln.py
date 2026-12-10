# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import os
import shutil
import unreal
import unrealcmd
import slnutils
import subprocess
import sys
from pathlib import Path

UPROJ_OPT_STR = "Prefer opening active project's .uproject ('--uproj=no' to disable,"
" 'USHELL_UPROJ=yes/no' environment variable to change the default behaviour)."

#-------------------------------------------------------------------------------
def _make_temp_vcxproj(ctx, path, name, target, ubt_args=""):
    eng_dir = ctx.get_engine().get_dir()

    import slnformer
    p = slnformer._Project(name, None)
    p.add_property("ConfigurationType", "Makefile")
    p.add_property("ProjectGuid", p.get_guid())
    p.add_config("Debug")
    p.add_config("DebugGame")
    p.add_config("Development")
    p.add_config("Test")
    p.add_config("Shipping")
    p.add_property("bin_suffix", "-Win64-$(Configuration)", cond="$(Configuration) != 'Development'")
    p.add_property("BuildDir", str(eng_dir / "Build\\BatchFiles"))
    p.set_build_action(f"$(BuildDir)\\Build.bat {target} Win64 $(Configuration) {ubt_args}")
    p.set_rebuild_action(f"$(BuildDir)\\Rebuild.bat {target} Win64 $(Configuration) {ubt_args}")
    p.set_clean_action(f"$(BuildDir)\\Clean.bat {target} Win64 $(Configuration) {ubt_args}")
    p.add_property("NMakeOutput", str(eng_dir / "Binaries\\Win64\\{target}$(bin_suffix).exe"))
    p.add_import("$(VCTargetsPath)/Microsoft.Cpp.Default.props")
    p.add_import("$(VCTargetsPath)/Microsoft.Cpp.props")
    p.add_import("$(VCTargetsPath)/Microsoft.Cpp.targets")

    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "wt") as out:
        p.write(out)

#-------------------------------------------------------------------------------
class _Base(unrealcmd.MultiPlatformCmd):
    def _get_primary_name(self):
        if hasattr(self, "_primary_name"):
            return self._primary_name

        ue_context = self.get_unreal_context()
        engine = ue_context.get_engine()

        name = "UE" + str(engine.get_version_major())
        try:
            ppn_path = engine.get_dir() / "Intermediate/ProjectFiles/PrimaryProjectName.txt"
            if not ppn_path.is_file():
                ppn_path = engine.get_dir() / ("Intermediate/ProjectFiles/M" + "asterProjectName.txt")
            with ppn_path.open("rb") as ppn_file:
                name = ppn_file.read().decode().strip()
        except FileNotFoundError:
            self.print_warning("Project files may be ungenerated")

        self._primary_name = name
        return name

    def _get_sln_path(self):
        ue_context = self.get_unreal_context()
        primary_name = self._get_primary_name()

        candidates = []
        def gather(candidate_dir):
            for ext in (".slnx", ".sln"):
                candidates.append(candidate_dir / (primary_name + ext))

        if project := ue_context.get_project():
            gather(project.get_dir())

        engine = ue_context.get_engine()
        gather(engine.get_dir().parent)

        for candidate in candidates:
            if candidate.is_file():
                return candidate

        return candidates[-1]

    def _get_uproject_path(self):
        ue_context = self.get_unreal_context()

        if project := ue_context.get_project():
            return project.get_path()

    def _open_sln(self):
        if os.name != "nt":
            self.print_error("Opening project files is only supported on Windows")
            return False

        self.print_info("Opening project")
        sln_path = self._get_sln_path()
        print("Path:", sln_path)
        if not os.path.isfile(sln_path):
            self.print_error("Project file not found")
            return False

        print("Enumerating VS instances")
        import vs.dte
        for i, instance in enumerate(vs.dte.running()):
            print(f" {i} ", end="")
            if not (instance_path := instance.get_sln_path()):
                print("no-sln")
                continue
            print(instance_path, end="")

            if sln_path.samefile(instance_path):
                if instance.activate():
                    print(" ...activating")
                    return True
            print()

        os.chdir(os.path.dirname(sln_path))

        run_args = ("cmd.exe", "/c", "start", sln_path)
        shell_open = self.get_exec_context().create_runnable(*run_args)
        return shell_open.run()

#-------------------------------------------------------------------------------
class Generate(_Base):
    """ Generates a Visual Studio solution for the active project. To more
    easily distinguish open solutions from one branch to the next, the generated
    .sln file will be suffixed with the current branch name. Use the '--all'
    option to include all the current branch's projects. To generate-then-open
    invoke as '.sln generate open'."""
    open    = unrealcmd.Arg("", "If this argument is 'open' then open after generating")
    ubtargs = unrealcmd.Arg([str], "Additional arguments pass to UnrealBuildTool")
    notag   = unrealcmd.Opt(False, "Do not tag the solution name with a branch identifier")
    all     = unrealcmd.Opt(False, "Include all the branch's projects")

    def complete_open(self, prefix):
        yield "open"

    def get_exec_context(self):
        context = super().get_exec_context()
        if not self.args.notag:
            context.get_env()["UE_NAME_PROJECT_AFTER_FOLDER"] = "1"
        return context

    def main(self):
        self.use_all_platforms()
        ue_context = self.get_unreal_context()

        exec_context = self.get_exec_context()
        args = ("-ProjectFiles", *self.args.ubtargs)
        if not self.args.all:
            if project := ue_context.get_project():
                args = ("-Project=" + str(project.get_path()), *args)

        self.print_info("Generating project files")
        ubt = ue_context.get_engine().get_ubt()
        for cmd, args in ubt.read_actions(*args):
            cmd = exec_context.create_runnable(cmd, *args)
            ret = cmd.run()
            if ret:
                return ret

        if not self.args.all:
            if project := ue_context.get_project():
                if not (project.get_dir() / "Source").is_dir():
                    int_dir = project.get_dir() / "Intermediate/ProjectFiles"
                    ubt_arg = f"-Project=\"{project.get_path()}\""
                    for target in ("Game", "Client", "Server", "Editor"):
                        vcxproj_path = int_dir / f"ushell_{project.get_name()}{target}.vcxproj"
                        _make_temp_vcxproj(ue_context, vcxproj_path, project.get_name(), "Unreal" + target, ubt_arg)

        if self.args.open == "open":
            return self._open_sln()

#-------------------------------------------------------------------------------
class Open(_Base):
    """ Opens project files in Visual Studio. """

    def get_exec_context(self):
        context = super().get_exec_context()

        # Detect when UE_NAME_PROJECT_AFTER_FOLDER was used to generate the
        # project files and set it to allow tools like UnrealVS to generate
        # the project files consistently.
        primary_parts = self._get_primary_name().split("_", 1)
        if len(primary_parts) > 1:
            ue_context = self.get_unreal_context()
            engine = ue_context.get_engine()
            folder_name = engine.get_dir().parent.parent.name
            if folder_name == primary_parts[1]:
                context.get_env()["UE_NAME_PROJECT_AFTER_FOLDER"] = "1"

        return context

    def main(self):
        self.use_all_platforms()
        return self._open_sln()

#-------------------------------------------------------------------------------
class Open10x(_Base):
    """ Opens a Visual Studio Solution in 10x Editor """

    def main(self):
        if os.name != "nt":
            self.print_error("Opening Visual Studio Solution in 10x Editor is only supported on Windows")
            return False

        self.print_info("Opening solution in 10x Editor")
        sln_path = self._get_sln_path()
        print("Path:", sln_path)
        if not os.path.isfile(sln_path):
            self.print_error("Project file not found")
            return False

        # At the moment there is no env var set for 10x, but Stewart will be adding this for us
        # Assume default install location for now.
        editor_path: str = r"C:\Program Files\PureDevSoftware\10x\10x.exe"
        if not os.path.isfile(sln_path):
            self.print_error("10x.exe not found at default install location")
            return False

        args = (
            sln_path,
        )

        cmd = self.get_exec_context().create_runnable(editor_path, *args)
        result = cmd.launch()
        return True

#-------------------------------------------------------------------------------
class OpenVSCode(unrealcmd.MultiPlatformCmd):
    """ Opens a Visual Studio Code workspace """

    def _get_wokspace_path(self):
        ue_context = self.get_unreal_context()
        engine = ue_context.get_engine()
        engine_dir_name = engine.get_dir().parent.stem

        primary_name = None
        try:
            config = engine.get_ubt().get_configuration()
            config.get_value("ProjectFileGenerator", "PrimaryProjectName")
        except Exception:
            primary_name = "UE5"

        possible_names = []
        if project := ue_context.get_project():
            project_name = project.get_name()
            # could be name of the project itself
            possible_names.append(project_name)
            # if bPrimaryProjectNameFromFolder - could append engine directory name
            possible_names.append(f"{project_name}_{engine_dir_name}")

        # could be just "UE5"
        possible_names.append(primary_name)
        # if UE_NAME_PROJECT_AFTER_FOLDER:
        possible_names.append(f"{primary_name}_{engine_dir_name}")
        # if bPrimaryProjectNameFromFolder:
        possible_names.append(engine_dir_name)

        workspace_dir = engine.get_dir().parent
        if ue_context.get_type() == unreal.ContextType.FOREIGN:
            workspace_dir = ue_context.get_project().get_dir()

        for workspace_name in possible_names:
            workspace_path = workspace_dir / f"{workspace_name}.code-workspace"
            if workspace_path.is_file():
                return workspace_path
        # no project is generated - open as a folder
        return workspace_dir

    def main(self):
        self.print_info("Opening workspace in VSCode")
        workspace_path = self._get_wokspace_path()
        if not os.path.exists(workspace_path):
            self.print_error("Workspace not found")
            return False
        print("Path:", workspace_path)

        code_executable = "code.cmd" if os.name == "nt" else "code"

        args = (
            workspace_path,
        )

        cmd = self.get_exec_context().create_runnable(code_executable, *args)
        result = cmd.launch()
        return True

#-------------------------------------------------------------------------------
class Tiny(_Base):
    """ Quickly generates and opens a tiny solution. Suitable for those who use VS
    just for debugging and an alternative file opener (e.g the fzf-based rmenu). A
    run of '.sln generate' is not required. """

    def _write_primary_name(self):
        if hasattr(self, "_primary_name"):
            return self._primary_name

        ue_context = self.get_unreal_context()
        if (branch := ue_context.get_branch()) is None:
            return

        engine = ue_context.get_engine()
        name = "UE" + str(engine.get_version_major())
        name = name + "_" + ue_context.get_branch().get_name()
        ppn_path = engine.get_dir() / "Intermediate/ProjectFiles/PrimaryProjectName.txt"
        ppn_path.parent.mkdir(parents=True, exist_ok=True)
        with ppn_path.open("wt") as out:
            print(name, file=out)

    def main(self):
        ue_context = self.get_unreal_context()
        branch = ue_context.get_branch()
        if not branch:
            raise EnvironmentError("A branch ius required for a tiny solution")

        self._write_primary_name()

        projects = []
        if branch := ue_context.get_branch():
            for item in branch.read_projects():
                projects += item.parent.glob("Source/*.Target.cs")

        programs = []
        for item in ue_context.glob("Source/Programs/*"):
            programs += item.glob("*.Target.cs")

        import slnformer

        proj_dir = ue_context.get_engine().get_dir()
        proj_dir /= "Intermediate/ProjectFiles/TinySln"

        former = slnformer.Sln(self._get_sln_path(), proj_dir)

        tiny_proj = former.add_project("_tiny", makefile=False)
        tiny_proj.add_config("Debug")
        tiny_proj.add_config("Development")
        tiny_proj.add_property("ushell_bin_suffix", "-Win64-$(Configuration)", cond="$(Configuration) != 'Development'")
        tiny_proj.add_property("ushell_bin_prefix", "../../../")
        tiny_proj.add_property("ushell_bin", "$(ushell_bin_prefix)Binaries/Win64/$(ushell_target)$(ushell_bin_suffix).exe")
        tiny_proj.add_property("NMakeOutput", "$(ushell_bin)")
        tiny_proj.set_build_action("cd $(ushell_dir) &amp; .build target $(ushell_target) win64 $(Configuration.ToLower())")
        tiny_proj.set_rebuild_action("cd $(ushell_dir) &amp; $(NMakeCleanCommandLine) &amp; $(NMakeBuildCommandLine)")
        tiny_proj.set_clean_action("cd $(ushell_dir) &amp; $(NMakeBuildCommandLine) --clean")
        tiny_proj.add_property("FLOW_SID", "")
        tiny_proj.add_import("$(VCTargetsPath)/Microsoft.Cpp.Default.props")
        tiny_proj.add_import("$(VCTargetsPath)/Microsoft.Cpp.props")
        tiny_proj.add_import("$(VCTargetsPath)/Microsoft.Cpp.targets")

        def prep_proj(proj, context_dir):
            target = proj.get_name().replace(".vcxproj", "")
            proj.add_import(tiny_proj.get_name())
            proj.add_property("ushell_target", target)
            proj.add_property("ushell_dir", str(context_dir))

        for project in projects:
            proj_dir = project.parent.parent
            proj_name = project.name[:-10]
            folder = former.add_folder(proj_dir.name)
            proj = folder.add_project(proj_name)
            prep_proj(proj, proj_dir)

        folder = former.add_folder("_programs")
        for program in programs:
            prog_dir = project.parent
            prog_name = program.name[:-10]
            prog_index = folder.add_folder(prog_name[0].lower())
            proj = prog_index.add_project(prog_name)
            prep_proj(proj, prog_dir)

        former.write()

        self.print_info("Creating a tiny solution");
        print("Sln path:", self._get_sln_path())
        print("Dir:", proj_dir)
        print("Projects:", len(projects))
        print("Programs:", len(programs))

        return self._open_sln()



#-------------------------------------------------------------------------------
class File(_Base):
    """ Finds a suitable VS instance and opens the given file """
    filepath    = unrealcmd.Arg(Path, "Path of the file to open")
    line        = unrealcmd.Arg(-1, "Optional line number to open")
    focus       = unrealcmd.Opt(False, "Bring VS into the foreground (unreliably)")

    def main(self):
        if not self.args.filepath.is_file():
            self.print_error(f"Invalid file path '{self.args.filepath}'")
            return False

        import vs.dte
        vs_instances = list(vs.dte.running())
        if not vs_instances:
            self.print_error("No VS instances appear to be running")
            return False

        target_vs = None
        if len(vs_instances) > 1:
            try:
                sln_path = self._get_sln_path()
                print("Using:", sln_path)
            except EnvironmentError:
                sln_path = None

            if sln_path.is_file():
                for instance in vs_instances:
                    candidate = instance.get_sln_path()
                    if candidate and sln_path.samefile(candidate):
                        target_vs = instance
                        break
        else:
            target_vs = vs_instances[0]

        if not target_vs:
            self.print_error("No suitable VS instance found from a total of " + str(len(vs_instances)))
            return False

        file_path = self.args.filepath.absolute()
        if not target_vs.open_file(str(file_path), self.args.line):
            self.print_error("Something went wrong asking VS to open the file")
            return False

        if self.args.focus:
            target_vs.activate()


#-------------------------------------------------------------------------------
class OpenVS(_Base):
    """ Opens a solution in Visual Studio. """
    uproj = unrealcmd.Opt((None, "yes", "no"), UPROJ_OPT_STR)

    def main(self):
        if os.name != "nt":
            self.print_error("Opening a solution in Visual Studio is only supported on Windows")
            return False

        self.print_info("Opening solution in Visual Studio")

        use_uproj = slnutils.use_uproj(self.args)

        if use_uproj:
            sln_path = self._get_uproject_path()
            if sln_path:
                sln_path = sln_path.parent
        else:
            sln_path = self._get_sln_path()

        print("Path:", sln_path)

        if use_uproj:
            if not sln_path:
                self.print_error("Project path not found")
                return False
        else:
            if not os.path.isfile(sln_path):
                self.print_error("Project file not found")
                return False

        args = (
            sln_path,
        )

        run_args = ("cmd.exe", "/d", "/c", "start devenv", sln_path)
        shell_open = self.get_exec_context().create_runnable(*run_args)
        return shell_open.run()


#-------------------------------------------------------------------------------
class OpenRider(_Base):
    """ Opens a solution in Rider. """
    uproj = unrealcmd.Opt((None, "yes", "no"), UPROJ_OPT_STR)

    def main(self):
        if os.name != "nt":
            self.print_error("Opening a solution in Rider is only supported on Windows")
            return False

        self.print_info("Opening solution in Rider")

        use_uproj = slnutils.use_uproj(self.args)

        if use_uproj:
            sln_path = self._get_uproject_path()
        else:
            sln_path = self._get_sln_path()

        print("Path:", sln_path)
        if not os.path.isfile(sln_path):
            self.print_error("Project file not found")
            return False

        run_args = ("cmd.exe", "/d", "/c", slnutils.find_rider_bin(), sln_path)

        try:
            print("Launching Rider:", *run_args)
            proc = subprocess.Popen(run_args)
            return True
        except Exception as e:
            print("!! Failed launching Rider:", str(e))
            return False

class OpenXcode(_Base):
    """ Opens a workspace in Xcode. """
    platform = unrealcmd.Arg("Mac", "Platform to open (default = Mac)")

    platform_to_workspace = {
        "mac": "UE5 (Mac).xcworkspace",
        "ios": "UE5 (IOS).xcworkspace",
        "tvos":"UE5 (TVOS).xcworkspace",
        "visionos": "UE5 (VisionOS).xcworkspace"
    }

    def main(self):
        if sys.platform != "darwin":
            self.print_error("Opening a solution in Xcode is only supported on Mac")
            return False

        self.print_info("Opening workspace in Xcode")

        platform = self.args.platform.lower()
        if platform not in self.platform_to_workspace:
            self.print_error("Unsupported platform")
            return False

        workspace_name = self.platform_to_workspace[platform]
        workspace_path = self.get_unreal_context().get_branch().get_dir() / Path(workspace_name)

        print("Path:", workspace_path)
        if not os.path.isdir(workspace_path):
            self.print_error("Workspace dir not found")
            return False

        run_args = ("open", workspace_path)

        try:
            print("Launching Xcode:", *run_args)
            proc = subprocess.Popen(run_args)
            return True
        except Exception as e:
            print("!! Failed launching Xcode:", str(e))
            return False
