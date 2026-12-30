"""Property-based tests: check invariants on generated documents."""

import datetime
import math

import pytest
from hypothesis import HealthCheck, given, settings
from hypothesis import strategies as st

import pytomlpp

try:
    import tomllib
except ImportError:  # Python < 3.11
    tomllib = None

# Derandomized so that a release build can't fail on an unrelated change.
# To hunt for new bugs, set derandomize=False and raise max_examples.
property_settings = settings(
    max_examples=500,
    derandomize=True,
    deadline=None,
    database=None,
    suppress_health_check=[HealthCheck.too_slow],
)

# Surrogates can't be encoded as UTF-8.
# Mix in characters that affect how strings are quoted.
text = st.text(st.characters(blacklist_categories=["Cs"]), max_size=10) | st.text(
    "\r\n\t'\"\\a", max_size=8
)
timezones = st.integers(-1439, 1439).map(
    lambda minutes: datetime.timezone(datetime.timedelta(minutes=minutes))
)
scalars = st.one_of(
    st.booleans(),
    st.integers(-(2**63), 2**63 - 1),
    st.floats(),
    text,
    st.dates(),
    st.times(),
    st.datetimes(timezones=st.none() | timezones),
)
values = st.recursive(
    scalars,
    lambda inner: st.lists(inner, max_size=4)
    | st.dictionaries(text, inner, max_size=4),
    max_leaves=10,
)
documents = st.dictionaries(text, values, max_size=4)


def same(a, b):
    """Strict equality: types must match (True is not 1) and NaN equals NaN."""
    if type(a) is not type(b):
        return False
    if isinstance(a, dict):
        return a.keys() == b.keys() and all(same(a[k], b[k]) for k in a)
    if isinstance(a, list):
        return len(a) == len(b) and all(map(same, a, b))
    if isinstance(a, float):
        if math.isnan(a) or math.isnan(b):
            return math.isnan(a) and math.isnan(b)
        return a == b and math.copysign(1, a) == math.copysign(1, b)
    if isinstance(a, datetime.datetime):
        return a == b and a.utcoffset() == b.utcoffset()
    return a == b


@property_settings
@given(documents)
def test_round_trip(document):
    assert same(pytomlpp.loads(pytomlpp.dumps(document)), document)


@pytest.mark.skipif(tomllib is None, reason="tomllib needs Python 3.11+")
@property_settings
@given(documents)
def test_output_is_read_back_by_tomllib(document):
    assert same(tomllib.loads(pytomlpp.dumps(document)), document)
