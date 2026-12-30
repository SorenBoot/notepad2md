"""Exercise actual integration code; registry writes stay under private HKCU roots."""

import argparse
import ctypes
from ctypes import wintypes
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import uuid
import winreg


HEADER = r'''
#define UNICODE
#define _UNICODE
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <ktmw32.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#define COUNTOF(a) (sizeof(a)/sizeof((a)[0]))
static const HKEY realUser = HKEY_CURRENT_USER;
static HKEY probeRoot;
#undef HKEY_CURRENT_USER
#define HKEY_CURRENT_USER probeRoot
'''
MAIN = r'''
int wmain(int argc,wchar_t **argv)
{
  const WCHAR prefix[] = L"Software\\CodexIssue4Probe_";
  if (argc != 4 || wcsncmp(argv[1],prefix,COUNTOF(prefix)-1) ||
      wcschr(argv[1]+COUNTOF(prefix)-1,L'\\')) return ERROR_INVALID_PARAMETER;
  LONG error = RegOpenKeyEx(realUser,argv[1],0,KEY_ALL_ACCESS,&probeRoot);
  if (error) return error;
  DWORD flag = wcstoul(argv[2],NULL,10);
  BOOL enable = wcstoul(argv[3],NULL,10) != 0;
  /* APPLY */
  printf("{\"result\":%ld,\"flags\":%lu}\n",error,GetWindowsIntegration());
  RegCloseKey(probeRoot);
  return 0;
}
'''
OLD_APPLY = r'''
  HANDLE transaction = CreateTransaction(NULL,NULL,0,0,0,0,NULL);
  if (transaction == INVALID_HANDLE_VALUE) {
    error = GetLastError();
    RegCloseKey(probeRoot);
    return error;
  }
  error = SetWindowsIntegration(transaction,flag,enable ? flag : 0);
  if (!error && !CommitTransaction(transaction)) error = GetLastError();
  if (error) RollbackTransaction(transaction);
  CloseHandle(transaction);
'''
PREFIX = "Software\\CodexIssue4Probe_"
STATE = r"Software\notepad2md"
APP = r"Software\Classes\Applications\notepad2md.exe"
COMMAND = APP + r"\shell\open\command"
DOCUMENT = r"Software\Classes\notepad2md.Document"
CAPABILITIES = STATE + r"\Capabilities"
CONTEXT = r"Software\Classes\*\shell\notepad2md"
SHELL_NEW = r"Software\Classes\.md\ShellNew"
EXTENSIONS = (".md", ".markdown", ".mdown", ".mkd", ".txt", ".html", ".htm")


