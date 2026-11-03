from importlib.metadata import version

import binoriq_ref


def test_version_matches_package():
    assert binoriq_ref.__version__ == version("binoriq-ref")
