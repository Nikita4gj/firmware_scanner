from importlib.metadata import version

import otsos_ref


def test_version_matches_package():
    assert otsos_ref.__version__ == version("otsos-ref")