def main():
    source = Path(__file__).resolve().parents[2]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=source / "bin" / "windows-integration-tests")
    parser.add_argument("--candidate-source", type=Path, default=source)
    parser.add_argument("--repo", type=Path, default=source)
    parser.add_argument("--live-seed", type=Path, help="Optional registry snapshot for the upgrade case")
    parser.add_argument("--gcc", type=Path, default=Path(os.environ.get(
        "W64DEVKIT", r"C:\Tools\W64DEVKIT\w64devkit\w64devkit")) / "bin" / "gcc.exe")
    parser.add_argument("--compile-only", action="store_true")
    args = parser.parse_args()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    host = output / "原生 宿主" / "notepad2md.exe"
    host.parent.mkdir(exist_ok=True)
    candidate_source = args.candidate_source.resolve()
    candidate = (candidate_source / "src" / "Helpers.c").read_text(encoding="utf-8")
    release = subprocess.check_output(["git", "show", "v0.1.1:src/Helpers.c"],
                                      cwd=args.repo, encoding="utf-8")
    definitions = "\n".join(line for filename in ("Helpers.h", "resource.h")
                            for line in (candidate_source / "src" / filename).read_text(
                                encoding="utf-8").splitlines()
                            if line.startswith(("#define INTEGRATE_", "#define IDS_INTEGRATION_VERB ",
                                                "#define IDS_INTEGRATION_DOCUMENT ")))
    resource_ids = {line.split()[1]: line.split()[2] for line in definitions.splitlines()
                    if line.startswith("#define IDS_")}
    report = {"status": "failed", "scope": "Actual registration core, not product EXE or Explorer",
              "method": "Private committed HKCU root; actual transactions; ordinary winreg reads in a separate process",
              "host": str(host), "sources": {}, "checks": []}
    active = {"case": "build"}

    def check(name, condition, detail=None):
        report["checks"].append({"case": active["case"], "name": name,
                                 "pass": bool(condition), "detail": detail})
        assert condition, (active["case"], name, detail)

    def read(root, path, name=""):
        try:
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, root + "\\" + path) as key:
                return winreg.QueryValueEx(key, name)
        except FileNotFoundError:
            return None

    def put(root, path, name, value, kind=winreg.REG_SZ):
        with winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER, root + "\\" + path,
                                access=winreg.KEY_ALL_ACCESS) as key:
            winreg.SetValueEx(key, name, 0, kind, value)

    def remove_value(root, path, name):
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, root + "\\" + path,
                            access=winreg.KEY_SET_VALUE) as key:
            winreg.DeleteValue(key, name)

    def snapshot(path):
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, path) as key:
            children, values, _ = winreg.QueryInfoKey(key)
            result = {"": {name: (value, kind) for name, value, kind in
                           (winreg.EnumValue(key, index) for index in range(values))}}
            for index in range(children):
                child = winreg.EnumKey(key, index)
                result.update({child + ("\\" + part if part else ""): entries
                               for part, entries in snapshot(path + "\\" + child).items()})
            return result

    def delete_tree(path):
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, path) as key:
            children = [winreg.EnumKey(key, index)
                        for index in range(winreg.QueryInfoKey(key)[0])]
        for child in children:
            delete_tree(path + "\\" + child)
        winreg.DeleteKey(winreg.HKEY_CURRENT_USER, path)

    def install(version):
        shutil.copy2(output / (version + ".exe"), host)

    @contextmanager
    def case(name):
        active["case"] = name
        root = PREFIX + uuid.uuid4().hex
        with winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER, root + r"\Software"):
            pass
        try:
            install("candidate")
            check("private committed root created", True, root)
            yield root
        finally:
            assert root.startswith(PREFIX) and "\\" not in root[len(PREFIX):]
            delete_tree(root)
            try:
                with winreg.OpenKey(winreg.HKEY_CURRENT_USER, root):
                    check("private root absent after cleanup", False)
            except FileNotFoundError:
                check("private root absent after cleanup", True)

    def apply(root, flag, enable=True, expected=0, executable=host):
        result = json.loads(subprocess.check_output(
            [str(executable), root, str(flag), str(int(enable))], encoding="utf-8"))
        check("operation result", result["result"] == expected,
              {"flag": flag, "enable": enable, "actual": result, "expected": expected})
        return result["flags"]

    command = '"' + str(host) + '" "%1"'

    def manifest(root, executable=host, enabled=True):
        expected_command = '"' + str(executable) + '" "%1"'
        values = [(DOCUMENT, "", "notepad2md"), (DOCUMENT + r"\DefaultIcon", "", str(executable)),
                  (DOCUMENT + r"\shell\open\command", "", expected_command),
                  (APP, "FriendlyAppName", "notepad2md"), (COMMAND, "", expected_command),
                  (CAPABILITIES, "ApplicationName", "notepad2md"),
                  (CAPABILITIES, "ApplicationDescription", "Markdown, HTML & text editor"),
                  (r"Software\RegisteredApplications", "notepad2md", CAPABILITIES)]
        for extension in EXTENSIONS:
            check("candidate " + extension, read(root, "Software\\Classes\\" + extension +
                  r"\OpenWithProgids", "notepad2md.Document") ==
                  ((None, winreg.REG_NONE) if enabled else None))
            values.extend([(APP + r"\SupportedTypes", extension, ""),
                           (CAPABILITIES + r"\FileAssociations", extension, "notepad2md.Document")])
        for path, name, value in values:
            check("registration " + path + "|" + name, read(root, path, name) ==
                  ((value, winreg.REG_SZ) if enabled else None))

    def live_defaults():
        return {(extension, location, name): read("Software", path, name)
                for extension in EXTENSIONS
                for location, path, name in (
                    ("default", "Classes\\" + extension, ""),
                    ("choice", "Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\" +
                     extension + r"\UserChoice", "ProgId"),
                    ("hash", "Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\" +
                     extension + r"\UserChoice", "Hash"))}

    try:
        for version, text in (("release", release), ("candidate", candidate)):
            excerpt = text[text.index("static const WCHAR integrationKey[]"):]
            call = {"release": OLD_APPLY,
                    "candidate": "error = SetWindowsIntegration(flag,enable);"}[version]
            native = HEADER + definitions + "\n" + excerpt + MAIN.replace("/* APPLY */", call)
            native_path = output / (version + ".c")
            native_path.write_text(native, encoding="utf-8")
            compiled = subprocess.run([
                str(args.gcc), "-m64", "-municode", "-O0", "-Wall", "-Wextra",
                "-Wno-missing-field-initializers", "-Wno-sign-compare", str(native_path),
                "-o", str(output / (version + ".exe")), "-ladvapi32", "-lshlwapi",
                "-lktmw32", "-luser32"], capture_output=True, text=True)
            build_log = output / (version + "-build.txt")
            build_log.write_text(compiled.stdout + compiled.stderr, encoding="utf-8")
            check("native " + version + " host compiled", compiled.returncode == 0, str(build_log))
            report["sources"][version] = {
                "helpers_sha256": hashlib.sha256(text.encode("utf-8")).hexdigest(),
                "excerpt_sha256": hashlib.sha256(excerpt.encode("utf-8")).hexdigest(),
                "host_sha256": hashlib.sha256((output / (version + ".exe")).read_bytes()).hexdigest()}
        if args.compile_only:
            report["status"] = "compiled_only"
            return
        defaults_before = live_defaults()
        with case("clean lifecycle, defaults and repeated ensure") as root:
            for extension in EXTENSIONS:
                put(root, "Software\\Classes\\" + extension, "", "Existing.Markdown")
                put(root, "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\" +
                    extension + r"\UserChoice", "ProgId", "Existing.Markdown")
                put(root, "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\" +
                    extension + r"\UserChoice", "Hash", "Existing.Hash")
                put(root, "Software\\Classes\\" + extension + r"\OpenWithProgids",
                    "Other.Application", "")
            for path, name in ((APP, "OtherApplication"), (APP + r"\ThirdPartyChild", ""),
                               (DOCUMENT, "ThirdParty"), (DOCUMENT + r"\ThirdPartyChild", ""),
                               (CAPABILITIES, "OtherCapability"), (STATE + r"\Settings", "Theme"),
                               (STATE + r"\Settings\Nested", "Workspace")):
                put(root, path, name, "keep")
            baseline = snapshot(root)
            check("enabled state", apply(root, 1) == 1)
            manifest(root)
            registered = snapshot(root)
            apply(root, 1)
            check("ensure is idempotent", snapshot(root) == registered)
            check("disabled state", apply(root, 1, False) == 0)
            check("defaults and preexisting parents preserved", snapshot(root) == baseline)
        with case("old same-value failure, explicit registration claims exact value") as root:
            put(root, COMMAND, "", command)
            baseline = snapshot(root)
            install("release")
            apply(root, 1, expected=183)
            check("release rollback", snapshot(root) == baseline)
            install("candidate")
            apply(root, 1)
            manifest(root)
            registered = snapshot(root)
            apply(root, 1)
            records = read(root, STATE, "IntegrationKeys")[0]
            check("ownership records unique", len(records) == len(set(records)))
            check("exact manifest value is owned", COMMAND + "|" not in records)
            check("owned ensure idempotent", snapshot(root) == registered)
            apply(root, 1, False)
            del baseline[COMMAND][""]
            check("claimed value removed after new cancel process", snapshot(root) == baseline)
            apply(root, 1)
            apply(root, 1, False)
            check("second enable/cancel remains removable", snapshot(root) == baseline)
        with case("explicit registration rewrites long and wrong-type named values") as root:
            replaced = ((COMMAND, "", "Previous.Command" * 80, winreg.REG_SZ),
                        (DOCUMENT + r"\DefaultIcon", "", 17, winreg.REG_DWORD),
                        (APP, "FriendlyAppName", b"previous", winreg.REG_BINARY),
                        (CAPABILITIES + r"\FileAssociations", ".htm", "Other.Application", winreg.REG_SZ),
                        (r"Software\Classes\.md\OpenWithProgids", "notepad2md.Document", "", winreg.REG_SZ))
            for path, name, value, kind in replaced:
                put(root, path, name, value, kind)
            baseline = snapshot(root)
            apply(root, 1)
            manifest(root)
            apply(root, 1, False)
            for path, name, value, kind in replaced:
                del baseline[path][name]
            check("only the claimed named values removed", snapshot(root) == baseline)
        with case("ShellNew conflict does not cancel independent options") as root:
            put(root, SHELL_NEW, "NullFile", "")
            baseline = snapshot(root)
            install("release")
            apply(root, 5, expected=183)
            check("release combined rollback", snapshot(root) == baseline)
            install("candidate")
            apply(root, 1)
            apply(root, 4, expected=183)
            check("successful options committed", apply(root, 2) == 3)
            manifest(root)
            check("context command committed", read(root, CONTEXT + r"\command") == (command, winreg.REG_SZ))
            apply(root, 1, False)
            apply(root, 2, False)
            check("conflicting original remains", snapshot(root) == baseline)
        for path, name in ((r"Software\Classes\.md\OpenWithProgids", "notepad2md.Document"),
                           (APP + r"\SupportedTypes", ".txt")):
            with case("owned missing value repair " + name) as root:
                baseline = snapshot(root)
                apply(root, 1)
                remove_value(root, path, name)
                apply(root, 1)
                manifest(root)
                apply(root, 1, False)
                check("repaired owned entries removed", snapshot(root) == baseline)
        with case("real release state upgraded at same absolute path") as root:
            put(root, r"Software\Classes\.md", "", "Existing.Markdown")
            baseline = snapshot(root)
            install("release")
            apply(root, 1)
            check("real release path-only records", all("|" not in entry
                  for entry in read(root, STATE, "IntegrationKeys")[0]))
            install("candidate")
            apply(root, 1)
            manifest(root)
            apply(root, 1, False)
            check("old owned state fully removed", snapshot(root) == baseline)
            apply(root, 1)
            apply(root, 1, False)
            check("reenable after upgrade", snapshot(root) == baseline)
        for flags in (1, 7):
            with case("re-registration claims named values after metadata loss " + str(flags)) as root:
                install("release")
                apply(root, flags)
                remove_value(root, STATE, "IntegrationKeys")
                install("candidate")
                apply(root, 1)
                manifest(root)
                if flags & 2:
                    apply(root, 2)
                    apply(root, 2, False)
                    check("re-registered context values removed", read(root, CONTEXT, "MUIVerb") is None and
                          read(root, CONTEXT, "Icon") is None and read(root, CONTEXT + r"\command") is None)
                if flags & 4:
                    before = {name: read(root, SHELL_NEW, name) for name in ("ItemName", "NullFile")}
                    apply(root, 4, False)
                    check("untraceable shared ShellNew remains", all(read(root, SHELL_NEW, name) == value
                          for name, value in before.items()))
                apply(root, 1, False)
                manifest(root, enabled=False)
        with case("third-party changes and children preserved") as root:
            apply(root, 1)
            put(root, COMMAND, "", "Changed.By.ThirdParty")
            put(root, DOCUMENT, "ThirdParty", "keep")
            put(root, DOCUMENT + r"\ThirdPartyChild", "", "keep")
            apply(root, 1, False)
            for path, name, expected in ((COMMAND, "", "Changed.By.ThirdParty"),
                                         (DOCUMENT, "ThirdParty", "keep"),
                                         (DOCUMENT + r"\ThirdPartyChild", "", "keep")):
                check("later external content retained", read(root, path, name) == (expected, winreg.REG_SZ))
        moved = output / "另一 位置" / "notepad2md.exe"
        moved.parent.mkdir(exist_ok=True)
        shutil.copy2(output / "candidate.exe", moved)
        moved_command = '"' + str(moved) + '" "%1"'
        with case("release A removed, all tracked options migrate to B") as root:
            baseline = snapshot(root)
            install("release")
            apply(root, 7)
            host.unlink()
            check("old executable removed before upgrade", not host.exists())
            for flag, name in ((1, "OpenWith"), (2, "ContextMenu"), (4, "ShellNew")):
                check("all options remain enabled", apply(root, flag, executable=moved) == 7)
                check("marker moved " + name, read(root, STATE, name) == (str(moved), winreg.REG_SZ))
            manifest(root, moved)
            for path, name, value in (
                    (CONTEXT, "MUIVerb", "@" + str(moved) + ",-" + resource_ids["IDS_INTEGRATION_VERB"]),
                    (CONTEXT, "Icon", str(moved)), (CONTEXT + r"\command", "", moved_command),
                    (SHELL_NEW, "ItemName", "@" + str(moved) + ",-" + resource_ids["IDS_INTEGRATION_DOCUMENT"]),
                    (SHELL_NEW, "NullFile", "")):
                check("migrated command/resource " + path + "|" + name,
                      read(root, path, name) == (value, winreg.REG_SZ))
            registered = snapshot(root)
            for flag in (1, 2, 4):
                apply(root, flag, executable=moved)
            check("migrated ensure is idempotent", snapshot(root) == registered)
            for flag in (1, 2, 4):
                apply(root, flag, False, executable=moved)
            check("migrated registration removed", snapshot(root) == baseline)
        with case("old borrowed command and static values become owned at new path") as root:
            baseline = snapshot(root)
            install("release")
            apply(root, 1)
            records = read(root, STATE, "IntegrationKeys")[0]
            borrowed = (COMMAND + "|", APP + "|FriendlyAppName", CAPABILITIES + "|ApplicationName")
            put(root, STATE, "IntegrationKeys", records + list(borrowed), winreg.REG_MULTI_SZ)
            apply(root, 1, executable=moved)
            manifest(root, moved)
            check("old borrow markers removed", not set(borrowed) &
                  set(read(root, STATE, "IntegrationKeys")[0]))
            apply(root, 1, False, executable=moved)
            check("claimed previous borrows removed", snapshot(root) == baseline)
        with case("ShellNew late value conflict rolls back migration") as root:
            install("release")
            apply(root, 4)
            put(root, SHELL_NEW, "NullFile", "ThirdParty.Nonempty")
            registered = snapshot(root)
            apply(root, 4, expected=183, executable=moved)
            check("earlier path changes and marker rolled back", snapshot(root) == registered)
        with case("external command already at new path becomes owned") as root:
            install("release")
            apply(root, 1)
            put(root, COMMAND, "", moved_command)
            apply(root, 1, executable=moved)
            manifest(root, moved)
            registered = snapshot(root)
            apply(root, 1, executable=moved)
            check("external target adoption remains idempotent", snapshot(root) == registered)
            apply(root, 1, False, executable=moved)
            manifest(root, moved, enabled=False)
            check("enabled marker removed", read(root, STATE, "OpenWith") is None)
        with case("same static named values become owned during re-registration") as root:
            put(root, APP, "FriendlyAppName", "notepad2md")
            put(root, CAPABILITIES, "ApplicationName", "notepad2md")
            baseline = snapshot(root)
            apply(root, 1)
            apply(root, 1, executable=moved)
            manifest(root, moved)
            registered = snapshot(root)
            apply(root, 1, executable=moved)
            check("static adoption remains idempotent", snapshot(root) == registered)
            apply(root, 1, False, executable=moved)
            del baseline[APP]["FriendlyAppName"]
            del baseline[CAPABILITIES]["ApplicationName"]
            check("claimed static values removed and parents retained", snapshot(root) == baseline)
        with case("unmarked old registration is replaced without losing settings") as root:
            install("release")
            apply(root, 7)
            for name in ("OpenWith", "ContextMenu", "ShellNew", "IntegrationKeys"):
                remove_value(root, STATE, name)
            put(root, STATE + r"\Settings", "Theme", "keep")
            shared = {name: read(root, SHELL_NEW, name) for name in ("ItemName", "NullFile")}
            apply(root, 1, executable=moved)
            apply(root, 2, executable=moved)
            manifest(root, moved)
            check("unmarked context uses current command", read(root, CONTEXT + r"\command") ==
                  (moved_command, winreg.REG_SZ))
            apply(root, 1, False, executable=moved)
            apply(root, 2, False, executable=moved)
            manifest(root, moved, enabled=False)
            check("unknown shared ShellNew untouched", all(read(root, SHELL_NEW, name) == value
                  for name, value in shared.items()))
            check("Settings preserved", read(root, STATE + r"\Settings", "Theme") == ("keep", winreg.REG_SZ))
        if args.live_seed:
            with case("read-only machine snapshot copied into private root") as root:
                seed = json.loads(args.live_seed.read_text(encoding="utf-8"))
                report["live_seed"] = {"path": str(args.live_seed),
                                       "sha256": hashlib.sha256(args.live_seed.read_bytes()).hexdigest()}
                pending = [(path, node) for path, node in seed["snapshots"]["HKCU_64"].items()
                           if node.get("exists")]
                while pending:
                    path, node = pending.pop()
                    with winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER, root + "\\" + path):
                        pass
                    for value in node["values"]:
                        data = value["data"]
                        if isinstance(data, dict):
                            data = bytes.fromhex(data["hex"])
                        put(root, path, value["name"], data, value["type"])
                    pending.extend((path + "\\" + name, child)
                                   for name, child in node.get("children", {}).items() if child.get("exists"))
                before = snapshot(root)
                apply(root, 1, executable=moved)
                apply(root, 2, executable=moved)
                manifest(root, moved)
                apply(root, 1, False, executable=moved)
                apply(root, 2, False, executable=moved)
                manifest(root, moved, enabled=False)
                for path, values in before.items():
                    for name, value in values.items():
                        if path == STATE or path.startswith((APP, DOCUMENT, CAPABILITIES, CONTEXT)):
                            continue
                        if name == "notepad2md.Document" and path.endswith(r"\OpenWithProgids"):
                            continue
                        if path == r"Software\RegisteredApplications" and name == "notepad2md":
                            continue
                        check("live unrelated value preserved " + path + "|" + name,
                              read(root, path, name) == value)
        with case("ShellNew migration preserves unrelated values and children") as root:
            install("release")
            apply(root, 4)
            put(root, SHELL_NEW, "ThirdParty", "nonempty")
            put(root, SHELL_NEW + r"\ThirdPartyChild", "", "keep")
            apply(root, 4, executable=moved)
            check("ShellNew resource points to new executable", read(root, SHELL_NEW, "ItemName") ==
                  ("@" + str(moved) + ",-" + resource_ids["IDS_INTEGRATION_DOCUMENT"], winreg.REG_SZ))
            apply(root, 4, False, executable=moved)
            check("managed ShellNew values removed", read(root, SHELL_NEW, "ItemName") is None and
                  read(root, SHELL_NEW, "NullFile") is None)
            for path, name, value in ((SHELL_NEW, "ThirdParty", "nonempty"),
                                      (SHELL_NEW + r"\ThirdPartyChild", "", "keep")):
                check("external ShellNew content retained", read(root, path, name) == (value, winreg.REG_SZ))
        for migration in (False, True):
            with case("real access denied rolls back " + ("migration" if migration else "initial enable")) as root:
                initial = snapshot(root)
                if migration:
                    install("release")
                    apply(root, 1)
                executable = moved if migration else host
                denied = r"Software\Classes\.htm\OpenWithProgids"
                with winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER, root + "\\" + denied,
                                        access=winreg.KEY_ALL_ACCESS) as key:
                    baseline = snapshot(root)
                    advapi = ctypes.WinDLL("advapi32", use_last_error=True)
                    advapi.RegGetKeySecurity.argtypes = [wintypes.HKEY, wintypes.DWORD, ctypes.c_void_p,
                                                         ctypes.POINTER(wintypes.DWORD)]
                    advapi.RegSetKeySecurity.argtypes = [wintypes.HKEY, wintypes.DWORD, ctypes.c_void_p]
                    advapi.ConvertStringSecurityDescriptorToSecurityDescriptorW.argtypes = [
                        wintypes.LPCWSTR, wintypes.DWORD, ctypes.POINTER(ctypes.c_void_p),
                        ctypes.POINTER(wintypes.DWORD)]
                    size = wintypes.DWORD()
                    check("DACL size available", advapi.RegGetKeySecurity(int(key), 4, None, ctypes.byref(size)) == 122)
                    original = ctypes.create_string_buffer(size.value)
                    check("DACL saved", advapi.RegGetKeySecurity(int(key), 4, original, ctypes.byref(size)) == 0)
                    descriptor = ctypes.c_void_p()
                    check("deny descriptor created", advapi.ConvertStringSecurityDescriptorToSecurityDescriptorW(
                        "D:P(D;;0x2;;;WD)(A;;KA;;;WD)", 1, ctypes.byref(descriptor), None))
                    try:
                        check("deny write applied", advapi.RegSetKeySecurity(int(key), 4, descriptor) == 0)
                        apply(root, 1, expected=5, executable=executable)
                        check("denied operation rolled back full snapshot", snapshot(root) == baseline)
                        apply(root, 2, executable=executable)
                        check("unrelated option committed", read(root, CONTEXT + r"\command") ==
                              ('"' + str(executable) + '" "%1"', winreg.REG_SZ))
                    finally:
                        check("DACL restored", advapi.RegSetKeySecurity(int(key), 4, original) == 0)
                        kernel = ctypes.WinDLL("kernel32")
                        kernel.LocalFree.argtypes = [ctypes.c_void_p]
                        kernel.LocalFree(descriptor)
                apply(root, 2, False, executable=executable)
                check("denied option left no partial data", snapshot(root) == baseline)
                if migration:
                    apply(root, 1, executable=moved)
                    manifest(root, moved)
                    apply(root, 1, False, executable=moved)
                    check("upgrade succeeds after permission restored", snapshot(root) == initial)
        check("real user defaults unchanged (read-only comparison)", live_defaults() == defaults_before)
        report["status"] = "passed"
    finally:
        report["passed"] = sum(item["pass"] for item in report["checks"])
        report["failed"] = sum(not item["pass"] for item in report["checks"])
        (output / "report.json").write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
        print(json.dumps({key: report[key] for key in ("status", "passed", "failed")}))


if __name__ == "__main__":
    main()
