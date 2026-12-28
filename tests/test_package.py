import sys
import zipfile
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "scripts"))

import package


def test_fallout_files_are_left_out():
    assert package.is_runtime_file("d3d11.dll")
    assert package.is_runtime_file("rtx-remix/weather/Clear.conf")
    assert not package.is_runtime_file("Data/F4SE/Plugins/FO4RemixPlugin.dll")
    assert not package.is_runtime_file("remix-shaders/fo4_imagespace/pass.spv")
    assert not package.is_runtime_file("usd/")


def test_config_changes_replace_add_and_remove():
    changes = package.read_changes("# note\na = 2\nb =\nd = x=y\n")
    changed = package.change_config("# kept\na = 1\nb = 1\nc = 1\n", changes)
    assert changed == "# kept\nc = 1\na = 2\nd = x=y\n"


@pytest.mark.parametrize("name", ["../evil", "/evil", "a/../../evil", "a\\b", "C:evil"])
def test_paths_outside_the_folder_are_refused(name, tmp_path):
    with pytest.raises(ValueError):
        package.safe_target(tmp_path, name)


def test_the_runtime_and_the_plugin_land_where_the_game_looks(tmp_path):
    archive = tmp_path / "runtime.zip"
    with zipfile.ZipFile(archive, "w") as file:
        file.writestr("d3d9.dll", "runtime")
        file.writestr("Data/F4SE/Plugins/FO4RemixPlugin.dll", "fallout")
    dll = tmp_path / "built.dll"
    dll.write_text("plugin")

    out = tmp_path / "out"
    out.mkdir()
    package.extract_runtime(archive, out)
    package.add_plugin(dll, out)

    assert (out / "d3d9.dll").read_text() == "runtime"
    assert (out / "Data/SKSE/Plugins/Magnus.dll").read_text() == "plugin"
    assert (out / "Data/SKSE/Plugins/Magnus.ini").is_file()
    assert not (out / "Data/F4SE").exists()
