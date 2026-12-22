#!/usr/bin/env python3
"""Exercise the packaged Wanxiang and distribution Rime addons in one isolated Fcitx process."""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile
import time

import dbus
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import GLib

SERVICE = "org.fcitx.Fcitx5"
CONTROLLER = "org.fcitx.Fcitx.Controller1"
FRONTEND = "org.fcitx.Fcitx.InputMethod1"
CONTEXT = "org.fcitx.Fcitx.InputContext1"
CAPABILITIES = (1 << 1) | (1 << 4) | (1 << 39)


def wait_until(check, message, process, timeout=30):
    loop = GLib.MainContext.default()
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if process.poll() is not None:
            raise RuntimeError(f"Fcitx exited while waiting for {message}")
        while loop.pending():
            loop.iteration(False)
        try:
            if check():
                return
        except dbus.DBusException as error:
            if error.get_dbus_name() not in {
                "org.freedesktop.DBus.Error.ServiceUnknown",
                "org.freedesktop.DBus.Error.UnknownObject",
                "org.freedesktop.DBus.Error.UnknownMethod",
            }:
                raise
        time.sleep(0.03)
    raise RuntimeError(f"Timed out waiting for {message}")


def input_method(bus, process, controller, context, name, path, interface, schema, menus, commits):
    controller.SetCurrentIM(name)
    wait_until(lambda: controller.CurrentInputMethod() == name, f"Fcitx to activate {name}", process)
    service = dbus.Interface(bus.get_object(SERVICE, path, introspect=False), interface)
    def select_schema():
        if schema not in service.ListAllSchemas():
            return False
        if service.GetCurrentSchema() == schema:
            return True
        service.SetSchema(schema)
        return service.GetCurrentSchema() == schema

    wait_until(select_schema, f"{name} to deploy and select {schema}", process, 180)
    service.SetAsciiMode(False)
    context.Reset()
    menus.clear()
    commits.clear()

    def key(keysym):
        accepted = context.ProcessKeyEvent(
            dbus.UInt32(keysym), dbus.UInt32(0), dbus.UInt32(0), False, dbus.UInt32(0)
        )
        if not accepted:
            raise AssertionError(f"{name} rejected key {keysym:#x}")

    for key_char in "nihao":
        key(ord(key_char))
    wait_until(lambda: "你好" in menus, f"{name} candidate 你好", process)
    key(ord(" "))
    wait_until(lambda: "你好" in commits, f"{name} commit 你好", process)
    print(f"{name} ({schema}) candidate and commit: 你好", flush=True)


def runtime_settings(bus, context, menus, process):
    service = dbus.Interface(
        bus.get_object(SERVICE, "/wanxiang_ime", introspect=False),
        "org.fcitx.Fcitx.WanxiangIme1",
    )
    assert any(schema == "wanxiang" and name for schema, name, _ in service.ListSettingsSchemas())

    def read():
        return {str(group[0]): group for group in service.GetRuntimeSettings("wanxiang")}

    def selected(group):
        return [str(value) for value, _, enabled in group[4] if enabled]

    def apply(name, values):
        updated = service.SetRuntimeSetting("wanxiang", name, dbus.Array(values, signature="s"))
        assert selected(updated) == values
        assert selected(read()[name]) == values

    original = read()
    assert original["enable_correction"][2] == 0
    assert original["page_size"][2] == 1
    assert original["fuzzy_types"][2] == 2
    assert original["direct_aux_mode"][3]

    apply("enable_correction", ["true"])
    apply("enable_correction", selected(original["enable_correction"]))
    apply("fuzzy_types", ["z_zh", "c_ch"])
    apply("fuzzy_types", [])
    apply("page_size", ["3"])
    menus.clear()
    for letter in "ni":
        context.ProcessKeyEvent(
            dbus.UInt32(ord(letter)), dbus.UInt32(0), dbus.UInt32(0), False, dbus.UInt32(0)
        )
    wait_until(lambda: len(menus) == 3, "three candidates after runtime setting change", process)
    context.Reset()

    try:
        apply("direct_aux_mode", ["char"])
    except dbus.DBusException as error:
        assert error.get_dbus_name() == "org.fcitx.Fcitx.WanxiangIme1.Rejected"
    else:
        raise AssertionError("The fixed setting was accepted")
    assert selected(read()["direct_aux_mode"]) == selected(original["direct_aux_mode"])
    apply("page_size", selected(original["page_size"]))
    print("Runtime settings: boolean, single, multiple, fixed and live candidate count", flush=True)


