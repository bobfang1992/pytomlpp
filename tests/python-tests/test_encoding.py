import datetime
from concurrent.futures import ThreadPoolExecutor

import pytest

import pytomlpp


def test_bools_in_list_stay_bools():
    data = {"x": [True, False, 1, 0], "nested": [[True], {"y": [False]}]}
    result = pytomlpp.loads(pytomlpp.dumps(data))
    # True == 1 in Python, so compare the types through repr as well.
    assert result == data
    assert repr(result["x"]) == "[True, False, 1, 0]"
    assert repr(result["nested"]) == "[[True], {'y': [False]}]"


@pytest.mark.parametrize("value", [2**63 - 1, -(2**63)])
def test_int64_limits_round_trip(value):
    data = {"x": value, "y": [value]}
    assert pytomlpp.loads(pytomlpp.dumps(data)) == data


@pytest.mark.parametrize("value", [2**63, -(2**63) - 1, 10**33])
@pytest.mark.parametrize("wrap", [lambda v: v, lambda v: [v]])
def test_int_out_of_range(value, wrap):
    with pytest.raises(OverflowError, match="64-bit"):
        pytomlpp.dumps({"x": wrap(value)})


def _self_referencing_dict():
    data = {}
    data["a"] = data
    return data


def _self_referencing_list():
    items = []
    items.append(items)
    return {"a": items}


def _indirect_cycle():
    data = {}
    data["a"] = [{"b": data}]
    return data


@pytest.mark.parametrize(
    "make", [_self_referencing_dict, _self_referencing_list, _indirect_cycle]
)
def test_circular_reference(make):
    with pytest.raises(ValueError, match="[Cc]ircular reference"):
        pytomlpp.dumps(make())


def test_shared_reference_is_not_circular():
    table, items = {"v": 1}, [1, 2]
    data = {"a": table, "b": table, "c": [table, table], "d": [items, items]}
    assert pytomlpp.loads(pytomlpp.dumps(data)) == data


def test_deeply_nested_tables_round_trip():
    text = "[" + ".".join("a" * 250) + "]\n"
    result = pytomlpp.loads(pytomlpp.dumps(pytomlpp.loads(text)))
    for _ in range(250):
        result = result["a"]
    assert result == {}


class _NoOffset(datetime.tzinfo):
    def utcoffset(self, dt):
        return None


def test_datetime_with_none_utcoffset_is_local():
    # Python treats a datetime whose utcoffset() is None as naive.
    value = datetime.datetime(2020, 1, 2, 3, 4, 5, tzinfo=_NoOffset())
    expected = value.replace(tzinfo=None)
    result = pytomlpp.loads(pytomlpp.dumps({"x": value, "y": [value]}))
    assert result == {"x": expected, "y": [expected]}
    assert result["x"].tzinfo is None


@pytest.mark.parametrize(
    "value",
    ["\n", "\n\n", "\na", "\r\na", "a\n", '\n"""', "\n'''", "'''\n", "a\n'''\"\"\"\\"],
)
def test_newlines_in_strings_survive(value):
    data = {
        "x": value,
        "list": [value, [value]],
        "inline": [1, {"y": value}],
        "tables": [{"y": value}],
        value: "key",
    }
    assert pytomlpp.loads(pytomlpp.dumps(data)) == data


def test_ordinary_strings_keep_literal_quotes():
    data = {"a": "plain", "b": "two\nlines", "c": "\nleading"}
    assert pytomlpp.dumps(data) == (
        "a = 'plain'\nb = '''two\nlines'''\nc = '''\n\nleading'''"
    )


@pytest.mark.parametrize("in_thread", [False, True])
def test_nesting_limit_is_enforced_without_crashing(in_thread):
    # Threads can have a small stack: only 128 KiB on musl.
    def check():
        assert pytomlpp.loads("x = " + "[" * 250 + "]" * 250)
        assert pytomlpp.loads("x = " + "{a = " * 250 + "1" + "}" * 250)
        assert pytomlpp.loads("[" + ".".join("a" * 250) + "]")
        for text in (
            "x = " + "[" * 100000,
            "x = " + "{a = " * 100000,
            "[" + ".".join("a" * 100000) + "]",
            ".".join("a" * 100000) + " = 1",
        ):
            with pytest.raises(pytomlpp.DecodeError):
                pytomlpp.loads(text)

    if in_thread:
        with ThreadPoolExecutor(1) as pool:
            pool.submit(check).result()
    else:
        check()