def check(prefix, addon_dir, root, log):
    profile = root / "config/fcitx5/profile"
    profile.parent.mkdir(parents=True)
    profile.write_text(
        "[Groups/0]\nName=Coexistence\nDefault Layout=us\nDefaultIM=wanxiang-ime\n"
        "[Groups/0/Items/0]\nName=keyboard-us\nLayout=\n"
        "[Groups/0/Items/1]\nName=wanxiang-ime\nLayout=\n"
        "[Groups/0/Items/2]\nName=rime\nLayout=\n"
        "[GroupOrder]\n0=Coexistence\n",
        encoding="utf-8",
    )
    data_root = root / "data/fcitx5"
    wanxiang_data = data_root / "wanxiang"
    wanxiang_data.mkdir(parents=True)
    (wanxiang_data / "wanxiang.custom.yaml").write_text(
        "patch:\n  runtime_settings/direct_aux_mode/fixed: off\n", encoding="utf-8"
    )
    stock_data = data_root / "rime"
    stock_data.mkdir(parents=True)
    (stock_data / "default.custom.yaml").write_text(
        "patch:\n  schema_list:\n    - schema: luna_pinyin\n", encoding="utf-8"
    )
    env = {k: v for k, v in os.environ.items()
           if k not in {"DISPLAY", "WAYLAND_DISPLAY", "FCITX_ADDON_DIRS"}}
    env.update(
        XDG_CONFIG_HOME=str(root / "config"),
        XDG_DATA_HOME=str(root / "data"),
        XDG_CACHE_HOME=str(root / "cache"),
        XDG_DATA_DIRS="/usr/share",
    )
    if prefix != Path("/"):
        env["XDG_DATA_DIRS"] = f"{prefix}/usr/share:/usr/share"
        system_addon_dir = Path("/") / addon_dir.relative_to(prefix)
        env["FCITX_ADDON_DIRS"] = f"{addon_dir}:{system_addon_dir}"

    DBusGMainLoop(set_as_default=True)
    bus = dbus.SessionBus()
    if bus.name_has_owner(SERVICE):
        raise RuntimeError("Run this test under a fresh dbus-run-session")

    process = subprocess.Popen(
        ["fcitx5", "-D", "-k", "-s", "0", "--disable=all",
         "--enable=dbus,dbusfrontend,keyboard,rime,wanxiang-ime"],
        env=env, stdout=log, stderr=subprocess.STDOUT,
    )
    try:
        wait_until(lambda: bus.name_has_owner(SERVICE), "headless Fcitx", process)
        controller = dbus.Interface(bus.get_object(SERVICE, "/controller"), CONTROLLER)
        methods = {str(entry[0]): str(entry[1]) for entry in controller.AvailableInputMethods()}
        missing = {"wanxiang-ime", "rime"} - methods.keys()
        if missing:
            raise AssertionError(f"Missing Fcitx input methods: {sorted(missing)}")
        for method in ("wanxiang-ime", "rime"):
            if controller.AddonForIM(method) != method:
                raise AssertionError(f"Unexpected addon for {method}")
        print(f"Available in Fcitx settings: {methods['wanxiang-ime']} and {methods['rime']}", flush=True)

        frontend = dbus.Interface(bus.get_object(SERVICE, "/org/freedesktop/portal/inputmethod"), FRONTEND)
        path, _ = frontend.CreateInputContext(
            dbus.Array([("program", "wanxiang-coexist-test")], signature="(ss)")
        )
        menus, commits = [], []
        def update_candidates(_preedit, _cursor, _aux_up, _aux_down, candidates, *_):
            menus[:] = [str(word) for _label, word in candidates]

        bus.add_signal_receiver(
            update_candidates, signal_name="UpdateClientSideUI",
            dbus_interface=CONTEXT, path=path, bus_name=SERVICE,
        )
        bus.add_signal_receiver(
            lambda text: commits.append(str(text)), signal_name="CommitString",
            dbus_interface=CONTEXT, path=path, bus_name=SERVICE,
        )
        context = dbus.Interface(bus.get_object(SERVICE, path), CONTEXT)
        context.SetCapability(dbus.UInt64(CAPABILITIES))
        context.FocusIn()
        controller.Activate()
        input_method(bus, process, controller, context, "wanxiang-ime", "/wanxiang_ime",
                     "org.fcitx.Fcitx.WanxiangIme1", "wanxiang", menus, commits)
        runtime_settings(bus, context, menus, process)
        input_method(bus, process, controller, context, "rime", "/rime",
                     "org.fcitx.Fcitx.Rime1", "luna_pinyin", menus, commits)
        input_method(bus, process, controller, context, "wanxiang-ime", "/wanxiang_ime",
                     "org.fcitx.Fcitx.WanxiangIme1", "wanxiang", menus, commits)
        assert (wanxiang_data / "build/wanxiang.schema.yaml").is_file()
        assert (stock_data / "build/luna_pinyin.schema.yaml").is_file()
        print("Separate data directories: fcitx5/wanxiang and fcitx5/rime", flush=True)
    finally:
        process.terminate()
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("prefix", type=Path, help="extracted package root or / after installation")
    args = parser.parse_args()
    prefix = args.prefix.resolve()
    addon_dirs = {p.parent.resolve() for p in
                  (prefix / "usr").glob("lib*/**/fcitx5/libwanxiang-ime.so")}
    if len(addon_dirs) != 1:
        parser.error("Expected one Wanxiang addon in the supplied package root")
    addon_dir = addon_dirs.pop()
    with tempfile.TemporaryDirectory(prefix="fcitx5-wanxiang-test-") as directory:
        root = Path(directory)
        with (root / "fcitx.log").open("w+") as log:
            try:
                check(prefix, addon_dir, root, log)
            except (AssertionError, RuntimeError, dbus.DBusException):
                log.seek(0, 2)
                log.seek(max(log.tell() - 7000, 0))
                print(log.read(), flush=True)
                raise


if __name__ == "__main__":
    main()
